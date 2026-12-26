// SPDX-License-Identifier: GPL-3.0-only
using LibertyLink;
using System.Text.Json;

internal static class Fixture
{
    static readonly DateTimeOffset Start = new(2000, 1, 1, 0, 0, 0, TimeSpan.Zero);
    const string PrivateRepo = "{\"id\":1510728080,\"full_name\":\"thomasek983-maker/LibertyLink\",\"private\":true,\"visibility\":\"private\"}";
    const string FakeSecret = "ghp_FAKE_secret_NeverUpload_ABC123";
    const string FakeIp = "192.168.77.42";
    const string FakePath = @"C:\Users\FakePlayer\Documents\Rockstar Games\GTA IV\SGTA400";
    // Fully fabricated timestamp, fault/instruction addresses, static VA, offset and thread IDs; not a captured log.
    const string Native = "01:02:03.456 [ERR] EXCEPTION 0xC0000005 (read of 0x0BADF00D) at 0x0F1234AB in GTAIV.exe+0x1234AB (static VA 0x005234AB) (thread 123456789)";
    const string Asi = "01:02:03.456 [ERR] EXCEPTION 0xC000001D at 0x0E012345 in iv-coop.asi+0x12345 (thread 987654321)";
    const string Hang = "01:02:03.456 [ERR] HANG: no game tick or frame for 8 s";

    static void Check(bool value, string message) { if (!value) throw new Exception(message); }
    static void CheckSafe(string payload)
    {
        foreach (var secret in new[] { FakeSecret, FakeIp, FakePath, "FakePlayer", "SGTA400", "0F1234AB", "0BADF00D", "005234AB", "123456789", "987654321", "01:02:03", "read of", "EXCEPTION 0x", "iv-coop.asi" })
            Check(!payload.Contains(secret, StringComparison.OrdinalIgnoreCase), "Unsafe detail in exported payload: " + secret);
        using var doc = JsonDocument.Parse(payload);
        Check(doc.RootElement.EnumerateObject().Select(x => x.Name).Order().SequenceEqual(new[] { "body", "title" }), "Unexpected GitHub payload fields");
        Check(doc.RootElement.GetProperty("body").GetString()!.Contains("Build: 1.0-dev.1"), "Missing build");
    }

    sealed class FakeTransport : IPrivateGitHubTransport
    {
        internal string? Repo = PrivateRepo;
        internal bool Deliver;
        internal bool ThrowOnGet;
        internal int Gets, Posts;
        internal List<string> Payloads = new();
        public Task<string?> GetRepositoryAsync(CancellationToken cancellation)
        {
            cancellation.ThrowIfCancellationRequested(); Gets++; if (ThrowOnGet) throw new IOException(FakeSecret); return Task.FromResult(Repo);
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
            using (var queue = new StructuredReportQueue(folder, new PrivateGitHubSink(fake, allowMockDelivery: true), () => now))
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
            using (var queue = new StructuredReportQueue(folder, new PrivateGitHubSink(fake, allowMockDelivery: true), () => now))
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
                    Native.Replace("0x1234AB", "0xFFFFFFFF") + "\n" +
                    Native.Replace("0x005234AB", "0x00AA0000") + "\n" +
                    Native.Replace("0xC0000005", "0xDEADBEEF") + "\n";
                File.WriteAllText(log, malicious + Native + "\n" + Native + "\n" + Asi + "\n" + Hang + "\n");
                File.SetLastWriteTimeUtc(log, DateTime.UtcNow.AddSeconds(1));
                await reporter.TickAsync();
                Check(queue.Count == 2 && fake.Posts == 3, "Actual reporter did not enqueue exactly 3 typed native events");
                await reporter.TickAsync(); await reporter.TickAsync(); await reporter.TickAsync();
                Check(queue.Count == 0 && fake.Posts == 5, "Native events not flushed exactly once");
                Check(fake.Payloads.Any(p => p.Contains("0x1234AB")) && fake.Payloads.Any(p => p.Contains("0x12345")) &&
                    fake.Payloads.Any(p => p.Contains("NativeWatchdogHangObserved")), "Missing allowlisted fields");
                var persisted = File.ReadAllText(Path.Combine(folder, "structured-diagnostic-queue.json"));
                foreach (var secret in new[] { FakeSecret, FakeIp, FakePath, "0F1234AB", "005234AB", "123456789", "01:02:03" })
                    Check(!persisted.Contains(secret, StringComparison.OrdinalIgnoreCase), "Raw/source data persisted");
                foreach (var p in fake.Payloads) CheckSafe(p);
                Check(reporter.SetEnabled(false), "Opt-out failed");
                reporter.ReportFailure(ReportPhase.GameLaunch); await reporter.TickAsync();
                Check(!File.Exists(Path.Combine(folder, "structured-diagnostic-queue.json")) &&
                    !File.Exists(Path.Combine(folder, "structured-diagnostics.enabled")) && fake.Posts == 5, "Opt-out did not clear/stop");
            }

            // The public repository requires complete production suspension.
            // Even a stale/cached private claim, valid private response, missing
            // response, public response or error never reaches any transport.
            foreach (var scenario in new[] {
                new FakeTransport { Repo = PrivateRepo, Deliver = true }, // private
                new FakeTransport { Repo = PrivateRepo.Replace("\"private\":true", "\"private\":false"), Deliver = true }, // public
                new FakeTransport { Repo = null, Deliver = true }, // missing
                new FakeTransport { ThrowOnGet = true, Deliver = true }, // error
                new FakeTransport { Repo = PrivateRepo, Deliver = true } // stale private claim
            }) {
                Check(await new PrivateGitHubSink(scenario).SendAsync(ReportEvent.WindowsFailure(ReportPhase.SaveSnapshot), CancellationToken.None) == SinkResult.Blocked &&
                    scenario.Gets == 0 && scenario.Posts == 0 && scenario.Payloads.Count == 0, "Production pause consulted or sent to transport");
            }
            // Existing opt-in remains a sanitized local queue in the public build.
            string localOnlyFolder = Path.Combine(root, "local-only");
            var unseen = new FakeTransport { Repo = PrivateRepo, Deliver = true };
            using (var localOnly = new StructuredReportQueue(localOnlyFolder, new PrivateGitHubSink(unseen), () => now)) {
                Check(localOnly.SetEnabled(true), "Local-only opt-in failed");
                localOnly.Enqueue(ReportEvent.WindowsFailure(ReportPhase.Preflight));
                await localOnly.FlushAsync();
                Check(localOnly.Count == 1 && unseen.Gets == 0 && unseen.Posts == 0, "Paused local queue sent or lost diagnostic");
            }
            using (var localOnly = new StructuredReportQueue(localOnlyFolder, new PrivateGitHubSink(unseen), () => now)) {
                Check(localOnly.Enabled && localOnly.Count == 1, "Paused local queue did not persist");
                Check(localOnly.SetEnabled(false) && !File.Exists(Path.Combine(localOnlyFolder, "structured-diagnostic-queue.json")), "Paused queue opt-out did not clear");
            }
            // This real production adapter is now an inert local stub, not a
            // process launcher. Direct calls cannot perform GET or POST.
            var inert = new ProgramFilesGhTransport();
            Check(await inert.GetRepositoryAsync(CancellationToken.None) is null &&
                !await inert.PostIssueAsync(FakeSecret, CancellationToken.None), "Production transport is not inert");
            var failedPrivacy = new FakeTransport { ThrowOnGet = true, Deliver = true };
            Check(await new PrivateGitHubSink(failedPrivacy, allowMockDelivery: true).SendAsync(ReportEvent.WindowsFailure(ReportPhase.Preflight), CancellationToken.None) == SinkResult.Blocked &&
                failedPrivacy.Gets == 1 && failedPrivacy.Posts == 0, "Mock privacy error must block without payload");

            // Public, wrong identity, wrong visibility, missing data and malformed response all stop before POST.
            foreach (var bad in new string?[] { null, "{}", "[]", "not-json", PrivateRepo.Replace("\"private\":true","\"private\":false"),
                PrivateRepo.Replace("1510728080","111"), PrivateRepo.Replace("LibertyLink","Other"),
                PrivateRepo.Replace("\"visibility\":\"private\"","\"visibility\":\"internal\""), PrivateRepo.Replace("1510728080","\"1510728080\""), PrivateRepo.Replace("\"private\":true","\"private\":false,\"private\":true"), PrivateRepo.Replace("\"private\":true","\"private\":true,\"extra\":true") }) {
                var denied = new FakeTransport { Repo = bad, Deliver = true };
                var result = await new PrivateGitHubSink(denied, allowMockDelivery: true).SendAsync(ReportEvent.WindowsFailure(ReportPhase.SaveSnapshot), CancellationToken.None);
                Check(result == SinkResult.Blocked && denied.Gets == 1 && denied.Posts == 0, "Wrong destination not blocked");
            }
            var invalid = ReportEvent.WindowsFailure((ReportPhase)999);
            var validator = new FakeTransport { Deliver = true };
            Check(await new PrivateGitHubSink(validator, allowMockDelivery: true).SendAsync(invalid, CancellationToken.None) == SinkResult.Blocked &&
                validator.Gets == 0 && validator.Posts == 0, "Invalid enum reached transport");
            Check(NativeReportParser.Parse(Native + " " + FakeSecret) is null && NativeReportParser.Parse(Native.Replace("GTAIV.exe", "unknown.dll")) is null, "Parser accepted non-allowlisted text");

            string capFolder = Path.Combine(root, "cap");
            using (var queue = new StructuredReportQueue(capFolder, new PrivateGitHubSink(new FakeTransport(), allowMockDelivery: true), () => now)) {
                Check(queue.SetEnabled(true), "Cap fixture opt-in failed");
                for(uint i = 0; i < 40; ++i) queue.Enqueue(new ReportEvent(ReportBuild.Development1, ReportPlatform.Windows, ReportPhase.NativeRuntime,
                    ReportCode.NativeAccessViolationObserved, ReportModule.GtaIv, i));
                Check(queue.Count == StructuredReportQueue.MaximumPending, "Queue cap failed");
            }
            var failClosed = new FakeTransport { Deliver = true };
            var queueFile = Path.Combine(capFolder, "structured-diagnostic-queue.json");
            var tampered = File.ReadAllText(queueFile);
            File.WriteAllText(queueFile, tampered.TrimEnd().TrimEnd('}') + ",\"raw\":\"" + FakeSecret + "\"}");
            using (var queue = new StructuredReportQueue(capFolder, new PrivateGitHubSink(failClosed, allowMockDelivery: true), () => now)) {
                await queue.FlushAsync();
                Check(queue.Count == 0 && failClosed.Posts == 0, "Tampered queue reached transport");
            }

            var blocker = new BlockingTransport();
            using (var queue = new StructuredReportQueue(Path.Combine(root, "cancel"), new PrivateGitHubSink(blocker, allowMockDelivery: true), () => now)) {
                Check(queue.SetEnabled(true), "Cancel fixture opt-in failed");
                queue.Enqueue(ReportEvent.WindowsFailure(ReportPhase.GameLaunch));
                Task flush = queue.FlushAsync();
                await blocker.Waiting.Task.WaitAsync(TimeSpan.FromSeconds(5));
                Check(queue.SetEnabled(false), "Cancellation opt-out failed");
                await flush.WaitAsync(TimeSpan.FromSeconds(5));
                Check(blocker.Posts == 0 && queue.Count == 0 && !queue.Enabled, "Opt-out failed to cancel pending send");
            }
            Console.WriteLine("Structured diagnostic reporter: default off, strong schema, native parsing, persistence, dedup, queue cap, retry, private destination, tampered-state rejection and opt-out passed (mock-only private policy, production hard-paused; no live upload).");
        } finally { Directory.Delete(root, true); }
    }
}

