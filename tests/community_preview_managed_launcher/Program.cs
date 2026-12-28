// SPDX-License-Identifier: GPL-3.0-only
// Real CommunityTransport and CommunityNativePipe.PumpPreviewAsync in place of
// the Python reference launcher of verify-preview-session.py. Disposable
// loopback stage only: bindings printed here belong to a temporary issuer.
using System.Net.Http.Json;
using System.Net.Sockets;
using System.Reflection;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;

namespace LibertyLink;

// RunOfficialPreviewAsync (exact Windows game process check) is never called.
internal static class GameInstall
{
    internal static string Hash(string path) => throw new NotSupportedException(path);
}

internal static class ManagedLauncher
{
    private static void Say(string line) { lock (Console.Out) { Console.WriteLine(line); Console.Out.Flush(); } }

    // args: directory, issuer port, relay port, leaf certificate (PEM); token on stdin
    private static async Task<int> Main(string[] args)
    {
        string directory = args[0], token = Console.ReadLine() ?? throw new InvalidOperationException("Token required");
        int issuer = int.Parse(args[1]), relay = int.Parse(args[2]);
        using var leaf = X509Certificate2.CreateFromPem(await File.ReadAllTextAsync(args[3]));
        using var http = new HttpClient { BaseAddress = new Uri($"http://127.0.0.1:{issuer}/"), Timeout = TimeSpan.FromSeconds(5) };
        http.DefaultRequestHeaders.Authorization = new("Bearer", token);
        // Exercise the real Launcher generation setters and capture; no official network calls.
        Environment.SetEnvironmentVariable("LL_COMMUNITY_ORIGIN", "https://127.0.0.1");
        var launcher = new Launcher();
        var identity = launcher.CaptureLocalTestIdentity(token);
        string kind = "";
        await using var transport = new CommunityTransport(async (challenge, previous, ct) =>
        {
            kind = previous is null ? "j" : "r";
            using var reply = await http.PostAsJsonAsync("v1/entry", new { version = 1, server = "official-community",
                context = "Community", mode = "Freeroam", challenge, previous }, ct);
            if (!reply.IsSuccessStatusCode) throw new HttpRequestException(null, null, reply.StatusCode);
            var value = await reply.Content.ReadFromJsonAsync<System.Text.Json.JsonElement>(ct);
            return value.GetProperty("ticket").GetString()!;
        }, identity.Current, generationWire: true, sharedGeneration: true,
           stageLeafDer: leaf.RawData, stageSceneClock: true, identityChanged: identity.Changed);
        var binding = typeof(CommunityTransport).GetField("binding", BindingFlags.NonPublic | BindingFlags.Instance)!;
        _ = Task.Run(() => { while (Console.ReadLine() is { } line) if (line == "identity") identity.SwitchAwayAndBack(); Environment.Exit(0); });

        while (true)
        {
            string name = CommunityNativePipe.Prefix + Convert.ToHexString(RandomNumberGenerator.GetBytes(16)).ToLowerInvariant();
            string path = Path.Combine(directory, name), descriptor = Path.Combine(directory, "descriptor");
            Say("handoff " + name);
            using var listener = new Socket(AddressFamily.Unix, SocketType.Stream, ProtocolType.Unspecified);
            listener.Bind(new UnixDomainSocketEndPoint(path));
            listener.Listen(1);
            // The real encoder; only the OS mapping is replaced by a file.
            await File.WriteAllBytesAsync(descriptor + ".tmp", CommunityPreviewRendezvous.Encode(name, 4242, 7, Environment.TickCount64 + 299000));
            File.Move(descriptor + ".tmp", descriptor, true);
            try
            {
                using var socket = await listener.AcceptAsync();
                await using var game = new NetworkStream(socket, ownsSocket: false);
                using var join = new CancellationTokenSource(TimeSpan.FromSeconds(30));
                await transport.EnterPreviewAsync(relay, join.Token);
                var key = await transport.ClaimPipeFixtureAsync(join.Token);
                var greeting = CommunityNativeDomain.Greeting(key, false, true);
                Say($"admitted {kind} {binding.GetValue(transport)} {Convert.ToHexString(greeting.AsSpan(4))}");
                await game.WriteAsync(greeting, join.Token);
                await CommunityNativePipe.PumpPreviewAsync(new Counting(game), transport, key, CancellationToken.None);
                Say("trace Q");
            }
            catch (HttpRequestException e) when ((int?)e.StatusCode is 409 or 429 or >= 500 or null) { Say("trace http"); }
            catch (Exception e) when (e is IOException or SocketException or ObjectDisposedException or OperationCanceledException) { Say("trace " + e.GetType().Name); }
            catch (Exception e)
            {
                Say("left " + await transport.LeaveAsync());
                Say("fatal " + ((e as HttpRequestException)?.StatusCode is { } status ? (int)status : e is InvalidOperationException ? 1 : 2));
                await Task.Delay(Timeout.Infinite);
            }
            Say("left " + await transport.LeaveAsync());
            File.Delete(descriptor);
            File.Delete(path);
            await Task.Delay(250);
        }
    }

    // Reports each complete P/T reply (scene replies start with 'w').
    private sealed class Counting(Stream inner) : Stream
    {
        public override async ValueTask WriteAsync(ReadOnlyMemory<byte> data, CancellationToken ct = default)
        {
            bool pose = data.Span[0] == (byte)'T';
            await inner.WriteAsync(data, ct);
            if (pose) Say("pose");
        }
        public override ValueTask<int> ReadAsync(Memory<byte> data, CancellationToken ct = default) => inner.ReadAsync(data, ct);
        public override bool CanRead => true;
        public override bool CanWrite => true;
        public override bool CanSeek => false;
        public override long Length => throw new NotSupportedException();
        public override long Position { get => throw new NotSupportedException(); set => throw new NotSupportedException(); }
        public override void Flush() => inner.Flush();
        public override int Read(byte[] buffer, int offset, int count) => throw new NotSupportedException();
        public override long Seek(long offset, SeekOrigin origin) => throw new NotSupportedException();
        public override void SetLength(long value) => throw new NotSupportedException();
        public override void Write(byte[] buffer, int offset, int count) => throw new NotSupportedException();
    }
}

// Fixture-only helper: uses production selection setters and capture exactly as
// CreateOfficialCommunityBeta does, but does NOT construct the official transport.
internal sealed partial class Launcher
{
    internal (Func<bool> Current, CancellationToken Changed, Action SwitchAwayAndBack) CaptureLocalTestIdentity(string token)
    {
        communityEndpoint = CommunityOrigin(); communitySession = token;
        var captured = CaptureCommunityIdentity();
        return (() => IsCommunityIdentityCurrent(captured), captured.Changed,
            () => { communitySession = null; communitySession = token; });
    }
}
