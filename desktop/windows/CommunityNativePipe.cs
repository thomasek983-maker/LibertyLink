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
    private readonly bool domainFixture;
    private readonly bool sceneFixture;
    private readonly bool officialPreview;
    internal string Name { get; }
    internal const string Prefix = "llct1-";
    internal const int OfficialPreviewWindowMs = 5*60*1000;

    internal CommunityNativePipe(CommunityTransport connected, bool domainFixture = false, bool sceneFixture = false, bool officialPreview = false)
    {
        if (!OperatingSystem.IsWindows()) throw new PlatformNotSupportedException("Windows native pipe only");
        if (officialPreview) {
            if (!connected.IsOfficialBeta || !connected.CanEnterPreview || !sceneFixture || domainFixture)
                throw new InvalidOperationException("Official preview requires an idle account-bound transport");
        } else if (connected.IsOfficialBeta || connected.State != CommunityTransport.ConnectionState.Connected)
            throw new InvalidOperationException("Authenticated Community fixture connection required");
        this.officialPreview=officialPreview;
        if (domainFixture && !connected.SupportsSharedDomainFixture)
            throw new InvalidOperationException("Shared domain fixture required");
        if (sceneFixture && (domainFixture || !connected.SupportsScenePipeFixture))
            throw new InvalidOperationException("Explicit pinned scene-only stage required");
        this.domainFixture = domainFixture;
        this.sceneFixture = sceneFixture;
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
        if (officialPreview) throw new InvalidOperationException("Use the official game handoff");
        if (Interlocked.Exchange(ref started, 1) != 0) throw new InvalidOperationException("Pipe already used");
        try
        {
            var admissionKey = await transport.ClaimPipeFixtureAsync(cancellationToken).ConfigureAwait(false);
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
                await pipe.WriteAsync(CommunityNativeDomain.Greeting(admissionKey,domainFixture,sceneFixture).AsMemory(), admission.Token).ConfigureAwait(false);
            }
            while (!expectedChild.HasExited)
            {
                using var frame = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken);
                frame.CancelAfter(TimeSpan.FromSeconds(15));
                if (!await CommunityNativeDomain.ExchangeFrameAsync(pipe,transport,admissionKey,domainFixture,frame.Token,sceneFixture).ConfigureAwait(false))
                    return;
            }
        }
        finally
        {
            pipe.Dispose();
            // The game child exiting or a malformed IPC frame ends the session; no LAN fallback.
            await transport.LeaveAsync().ConfigureAwait(false);
        }
    }

    // Official launcher starts the selected game via its normal launcher.
    // The random pipe name is advertised through volatile local discovery. Accept the OS
    // connecting PID only after exact executable path/hash, process creation
    // window and interactive session checks. The account stays in the launcher.
    internal async Task RunOfficialPreviewAsync(string expectedGame, string expectedHash, DateTime earliestUtc,
        Action connected, CancellationToken ct)
    {
        if (!officialPreview || Interlocked.Exchange(ref started,1)!=0)
            throw new InvalidOperationException("Official preview pipe already used or unavailable");
        using var identity=CancellationTokenSource.CreateLinkedTokenSource(ct,transport.IdentityChanged);
        ct=identity.Token;
        try {
            using var wait=CancellationTokenSource.CreateLinkedTokenSource(ct);
            wait.CancelAfter(TimeSpan.FromMilliseconds(OfficialPreviewWindowMs));
            try {await pipe.WaitForConnectionAsync(wait.Token).ConfigureAwait(false);}
            catch(OperationCanceledException) when(!ct.IsCancellationRequested) {
                throw new IOException("GTA IV did not connect within five minutes. Start the selected game through Steam/Rockstar and enter on-foot free roam.");
            }
            if(!GetNamedPipeClientProcessId(pipe.SafePipeHandle,out uint pid) || pid==0 ||
               !GetNamedPipeClientSessionId(pipe.SafePipeHandle,out uint sid))
                throw new UnauthorizedAccessException("GTA IV did not provide its process identity");
            using var current=Process.GetCurrentProcess();
            using var game=Process.GetProcessById(checked((int)pid));
            _=game.SafeHandle;
            if(game.HasExited || sid!=(uint)current.SessionId || game.SessionId!=current.SessionId ||
               game.StartTime.ToUniversalTime()<earliestUtc ||
               !string.Equals(Path.GetFullPath(game.MainModule?.FileName??""),Path.GetFullPath(expectedGame),StringComparison.OrdinalIgnoreCase) ||
               GameInstall.Hash(expectedGame)!=expectedHash)
                throw new UnauthorizedAccessException("Unexpected Community game process");
            // Admit only after the actual game has loaded into a stable
            // free-roam frame; no server slot is reserved during startup.
            using var join=CancellationTokenSource.CreateLinkedTokenSource(ct);
            join.CancelAfter(TimeSpan.FromSeconds(30));
            await transport.EnterPreviewAsync(null,join.Token).ConfigureAwait(false);
            var admission=await transport.ClaimPipeFixtureAsync(join.Token).ConfigureAwait(false);
            if(game.HasExited||!GetNamedPipeClientProcessId(pipe.SafePipeHandle,out uint again)||again!=pid)
                throw new UnauthorizedAccessException("Game handoff changed during admission");
            await pipe.WriteAsync(CommunityNativeDomain.Greeting(admission,false,true).AsMemory(),join.Token).ConfigureAwait(false);
            connected();
            await PumpPreviewAsync(pipe,transport,admission,ct).ConfigureAwait(false);
        }catch(OperationCanceledException) when(transport.IdentityChanged.IsCancellationRequested) {
            throw new InvalidOperationException("Community account or origin changed; fresh session required");
        }finally{
            pipe.Dispose();
            await transport.LeaveAsync().ConfigureAwait(false);
        }
    }

    // Serves P and W while always listening for the next operation, so that the
    // game can leave during a slow server reply. The game sends nothing before
    // the previous reply except Q; the caller then sends Q to the server.
    internal static async Task PumpPreviewAsync(Stream pipe, CommunityTransport transport,
        CommunityTransport.PeerKey admission, CancellationToken ct)
    {
        // Identity is a cancellation event, not something we discover only on the next P.
        // The caller's finally still owns the original transport and sends its Q.
        using var identity=CancellationTokenSource.CreateLinkedTokenSource(ct,transport.IdentityChanged);
        try { await PumpPreviewCoreAsync(pipe,transport,admission,identity.Token).ConfigureAwait(false); }
        catch(OperationCanceledException) when(transport.IdentityChanged.IsCancellationRequested) {
            throw new InvalidOperationException("Community account or origin changed; fresh session required");
        }
    }

    private static async Task PumpPreviewCoreAsync(Stream pipe, CommunityTransport transport,
        CommunityTransport.PeerKey admission, CancellationToken ct)
    {
        async Task<byte> Operation()
        {
            var one=new byte[1];
            await pipe.ReadExactlyAsync(one.AsMemory(),ct).ConfigureAwait(false);
            return one[0];
        }
        static void Observe(Task task)=>_=task.ContinueWith(t=>_=t.Exception,CancellationToken.None,
            TaskContinuationOptions.OnlyOnFaulted,TaskScheduler.Default);
        var next=Operation();
        Observe(next);
        while(true) {
            using var frame=CancellationTokenSource.CreateLinkedTokenSource(ct);
            frame.CancelAfter(TimeSpan.FromSeconds(15));
            byte operation=await next.WaitAsync(frame.Token).ConfigureAwait(false);
            if(operation==(byte)'Q')return;
            Task<byte[]> work;
            if(operation==(byte)'P') {
                var position=new byte[12];
                await pipe.ReadExactlyAsync(position.AsMemory(),frame.Token).ConfigureAwait(false);
                work=ExchangePositionAsync(transport,admission,position,frame.Token);
            }
            else if(operation==(byte)'W')work=CommunityNativeDomain.ExchangeSceneAsync(transport,admission,frame.Token);
            else throw new InvalidDataException("Invalid Community preview operation");
            Observe(work);
            next=Operation();
            Observe(next);
            if(await Task.WhenAny(work,next).ConfigureAwait(false)==next&&!work.IsCompleted) {
                if(await next.ConfigureAwait(false)==(byte)'Q')return;
                throw new InvalidDataException("Unexpected Community preview operation");
            }
            var reply=await work.ConfigureAwait(false);
            await pipe.WriteAsync(reply.AsMemory(),frame.Token).ConfigureAwait(false);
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

    // A pipe that was never advertised: nobody can be connected to it.
    internal void Abandon()=>pipe.Dispose();

    public async ValueTask DisposeAsync()
    {
        pipe.Dispose();
        // A preview transport outlives this one-use pipe and may still resume.
        await transport.LeaveAsync().ConfigureAwait(false);
    }
}
