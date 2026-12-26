// SPDX-License-Identifier: GPL-3.0-only
using System.Net;
using System.Diagnostics;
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

    static async Task ExerciseNativePipe(Uri origin, int port, string executable, bool wrongPid)
    {
        if (!OperatingSystem.IsWindows()) throw new PlatformNotSupportedException("Actual Windows pipe test required");
        var launcher = await Register(origin, wrongPid ? "PipeWrong" : "PipeGood");
        await using var connection = launcher.CreateCommunityTransportFixture();
        await connection.JoinFixtureAsync(port);
        await using var bridge = new CommunityNativePipe(connection);
        var start = new ProcessStartInfo(Path.GetFullPath(executable)) { UseShellExecute = false };
        start.ArgumentList.Add(bridge.Name);
        start.ArgumentList.Add(Environment.ProcessId.ToString());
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
                await bridge.RunFixtureAsync(child, timeout.Token);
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

    static async Task Main(string[] args)
    {
        Check(args.Length is 5 or 6 && args.Take(5).All(s => int.TryParse(s, out _)), "Expected loopback fixture ports");
        int port = int.Parse(args[0]), untrustedPort = int.Parse(args[1]), wrongEndpointPort = int.Parse(args[2]), tls12Port = int.Parse(args[3]), malformedPort = int.Parse(args[4]);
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
        Check(a.State == CommunityTransport.ConnectionState.Interrupted, "Changed identity closed old connection");

        // Valid TLS and admission, but server sends two records for one slot. Reject
        // the complete bad snapshot without exposing partial peer state to callers.
        await using var malformed = new CommunityTransport((_, _, _) => Task.FromResult(Opaque()));
        await malformed.JoinFixtureAsync(malformedPort);
        await ExpectFailure(() => malformed.ExchangeFixturePoseAsync(new(1,2,3)), "Duplicate peer slot");
        Check(malformed.State == CommunityTransport.ConnectionState.Interrupted, "Malformed snapshot fails closed");
        await malformed.LeaveAsync();
        Check(malformed.State == CommunityTransport.ConnectionState.Closed, "Explicit leave terminal");
        if (args.Length == 6)
        {
            await ExerciseNativePipe(origin!, port, args[5], false);
            await ExerciseNativePipe(origin!, port, args[5], true);
            Console.WriteLine("WINDOWS NATIVE NAMED PIPE PASSED: actual C++ process, PID verification and exit revocation");
        }
        Console.WriteLine("WINDOWS LCT1 CLIENT FIXTURE PASSED: TLS trust, two peers, rotation, revocation, identity lock, malformed snapshot");
    }
}
