// SPDX-License-Identifier: GPL-3.0-only
using System.Buffers.Binary;
using System.Diagnostics;
using System.IO.Pipes;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using Microsoft.Win32.SafeHandles;

namespace LibertyLink;

// A one-use bridge between the authenticated launcher and a specifically launched
// native fixture process. Pipe names are routing identifiers, never credentials.
// This has no Play() integration until native save/profile isolation is verified.
internal sealed class CommunityNativePipe : IAsyncDisposable
{
    private readonly NamedPipeServerStream pipe;
    private readonly CommunityTransport transport;
    private int started;
    internal string Name { get; }
    internal const string Prefix = "llct1-";

    internal CommunityNativePipe(CommunityTransport connected)
    {
        if (!OperatingSystem.IsWindows()) throw new PlatformNotSupportedException("Windows native pipe only");
        if (connected.State != CommunityTransport.ConnectionState.Connected)
            throw new InvalidOperationException("Authenticated Community connection required");
        transport = connected;
        Name = Prefix + Convert.ToHexString(RandomNumberGenerator.GetBytes(16)).ToLowerInvariant();
        pipe = new NamedPipeServerStream(Name, PipeDirection.InOut, 1, PipeTransmissionMode.Byte,
            PipeOptions.Asynchronous | PipeOptions.CurrentUserOnly, 256, 256);
    }

    [DllImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool GetNamedPipeClientProcessId(SafePipeHandle handle, out uint pid);

    [DllImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool GetNamedPipeClientSessionId(SafePipeHandle handle, out uint sessionId);

    // Keep the process object/handle live throughout the admission. A native process
    // must be started by this launcher, not discovered by scanning unrelated processes.
    internal async Task RunFixtureAsync(Process expectedChild, CancellationToken cancellationToken = default)
    {
        ArgumentNullException.ThrowIfNull(expectedChild);
        if (Interlocked.Exchange(ref started, 1) != 0) throw new InvalidOperationException("Pipe already used");
        try
        {
            var admissionKey = await transport.ClaimPipeFixtureAsync(cancellationToken).ConfigureAwait(false);
            bool generationWire = admissionKey.Valid;
            if (expectedChild.HasExited) throw new InvalidOperationException("Expected child unavailable");
            // Opening the SafeHandle pins the process object until the caller disposes it.
            _ = expectedChild.SafeHandle;
            using (var admission = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken))
            {
                admission.CancelAfter(TimeSpan.FromSeconds(10));
                await pipe.WaitForConnectionAsync(admission.Token).ConfigureAwait(false);
                if (expectedChild.HasExited ||
                    !GetNamedPipeClientProcessId(pipe.SafePipeHandle, out uint pid) ||
                    pid != (uint)expectedChild.Id ||
                    !GetNamedPipeClientSessionId(pipe.SafePipeHandle, out uint sid) ||
                    sid != (uint)expectedChild.SessionId)
                    throw new UnauthorizedAccessException("Unexpected Community pipe peer");
                await transport.EnsureActiveFixtureAsync(admission.Token, admissionKey).ConfigureAwait(false);
                if (generationWire)
                {
                    var header = new byte[28];
                    "CIP2"u8.CopyTo(header);
                    if (!admissionKey.Epoch.TryWriteBytes(header.AsSpan(4,16))) throw new InvalidDataException("Invalid generation identity");
                    BinaryPrimitives.WriteUInt64BigEndian(header.AsSpan(20,8), admissionKey.Generation);
                    await pipe.WriteAsync(header.AsMemory(), admission.Token).ConfigureAwait(false);
                }
                else await pipe.WriteAsync("CIP1"u8.ToArray().AsMemory(), admission.Token).ConfigureAwait(false);
            }
            var op = new byte[1];
            var position = new byte[12];
            while (!expectedChild.HasExited)
            {
                using var frame = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken);
                frame.CancelAfter(TimeSpan.FromSeconds(15));
                await pipe.ReadExactlyAsync(op.AsMemory(), frame.Token).ConfigureAwait(false);
                if (op[0] == (byte)'Q') return;
                if (op[0] != (byte)'P') throw new InvalidDataException("Unknown Community pipe operation");
                await pipe.ReadExactlyAsync(position.AsMemory(), frame.Token).ConfigureAwait(false);
                var reply = await ExchangePositionAsync(transport, admissionKey, position, frame.Token).ConfigureAwait(false);
                await pipe.WriteAsync(reply.AsMemory(), frame.Token).ConfigureAwait(false);
            }
        }
        finally
        {
            pipe.Dispose();
            // The game child exiting or a malformed IPC frame ends the session; no LAN fallback.
            await transport.LeaveAsync().ConfigureAwait(false);
        }
    }

    // The same position payload and reply codec are exercised against the
    // loopback TLS issuer without substituting or emulating OS pipe identity.
    internal static async Task<byte[]> ExchangePositionAsync(CommunityTransport transport,
        CommunityTransport.PeerKey admissionKey, byte[] position, CancellationToken ct)
    {
        if (position.Length != 12) throw new InvalidDataException("Invalid Community pipe payload length");
        bool generationWire = admissionKey.Valid;
        var pose = new CommunityTransport.Pose(BinaryPrimitives.ReadSingleBigEndian(position.AsSpan(0,4)),
            BinaryPrimitives.ReadSingleBigEndian(position.AsSpan(4,4)),
            BinaryPrimitives.ReadSingleBigEndian(position.AsSpan(8,4)));
        if (!pose.Valid) throw new InvalidDataException("Invalid Community pipe position");
        var samples = await transport.ExchangeFixturePoseAsync(pose, ct, admissionKey).ConfigureAwait(false);
        if (samples.Count > 3) throw new InvalidDataException("Invalid Community pipe snapshot");
        int rowSize = generationWire ? 40 : 17;
        var reply = new byte[2 + rowSize * samples.Count];
        reply[0] = (byte)(generationWire ? 'T' : 'S');
        reply[1] = (byte)samples.Count;
        for (int i = 0; i < samples.Count; i++)
        {
            int offset = 2 + i * rowSize;
            var s = samples[i];
            if (generationWire)
            {
                if (!s.Key.Valid || s.Key.Epoch != admissionKey.Epoch || s.Key == admissionKey ||
                    !s.Key.Epoch.TryWriteBytes(reply.AsSpan(offset,16)))
                    throw new InvalidDataException("Invalid generation snapshot identity");
                BinaryPrimitives.WriteUInt64BigEndian(reply.AsSpan(offset + 16,8), s.Key.Generation);
                offset += 24;
            }
            else reply[offset++] = s.Slot;
            BinaryPrimitives.WriteUInt32BigEndian(reply.AsSpan(offset,4), s.Sequence);
            BinaryPrimitives.WriteSingleBigEndian(reply.AsSpan(offset + 4,4), s.Position.X);
            BinaryPrimitives.WriteSingleBigEndian(reply.AsSpan(offset + 8,4), s.Position.Y);
            BinaryPrimitives.WriteSingleBigEndian(reply.AsSpan(offset + 12,4), s.Position.Z);
        }
        // No token, binding, challenge, account identity or OS save path on the pipe.
        await transport.EnsureActiveFixtureAsync(ct, admissionKey).ConfigureAwait(false);
        return reply;
    }

    public async ValueTask DisposeAsync()
    {
        pipe.Dispose();
        await transport.LeaveAsync().ConfigureAwait(false);
    }
}
