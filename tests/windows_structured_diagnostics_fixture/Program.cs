// SPDX-License-Identifier: GPL-3.0-only
using LibertyLink;
using System.Text.Json;

internal static class Fixture
{
    static readonly DateTimeOffset Start = new(2026, 12, 25, 0, 0, 0, TimeSpan.Zero);
    const string PrivateRepo = "{\"id\":1510728080,\"full_name\":\"thomasek983-maker/LibertyLink\",\"private\":true,\"visibility\":\"private\"}";
    const string FakeSecret = "ghp_FAKE_secret_NeverUpload_ABC123";
    const string FakeIp = "192.168.77.42";
    const string FakePath = @"C:\Users\FakePlayer\Documents\Rockstar Games\GTA IV\SGTA400";
    const string Native = "22:02:45.998 [ERR] EXCEPTION 0xC0000005 (read of 0x00000000) at 0x011F969A in GTAIV.exe+0x9F969A (static VA 0x00DF969A) (thread 6280)";
    const string Asi = "22:02:45.998 [ERR] EXCEPTION 0xC000001D at 0x01112345 in iv-coop.asi+0x12345 (thread 6290)";
    const string Hang = "22:02:45.998 [ERR] HANG: no game tick or frame for 8 s";

    static void Check(bool value, string message) { if (!value) throw new Exception(message); }
    static void CheckSafe(string payload)
    {
        foreach (var secret in new[] { FakeSecret, FakeIp, FakePath, "FakePlayer", "SGTA400", "011F969A", "00000000", "00DF969A", "6280", "6290", "22:02:45", "read of", "EXCEPTION 0x", "iv-coop.asi" })
            Check(!payload.Contains(secret, StringComparison.OrdinalIgnoreCase), "Unsafe detail in exported payload: " + secret);
        using var doc = JsonDocument.Parse(payload);
        Check(doc.RootElement.EnumerateObject().Select(x => x.Name).Order().SequenceEqual(new[] { "body", "title" }), "Unexpected GitHub payload fields");
        Check(doc.RootElement.GetProperty("body").GetString()!.Contains("Build: 1.0-dev.1"), "Missing build");
    }

    sealed class FakeTransport : IPrivateGitHubTransport
    {
        internal string? Repo = PrivateRepo;
        internal bool Deliver;
        internal int Gets, Posts;
        internal List<string> Payloads = new();
        public Task<string?> GetRepositoryAsync(CancellationToken cancellation)
        {
            cancellation.ThrowIfCancellationRequested(); Gets++; return Task.FromResult(Repo);
        }
        public Task<bool> PostIssueAsync(string requestJson, CancellationToken cancellation)
        {
            cancellation.ThrowIfCancellationRequested(); Posts++; Payloads.Add(requestJson); CheckSafe(requestJson); return Task.FromResult(Deliver);
        }
    }

    sealed class BlockingTransport : IPrivateGitHubTransport
    {
        internal TaskCompletionSource Waiting = new(TaskCreationOptions.RunContinuationsAsynchronously);
        internal int Posts;
        public async Task<string?> GetRepositoryAsync(CancellationToken cancellation)
        {
            Waiting.TrySetResult(); await Task.Delay(TimeSpan.FromMinutes(1), cancellation); return PrivateRepo;
        }
        public Task<bool> PostIssueAsync(string requestJson, CancellationToken cancellation) { Posts++; return Task.FromResult(true); }
    }

    static async Task Main()
    {
        string root = Path.Combine(Path.GetTempPath(), "libertylink-structured-report-test-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        try {
            DateTimeOffset now = Start;
            var fake = new FakeTransport();
            string folder = Path.Combine(root, "queue");
            using (var queue = new StructuredReportQueue(folder, new PrivateGitHubSink(fake), () => now))
            using (var reporter = new LauncherDiagnostics(queue)) {
                reporter.ReportFailure(ReportPhase.Preflight);
                await reporter.TickAsync();
                Check(!reporter.Enabled && fake.Gets == 0 && queue.Count == 0, "Default must not collect or transmit");
                Check(reporter.SetEnabled(true), "Opt-in did not persist");
                reporter.ReportFailure(ReportPhase.Preflight);
                reporter.ReportFailure(ReportPhase.Preflight);
                Check(queue.Count == 1, "Duplicate pending event");
                await reporter.TickAsync();
                Check(fake.Gets == 1 && fake.Posts == 1 && queue.Count == 1, "Offline event did not stay queued");
                await reporter.TickAsync();
                Check(fake.Posts == 1, "Retry ran before due time");
                now = now.AddMinutes(1); fake.Deliver = true;
                await reporter.TickAsync();
                Check(fake.Posts == 2 && queue.Count == 0, "Due retry not delivered");
            }
            using (var queue = new StructuredReportQueue(folder, new PrivateGitHubSink(fake), () => now))
            using (var reporter = new LauncherDiagnostics(queue)) {
                Check(reporter.Enabled, "Opt-in didn't survive restart");
                reporter.ReportFailure(ReportPhase.Preflight); await reporter.TickAsync();
                Check(fake.Posts == 2, "Delivered dedup must survive restart");
                string game = Path.Combine(root, "synthetic-game"), plugins = Path.Combine(game, "plugins");
                Directory.CreateDirectory(plugins);
                string log = Path.Combine(plugins, "iv-coop.log");
                // An unchanged preexisting native log cannot be reported.
                File.WriteAllText(log, Native + "\n");
                File.SetLastWriteTimeUtc(log, DateTime.UtcNow.AddMinutes(-2));
                reporter.ArmNativeLog(game);
                await reporter.TickAsync();
                Check(fake.Posts == 2, "Preexisting log was incorrectly reported");
                string malicious = $"{FakeSecret} {FakeIp} {FakePath}\n" +
                    Native + " " + FakeSecret + "\n" +
                    Native.Replace("GTAIV.exe", FakePath) + "\n" +
                    Native.Replace("0x9F969A", "0xFFFFFFFF") + "\n" +
                    Native.Replace("0x00DF969A", "0x00AA0000") + "\n" +
                    Native.Replace("0xC0000005", "0xDEADBEEF") + "\n";
                File.WriteAllText(log, malicious + Native + "\n" + Native + "\n" + Asi + "\n" + Hang + "\n");
                File.SetLastWriteTimeUtc(log, DateTime.UtcNow.AddSeconds(1));
                await reporter.TickAsync();
                Check(queue.Count == 2 && fake.Posts == 3, "Actual reporter did not enqueue exactly 3 typed native events");
                await reporter.TickAsync(); await reporter.TickAsync(); await reporter.TickAsync();
                Check(queue.Count == 0 && fake.Posts == 5, "Native events not flushed exactly once");
                Check(fake.Payloads.Any(p => p.Contains("0x9F969A")) && fake.Payloads.Any(p => p.Contains("0x12345")) &&
                    fake.Payloads.Any(p => p.Contains("NativeWatchdogHangObserved")), "Missing allowlisted fields");
                var persisted = File.ReadAllText(Path.Combine(folder, "structured-diagnostic-queue.json"));
                foreach (var secret in new[] { FakeSecret, FakeIp, FakePath, "011F969A", "00DF969A", "6280", "22:02:45" })
                    Check(!persisted.Contains(secret, StringComparison.OrdinalIgnoreCase), "Raw/source data persisted");
                foreach (var p in fake.Payloads) CheckSafe(p);
                Check(reporter.SetEnabled(false), "Opt-out failed");
                reporter.ReportFailure(ReportPhase.GameLaunch); await reporter.TickAsync();
                Check(!File.Exists(Path.Combine(folder, "structured-diagnostic-queue.json")) &&
                    !File.Exists(Path.Combine(folder, "structured-diagnostics.enabled")) && fake.Posts == 5, "Opt-out did not clear/stop");
            }

            // Public, wrong identity, wrong visibility, missing data and malformed response all stop before POST.
            foreach (var bad in new string?[] { null, "{}", "[]", "not-json", PrivateRepo.Replace("\"private\":true","\"private\":false"),
                PrivateRepo.Replace("1510728080","111"), PrivateRepo.Replace("LibertyLink","Other"),
                PrivateRepo.Replace("\"visibility\":\"private\"","\"visibility\":\"internal\""), PrivateRepo.Replace("1510728080","\"1510728080\"") }) {
                var denied = new FakeTransport { Repo = bad, Deliver = true };
                var result = await new PrivateGitHubSink(denied).SendAsync(ReportEvent.WindowsFailure(ReportPhase.SaveSnapshot), CancellationToken.None);
                Check(result == SinkResult.Blocked && denied.Gets == 1 && denied.Posts == 0, "Wrong destination not blocked");
            }
            var invalid = ReportEvent.WindowsFailure((ReportPhase)999);
            var validator = new FakeTransport { Deliver = true };
            Check(await new PrivateGitHubSink(validator).SendAsync(invalid, CancellationToken.None) == SinkResult.Blocked &&
                validator.Gets == 0 && validator.Posts == 0, "Invalid enum reached transport");
            Check(NativeReportParser.Parse(Native + " " + FakeSecret) is null && NativeReportParser.Parse(Native.Replace("GTAIV.exe", "unknown.dll")) is null, "Parser accepted non-allowlisted text");

            string capFolder = Path.Combine(root, "cap");
            using (var queue = new StructuredReportQueue(capFolder, new PrivateGitHubSink(new FakeTransport()), () => now)) {
                Check(queue.SetEnabled(true), "Cap fixture opt-in failed");
                for(uint i = 0; i < 40; ++i) queue.Enqueue(new ReportEvent(ReportBuild.Development1, ReportPlatform.Windows, ReportPhase.NativeRuntime,
                    ReportCode.NativeAccessViolationObserved, ReportModule.GtaIv, i));
                Check(queue.Count == StructuredReportQueue.MaximumPending, "Queue cap failed");
            }
            var failClosed = new FakeTransport { Deliver = true };
            var queueFile = Path.Combine(capFolder, "structured-diagnostic-queue.json");
            var tampered = File.ReadAllText(queueFile);
            File.WriteAllText(queueFile, tampered.TrimEnd().TrimEnd('}') + ",\"raw\":\"" + FakeSecret + "\"}");
            using (var queue = new StructuredReportQueue(capFolder, new PrivateGitHubSink(failClosed), () => now)) {
                await queue.FlushAsync();
                Check(queue.Count == 0 && failClosed.Posts == 0, "Tampered queue reached transport");
            }

            var blocker = new BlockingTransport();
            using (var queue = new StructuredReportQueue(Path.Combine(root, "cancel"), new PrivateGitHubSink(blocker), () => now)) {
                Check(queue.SetEnabled(true), "Cancel fixture opt-in failed");
                queue.Enqueue(ReportEvent.WindowsFailure(ReportPhase.GameLaunch));
                Task flush = queue.FlushAsync();
                await blocker.Waiting.Task.WaitAsync(TimeSpan.FromSeconds(5));
                Check(queue.SetEnabled(false), "Cancellation opt-out failed");
                await flush.WaitAsync(TimeSpan.FromSeconds(5));
                Check(blocker.Posts == 0 && queue.Count == 0 && !queue.Enabled, "Opt-out failed to cancel pending send");
            }
            Console.WriteLine("Structured diagnostic reporter: default off, strong schema, native parsing, persistence, dedup, queue cap, retry, private destination, tampered-state rejection and opt-out passed (mock transport; no live upload).");
        } finally { Directory.Delete(root, true); }
    }
}

