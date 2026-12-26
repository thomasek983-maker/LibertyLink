// SPDX-License-Identifier: GPL-3.0-only
using System.Net;
using System.Diagnostics;
using System.IO.Pipes;
using System.Security.Authentication;
using System.Security.Cryptography;

namespace LibertyLink;

internal sealed partial class Launcher
{
    static void Check(bool success, string label)
    {
        if (!success) throw new Exception(label);
    }

    static async Task ExpectFailure(Func<Task> operation, string label)
    {
        try { await operation(); }
        catch (Exception e) when (e is IOException or InvalidDataException or InvalidOperationException or
                                      AuthenticationException or HttpRequestException or UnauthorizedAccessException or
                                      System.Net.Sockets.SocketException)
        { return; }
        throw new Exception("Unexpected success: " + label);
    }

    static async Task<Launcher> Register(Uri origin, string name)
    {
        var data = await CommunityRequest(origin, "accounts", null,
            new { username = name, password = Guid.NewGuid().ToString("N") });
        return new Launcher { communityEndpoint = origin, communitySession = CheckedSession(data, name) };
    }

    static string Opaque() => Convert.ToBase64String(RandomNumberGenerator.GetBytes(32)).TrimEnd('=')
        .Replace('+', '-').Replace('/', '_');

    static async Task ExerciseNativePipe(Uri origin, int port, string executable, bool wrongPid, bool frameWorker = false, bool generationWire = false)
    {
        if (!OperatingSystem.IsWindows()) throw new PlatformNotSupportedException("Actual Windows pipe test required");
        var launcher = await Register(origin, wrongPid ? "PipeWrong" : generationWire ? "PipeGen" : frameWorker ? "PipeFrame" : "PipeGood");
        await using var connection = launcher.CreateCommunityTransportFixture(generationWire);
        await connection.JoinFixtureAsync(port);
        await using var bridge = new CommunityNativePipe(connection);
        var start = new ProcessStartInfo(Path.GetFullPath(executable)) { UseShellExecute = false };
        start.ArgumentList.Add(bridge.Name);
        start.ArgumentList.Add(Environment.ProcessId.ToString());
        if (frameWorker) start.ArgumentList.Add(generationWire ? "frame-generation" : "frame");
        using var child = Process.Start(start) ?? throw new Exception("Native fixture did not start");
        using var current = Process.GetCurrentProcess();
        using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(30));
        try
        {
            if (wrongPid)
            {
                await ExpectFailure(() => bridge.RunFixtureAsync(current, timeout.Token), "Wrong pipe client PID");
                await child.WaitForExitAsync(timeout.Token);
                Check(child.ExitCode != 0, "Wrong native client succeeded");
            }
            else
            {
                try { await bridge.RunFixtureAsync(child, timeout.Token); }
                catch (EndOfStreamException) when (frameWorker) { /* orderly worker stop closes pipe */ }
                await child.WaitForExitAsync(timeout.Token);
                Check(child.ExitCode == 0, "Native pipe exchange failed: " + child.ExitCode);
            }
            Check(connection.State == CommunityTransport.ConnectionState.Closed, "Native exit closes Community session");
        }
        finally
        {
            if (!child.HasExited) { child.Kill(entireProcessTree: true); await child.WaitForExitAsync(); }
            await CommunityRequest(origin, "logout", launcher.communitySession, null);
        }
    }

    static async Task ExerciseNativeCancellation(string executable)
    {
        if (!OperatingSystem.IsWindows()) throw new PlatformNotSupportedException();
        var name = CommunityNativePipe.Prefix + Guid.NewGuid().ToString("N");
        using var pipe = new NamedPipeServerStream(name, PipeDirection.InOut, 1, PipeTransmissionMode.Byte,
            PipeOptions.Asynchronous | PipeOptions.CurrentUserOnly, 256, 256);
        var start = new ProcessStartInfo(Path.GetFullPath(executable)) { UseShellExecute = false };
        start.ArgumentList.Add(name);
        start.ArgumentList.Add(Environment.ProcessId.ToString());
        start.ArgumentList.Add("cancel");
        using var child = Process.Start(start) ?? throw new Exception("Native cancellation fixture did not start");
        using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(10));
        try
        {
            await pipe.WaitForConnectionAsync(timeout.Token);
            await pipe.WriteAsync("CIP1"u8.ToArray(), timeout.Token);
            var position = new byte[13];
            await pipe.ReadExactlyAsync(position, timeout.Token);
            Check(position[0] == (byte)'P', "Expected pending native exchange");
            // Intentionally keep the pipe open without returning S. Cancellation
            // must drain actual pending overlapped ReadFile and exit promptly.
            var watch = Stopwatch.StartNew();
            await child.WaitForExitAsync(timeout.Token);
            Check(child.ExitCode == 0 && watch.Elapsed < TimeSpan.FromSeconds(4),
                "Native cancellation did not finish in bound: " + child.ExitCode);
        }
        finally
        {
            if (!child.HasExited) { child.Kill(entireProcessTree: true); await child.WaitForExitAsync(); }
        }
        Console.WriteLine("WINDOWS NATIVE CANCELLATION PASSED: withheld snapshot, bounded worker exit");
    }

    // Real TLS/socket test with a purpose-built generation protocol fixture.
    // No OS trust changes or game/save access. The ordinary legacy test remains unchanged.
    static async Task ExerciseGenerationAsync(string[] args)
    {
        Check(args.Length == 10, "Expected nine generation test ports");
        int[] ports = args.Skip(1).Select(int.Parse).ToArray();
        int tickets = 0;
        await using (var transport = new CommunityTransport((_, prior, _) =>
        {
            Check((tickets == 0) == (prior == null), "Explicit generation join/reconnect");
            tickets++;
            return Task.FromResult(Opaque());
        }, generationWire: true))
        {
            await transport.JoinFixtureAsync(ports[0]);
            var samples = await transport.ExchangeFixturePoseAsync(new(1,2,3));
            Check(samples.Count == 1 && samples[0].Key.Valid &&
                samples[0].Key.Generation == (1ul<<40)+100 && samples[0].Sequence == 5 &&
                samples[0].Position == new CommunityTransport.Pose(4,5,6), "Exact generation row");
            await transport.ReconnectFixtureAsync();
            var own = await transport.ClaimPipeFixtureAsync(default);
            Check(own.Valid && own.Generation == 11 && own.Epoch == samples[0].Key.Epoch, "Fresh generation on reconnect");
            await ExpectFailure(() => transport.ReconnectFixtureAsync(), "Native pipe pins this generation");
            await ExpectFailure(() => transport.ExchangeFixturePoseAsync(new(1,2,3), expected: own with { Generation = 10 }), "Wrong admission key");
            Check((await transport.ExchangeFixturePoseAsync(new(1,2,3), expected: own)).Count == 0, "Empty T accepted");
            Check(tickets == 2, "No hidden admission/fallback");
        }
        foreach (var target in ports.Skip(1).Take(5))
        {
            await using var malformed = new CommunityTransport((_,_,_) => Task.FromResult(Opaque()), generationWire:true);
            await malformed.JoinFixtureAsync(target);
            await ExpectFailure(() => malformed.ExchangeFixturePoseAsync(new(1,2,3)), "Reject malformed generation snapshot");
            Check(malformed.State == CommunityTransport.ConnectionState.Interrupted, "Malformed T closes stream");
        }
        for (int n=6; n<9; n++)
        {
            await using var timeline = new CommunityTransport((_,_,_) => Task.FromResult(Opaque()), generationWire:true);
            await timeline.JoinFixtureAsync(ports[n]);
            var first=(await timeline.ExchangeFixturePoseAsync(new(1,2,3))).Single();
            Check((await timeline.ExchangeFixturePoseAsync(new(1,2,3))).Single()==first,"Stationary peer is still visible");
            Check((await timeline.ExchangeFixturePoseAsync(new(1,2,3))).Single().Sequence==6,"Newer peer motion advances");
            if(n==8) Check((await timeline.ExchangeFixturePoseAsync(new(1,2,3))).Count==0,"Omission removes visibility");
            await ExpectFailure(() => timeline.ExchangeFixturePoseAsync(new(1,2,3)), "Stale peer timeline cannot reach native");
            Check(timeline.State==CommunityTransport.ConnectionState.Interrupted,"Stale timeline interrupts stream");
        }
        Console.WriteLine("GENERATION CLIENT TLS PASSED: B/T, exact 64-bit generation, reconnect and pinning, malformed/legacy rejection");
    }

    static async Task Main(string[] args)
    {
        if (args.Length != 0 && args[0] == "--retired-domain") { await ExerciseRetiredDomainAsync(args); return; }
        if (args.Length != 0 && args[0] == "--domain") { await ExerciseDomainAsync(args); return; }
        if (args.Length != 0 && args[0] == "--generation") { await ExerciseGenerationAsync(args); return; }
        Check(args.Length is 8 or 9 && args.Take(7).All(s => int.TryParse(s, out _)), "Expected loopback fixture ports");
        int port = int.Parse(args[0]), untrustedPort = int.Parse(args[1]), wrongEndpointPort = int.Parse(args[2]), tls12Port = int.Parse(args[3]), malformedPort = int.Parse(args[4]);
        int identityPort = int.Parse(args[5]), lostAckPort = int.Parse(args[6]);
        string barrierDir = args[7];
        var origin = CommunityOrigin();
        Check(origin is not null && origin.Host == "127.0.0.1", "Expected loopback issuer TLS");
        var la = await Register(origin!, "ClientA");
        var lb = await Register(origin!, "ClientB");

        foreach (var target in new[]{(untrustedPort,"Untrusted TLS"),(wrongEndpointPort,"Trusted wrong endpoint"),(tls12Port,"TLS 1.2 only")})
        {
            int calls = 0;
            await using var bad = new CommunityTransport((_, _, _) =>
            {
                calls++;
                return Task.FromResult(Opaque());
            });
            await ExpectFailure(() => bad.JoinFixtureAsync(target.Item1), target.Item2);
            Check(calls == 0 && bad.State == CommunityTransport.ConnectionState.Closed,
                "Invalid TLS must not contact launcher: " + target.Item2);
        }

        await using var a = la.CreateCommunityTransportFixture();
        await using var b = lb.CreateCommunityTransportFixture();
        await a.JoinFixtureAsync(port);
        await b.JoinFixtureAsync(port);
        Check(a.State == CommunityTransport.ConnectionState.Connected &&
              b.State == CommunityTransport.ConnectionState.Connected, "Both peers admitted");
        Check((await a.ExchangeFixturePoseAsync(new(1,2,3))).Count == 0, "No synthetic peer sample yet");
        var bs = await b.ExchangeFixturePoseAsync(new(7,8,9));
        Check(bs.Count == 1 && bs[0].Sequence == 1 && bs[0].Position == new CommunityTransport.Pose(1,2,3),
            "Peer snapshot exact");
        var asnap = await a.ExchangeFixturePoseAsync(new(4,5,6));
        Check(asnap.Count == 1 && asnap[0].Position == new CommunityTransport.Pose(7,8,9),
            "Two-way snapshot");
        var aSlot = bs[0].Slot;
        await a.ReconnectFixtureAsync();
        Check(a.State == CommunityTransport.ConnectionState.Connected, "Reconnect bound to same account");
        await a.ExchangeFixturePoseAsync(new(-1,-2,-3));
        var rebuilt = await b.ExchangeFixturePoseAsync(new(5,6,7));
        Check(rebuilt.Count == 1 && rebuilt[0].Slot == aSlot &&
              rebuilt[0].Sequence == 1 && rebuilt[0].Position == new CommunityTransport.Pose(-1,-2,-3),
            "Reconnect replaced binding and reset sequence");

        try
        {
            await a.ExchangeFixturePoseAsync(new(float.NaN, 0, 0));
            throw new Exception("Non-finite pose accepted");
        }
        catch (ArgumentException) { }
        Check(a.State == CommunityTransport.ConnectionState.Connected, "Invalid local pose was not sent");

        // A logout revokes the live transport; the old session may not reconnect.
        await CommunityRequest(origin!, "logout", lb.communitySession, null);
        await ExpectFailure(() => b.ExchangeFixturePoseAsync(new(1,2,3)), "Logout revocation");
        Check(b.State == CommunityTransport.ConnectionState.Interrupted, "Revoked peer closed");
        await ExpectFailure(() => b.ReconnectFixtureAsync(), "Revoked session reconnect");
        await ExpectFailure(() => b.JoinFixtureAsync(port), "No fast fallback to fresh join");

        // Reconnecting after switching the signed-in identity must fail before entering.
        la.communitySession = lb.communitySession;
        await ExpectFailure(() => a.ReconnectFixtureAsync(), "Changed launcher account");
        Check(a.State == CommunityTransport.ConnectionState.Closed, "Changed identity terminally closed old connection");

        // Once the launcher selection changes, no samples or native handoff
        // may continue under the previous identity, even after switching back.
        var active = await Register(origin!, "ActiveChange");
        var savedSession = active.communitySession;
        await using (var old = active.CreateCommunityTransportFixture())
        {
            await old.JoinFixtureAsync(port);
            active.communitySession = lb.communitySession;
            active.communitySession = savedSession;
            await ExpectFailure(() => old.ExchangeFixturePoseAsync(new(1,2,3)), "Account changed and restored");
            Check(old.State == CommunityTransport.ConnectionState.Closed, "Account generation invalidated active state");
            await ExpectFailure(() => old.ReconnectFixtureAsync(), "Changed account reconnect");
        }
        await CommunityRequest(origin!, "logout", savedSession, null);
        var selected = await Register(origin!, "OriginChange");
        await using (var old = selected.CreateCommunityTransportFixture())
        {
            await old.JoinFixtureAsync(port);
            selected.communityEndpoint = new Uri("https://127.0.0.1:12345");
            await ExpectFailure(() => old.EnsureActiveFixtureAsync(), "Changed origin native handoff");
            Check(old.State == CommunityTransport.ConnectionState.Closed, "Origin invalidated active state");
        }
        await CommunityRequest(origin!, "logout", selected.communitySession, null);

        // Barrier files are test-only, with no credential or game/save data.
        // Wait until the test server has consumed J, change identity, then let A arrive.
        int identityValid = 1;
        await using (var inFlight = new CommunityTransport((_, _, _) => Task.FromResult(Opaque()),
                     () => Volatile.Read(ref identityValid) == 1))
        {
            var pending = inFlight.JoinFixtureAsync(identityPort);
            using var barrierTimeout = new CancellationTokenSource(TimeSpan.FromSeconds(10));
            try
            {
                while (!File.Exists(Path.Combine(barrierDir, "admission-received")))
                    await Task.Delay(20, barrierTimeout.Token);
                Volatile.Write(ref identityValid, 0);
            }
            finally { File.WriteAllText(Path.Combine(barrierDir, "admission-release"), "release"); }
            await ExpectFailure(() => pending, "Changed selection during A");
            Check(inFlight.State == CommunityTransport.ConnectionState.Closed, "In-flight old admission rejected");
        }

        // If a server consumed R but loses A, the old binding is uncertain.
        // Neither another R nor J is permitted on this transport object.
        await using (var uncertain = new CommunityTransport((_, _, _) => Task.FromResult(Opaque())))
        {
            await uncertain.JoinFixtureAsync(lostAckPort);
            await ExpectFailure(() => uncertain.ReconnectFixtureAsync(), "Lost R acknowledgement");
            Check(uncertain.State == CommunityTransport.ConnectionState.Closed, "Uncertain admission closed");
            await ExpectFailure(() => uncertain.ReconnectFixtureAsync(), "Stale R refused");
            await ExpectFailure(() => uncertain.JoinFixtureAsync(lostAckPort), "Implicit J refused");
        }

        // Valid TLS and admission, but server sends two records for one slot. Reject
        // the complete bad snapshot without exposing partial peer state to callers.
        await using var malformed = new CommunityTransport((_, _, _) => Task.FromResult(Opaque()));
        await malformed.JoinFixtureAsync(malformedPort);
        await ExpectFailure(() => malformed.ExchangeFixturePoseAsync(new(1,2,3)), "Duplicate peer slot");
        Check(malformed.State == CommunityTransport.ConnectionState.Interrupted, "Malformed snapshot fails closed");
        await malformed.LeaveAsync();
        Check(malformed.State == CommunityTransport.ConnectionState.Closed, "Explicit leave terminal");
        if (args.Length == 9)
        {
            await ExerciseNativePipe(origin!, port, args[8], false);
            await ExerciseNativePipe(origin!, port, args[8], true);
            if (Environment.GetEnvironmentVariable("LLCT1_TEST_GENERATION") == "1")
                await ExerciseNativePipe(origin!, port, args[8], false, true, true);
            await ExerciseNativeCancellation(args[8]);
            await ExerciseNativePipe(origin!, port, args[8], false, true);
            Console.WriteLine("WINDOWS FRAME WORKER PASSED: nonblocking frame capture and invalidation");
            Console.WriteLine("WINDOWS NATIVE NAMED PIPE PASSED: actual C++ process, PID verification and exit revocation");
        }
        Console.WriteLine("WINDOWS LCT1 CLIENT FIXTURE PASSED: TLS trust, two peers, rotation, revocation, identity lock, in-flight change, uncertain reconnect, malformed snapshot");
    }
}
