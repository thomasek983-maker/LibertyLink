// SPDX-License-Identifier: GPL-3.0-only
using System.Diagnostics;
using System.Globalization;
using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;
using System.Text.RegularExpressions;

namespace LibertyLink;

// Only these typed, finite vocabularies can cross the diagnostic upload boundary.
// No exception text, process command lines, log lines, IDs, IPs, file names or paths.
internal enum ReportBuild { Development1 = 2 }
internal enum ReportPlatform { Windows = 1 }
internal enum ReportPhase { ModuleMaintenance = 1, Preflight = 2, SaveSnapshot = 3, GameLaunch = 4, NetworkDiscovery = 5, RelayVerification = 6, NativeRuntime = 7 }
internal enum ReportCode { OperationFailed = 1, NativeAccessViolationObserved = 2, NativeIllegalInstructionObserved = 3, NativeStackOverflowObserved = 4, NativeDivideByZeroObserved = 5, NativePrivilegedInstructionObserved = 6, NativeFailFastObserved = 7, NativeWatchdogHangObserved = 8 }
internal enum ReportModule { None = 0, GtaIv = 1, LibertyLinkNative = 2 }

internal sealed record ReportEvent(ReportBuild Build, ReportPlatform Platform, ReportPhase Phase,
    ReportCode Code, ReportModule Module, uint Offset)
{
    internal static ReportEvent WindowsFailure(ReportPhase phase) =>
        new(ReportBuild.Development1, ReportPlatform.Windows, phase, ReportCode.OperationFailed, ReportModule.None, 0);

    internal bool IsValid =>
        Enum.IsDefined(Build) && Enum.IsDefined(Platform) && Enum.IsDefined(Phase) &&
        Enum.IsDefined(Code) && Enum.IsDefined(Module) &&
        (Code == ReportCode.OperationFailed
            ? Phase != ReportPhase.NativeRuntime && Module == ReportModule.None && Offset == 0
            : Phase == ReportPhase.NativeRuntime &&
              (Code == ReportCode.NativeWatchdogHangObserved
                  ? Module == ReportModule.None && Offset == 0
                  : Module == ReportModule.GtaIv ? Offset < 0x02000000
                    : Module == ReportModule.LibertyLinkNative && Offset < 0x01000000));

    // Issue text is regenerated exclusively from validated fields, never from persisted JSON or the raw log.
    internal string IssueBody()
    {
        if (!IsValid) throw new InvalidOperationException("Invalid diagnostic event.");
        string module = Module switch { ReportModule.GtaIv => "GTAIV", ReportModule.LibertyLinkNative => "LibertyLinkNative", _ => "None" };
        return "Automatic structured diagnostic (schema 1). Native exceptions are observations, not proof of a fatal crash.\n\n" +
            "Build: 1.0-dev.1\nPlatform: " + Platform + "\nPhase: " + Phase + "\nCode: " + Code + "\nModule: " + module +
            "\nModule-relative offset: " + (Module == ReportModule.None ? "n/a" : "0x" + Offset.ToString("X", CultureInfo.InvariantCulture));
    }
}

internal static class NativeReportParser
{
    // Match the exact pinned Windows native logger shape; no general-purpose redaction.
    // The local timestamp, absolute instruction address, fault address, static VA and thread ID
    // are intentionally not captured into the report schema.
    private const string Prefix = @"\A[0-9]{2}:[0-9]{2}:[0-9]{2}\.[0-9]{3} \[ERR\] ";
    private static readonly Regex ExceptionLine = new(Prefix +
        @"EXCEPTION 0x(?<code>[0-9A-F]{8})(?: \((?:read|write|execute) of 0x[0-9A-F]{8}\))? at 0x[0-9A-F]{8} in (?<module>GTAIV\.exe|iv-coop\.asi)\+0x(?<offset>[0-9A-F]{1,8})(?: \(static VA 0x(?<static>[0-9A-F]{8})\))? \(thread [0-9]{1,10}\)\z",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant | RegexOptions.NonBacktracking);
    private static readonly Regex HangLine = new(Prefix + @"HANG: no game tick or frame for 8 s\z",
        RegexOptions.CultureInvariant | RegexOptions.NonBacktracking);

    internal static ReportEvent? Parse(string line)
    {
        if (line.Length > 256) return null;
        if (HangLine.IsMatch(line)) return new(ReportBuild.Development1, ReportPlatform.Windows,
            ReportPhase.NativeRuntime, ReportCode.NativeWatchdogHangObserved, ReportModule.None, 0);
        Match m = ExceptionLine.Match(line);
        if (!m.Success) return null;
        const NumberStyles hex = NumberStyles.AllowHexSpecifier;
        if (!uint.TryParse(m.Groups["code"].Value, hex, CultureInfo.InvariantCulture, out uint rawCode) ||
            !uint.TryParse(m.Groups["offset"].Value, hex, CultureInfo.InvariantCulture, out uint offset)) return null;
        ReportCode? code = rawCode switch {
            0xC0000005 => ReportCode.NativeAccessViolationObserved,
            0xC000001D => ReportCode.NativeIllegalInstructionObserved,
            0xC00000FD => ReportCode.NativeStackOverflowObserved,
            0xC0000094 => ReportCode.NativeDivideByZeroObserved,
            0xC0000096 => ReportCode.NativePrivilegedInstructionObserved,
            0xC0000409 => ReportCode.NativeFailFastObserved,
            _ => null
        };
        if (code is null) return null;
        ReportModule module = m.Groups["module"].Value.Equals("GTAIV.exe", StringComparison.OrdinalIgnoreCase)
            ? ReportModule.GtaIv : ReportModule.LibertyLinkNative;
        // The known logger emits static VA only for the main module; verify consistency and discard it.
        if (module == ReportModule.GtaIv &&
            (!uint.TryParse(m.Groups["static"].Value, hex, CultureInfo.InvariantCulture, out uint va) || (ulong)va != 0x400000UL + offset)) return null;
        if (module == ReportModule.LibertyLinkNative && m.Groups["static"].Success) return null;
        var report = new ReportEvent(ReportBuild.Development1, ReportPlatform.Windows, ReportPhase.NativeRuntime, code.Value, module, offset);
        return report.IsValid ? report : null;
    }
}

internal enum SinkResult { Delivered, Retry, Blocked }
internal interface IReportSink { Task<SinkResult> SendAsync(ReportEvent report, CancellationToken cancellation); }

internal sealed record PendingReport(ReportEvent Event, int Attempts, long DueUtcTicks);
internal sealed record ReportQueueState(PendingReport[] Pending, ReportEvent[] Delivered);

internal sealed class StructuredReportQueue : IDisposable
{
    internal const int MaximumPending = 24, MaximumDelivered = 64;
    private const int MaximumBytes = 32768;
    private readonly string directory, queuePath, enabledPath;
    private readonly IReportSink sink;
    private readonly Func<DateTimeOffset> clock;
    private readonly object gate = new();
    private readonly List<PendingReport> pending = new();
    private readonly List<ReportEvent> delivered = new();
    private static readonly JsonSerializerOptions Strict = new() {
        MaxDepth = 8, UnmappedMemberHandling = JsonUnmappedMemberHandling.Disallow,
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase
    };
    private CancellationTokenSource generation = new();
    private bool enabled, flushing, disposed;

    internal StructuredReportQueue(string directory, IReportSink sink, Func<DateTimeOffset>? clock = null)
    {
        this.directory = directory; this.sink = sink; this.clock = clock ?? (() => DateTimeOffset.UtcNow);
        queuePath = Path.Combine(directory, "structured-diagnostic-queue.json");
        enabledPath = Path.Combine(directory, "structured-diagnostics.enabled");
        enabled = HasConsent();
        if (enabled) Load();
        else TryDelete(queuePath);
    }

    private static bool IsRegularFile(string path)
    {
        try { var a = File.GetAttributes(path); return (a & (FileAttributes.Directory | FileAttributes.ReparsePoint)) == 0; }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return false; }
    }

    private bool HasConsent()
    {
        try {
            if (!IsRegularFile(enabledPath) || (File.GetAttributes(directory) & FileAttributes.ReparsePoint) != 0) return false;
            using var f = new FileStream(enabledPath, FileMode.Open, FileAccess.Read, FileShare.Read);
            return f.Length == 1 && f.ReadByte() == 1;
        } catch { return false; }
    }

    private bool ClearConsent()
    {
        try {
            var a = File.GetAttributes(enabledPath);
            if ((a & (FileAttributes.Directory | FileAttributes.ReparsePoint)) != 0) return false;
            File.Delete(enabledPath);
            try { _ = File.GetAttributes(enabledPath); }
            catch (Exception e) when (e is FileNotFoundException or DirectoryNotFoundException) { return true; }
        } catch (Exception e) when (e is FileNotFoundException or DirectoryNotFoundException) { return true; }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        try {
            if (!IsRegularFile(enabledPath)) return false;
            using var f = new FileStream(enabledPath, FileMode.Truncate, FileAccess.Write, FileShare.None);
            f.WriteByte(0); f.Flush(true); return true;
        } catch { return false; }
    }

    internal bool Enabled { get { lock (gate) return enabled && !disposed; } }
    internal int Count { get { lock (gate) return pending.Count; } }

    private void Load()
    {
        try {
            if (!IsRegularFile(queuePath)) return;
            using var f = new FileStream(queuePath, FileMode.Open, FileAccess.Read, FileShare.Read);
            if (f.Length > MaximumBytes) return;
            var state = JsonSerializer.Deserialize<ReportQueueState>(f, Strict);
            if (state?.Pending is null || state.Delivered is null || state.Pending.Length > MaximumPending || state.Delivered.Length > MaximumDelivered)
                return;
            var now = clock();
            foreach (var e in state.Delivered)
                if (e is not null && e.IsValid && !delivered.Contains(e)) delivered.Add(e);
            foreach (var e in state.Pending)
                if (e?.Event is not null && e.Event.IsValid && e.Attempts >= 0 && e.Attempts <= 12 &&
                    e.DueUtcTicks >= 0 && e.DueUtcTicks <= DateTimeOffset.MaxValue.UtcTicks &&
                    !delivered.Contains(e.Event) && !pending.Any(p => p.Event == e.Event))
                    pending.Add(e with { DueUtcTicks = Math.Min(e.DueUtcTicks, now.AddMinutes(30).UtcTicks) });
        } catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException or NotSupportedException) {
            pending.Clear(); delivered.Clear();
        }
    }

    private bool Save()
    {
        string? temp = null;
        try {
            Directory.CreateDirectory(directory);
            if ((File.GetAttributes(directory) & FileAttributes.ReparsePoint) != 0) return false;
            byte[] data = JsonSerializer.SerializeToUtf8Bytes(new ReportQueueState(pending.ToArray(), delivered.ToArray()), Strict);
            if (data.Length > MaximumBytes) return false;
            temp = Path.Combine(directory, "structured-diagnostics-" + Guid.NewGuid().ToString("N") + ".tmp");
            using (var f = new FileStream(temp, FileMode.CreateNew, FileAccess.Write, FileShare.None)) {
                f.Write(data); f.Flush(true);
            }
            File.Move(temp, queuePath, true); temp = null;
            return true;
        } catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException) { return false; }
        finally { if (temp is not null) TryDelete(temp); }
    }

    private static void TryDelete(string path)
    {
        try { if (IsRegularFile(path)) File.Delete(path); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
    }

    // Opt-out cancels in-flight work, deletes the bounded queue and prevents future collection.
    // A request already delivered before cancellation cannot be recalled.
    internal bool SetEnabled(bool value)
    {
        lock (gate)
        {
            if (disposed) return false;
            if (value == enabled) return true;
            if (!value) {
                enabled = false; generation.Cancel(); generation.Dispose(); generation = new();
                pending.Clear(); delivered.Clear(); bool cleared = ClearConsent(); TryDelete(queuePath);
                return cleared;
            }
            try {
                Directory.CreateDirectory(directory);
                if ((File.GetAttributes(directory) & FileAttributes.ReparsePoint) != 0) return false;
                if (File.Exists(enabledPath) && !IsRegularFile(enabledPath)) return false;
                using (var f = new FileStream(enabledPath, FileMode.Create, FileAccess.Write, FileShare.None)) {
                    f.WriteByte(1); f.Flush(true);
                }
                enabled = true; return true;
            } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return false; }
        }
    }

    internal bool Enqueue(ReportEvent report)
    {
        lock (gate) {
            if (!enabled || disposed || !report.IsValid || pending.Count >= MaximumPending ||
                delivered.Contains(report) || pending.Any(p => p.Event == report)) return false;
            pending.Add(new(report, 0, clock().UtcTicks));
            if (Save()) return true;
            pending.RemoveAt(pending.Count - 1); return false; // no durable queue, no upload
        }
    }

    internal async Task FlushAsync()
    {
        CancellationToken token;
        lock (gate) {
            if (!enabled || disposed || flushing) return;
            flushing = true; token = generation.Token;
        }
        try {
            // At most one upload per tick, with bounded retry independent of launcher startup.
            PendingReport? next;
            lock (gate) next = pending.FirstOrDefault(x => x.DueUtcTicks <= clock().UtcTicks);
            if (next is null || token.IsCancellationRequested) return;
            SinkResult result;
            try { result = await sink.SendAsync(next.Event, token).ConfigureAwait(false); }
            catch (OperationCanceledException) when (token.IsCancellationRequested) { return; }
            catch { result = SinkResult.Retry; } // never persist exception message
            lock (gate) {
                if (!enabled || disposed || token.IsCancellationRequested) return;
                int index = pending.IndexOf(next);
                if (index < 0) return;
                if (result == SinkResult.Delivered) {
                    pending.RemoveAt(index); delivered.Add(next.Event);
                    if (delivered.Count > MaximumDelivered) delivered.RemoveAt(0);
                } else {
                    int attempts = Math.Min(12, next.Attempts + 1);
                    int minutes = result == SinkResult.Blocked ? 30 : Math.Min(30, 1 << (Math.Min(6, attempts) - 1));
                    pending[index] = next with { Attempts = attempts, DueUtcTicks = clock().AddMinutes(minutes).UtcTicks };
                }
                if (!Save()) { // refuse repeated transmissions without durable dedup state
                    enabled = false; generation.Cancel(); _ = ClearConsent(); TryDelete(queuePath);
                    pending.Clear(); delivered.Clear();
                }
            }
        } finally { lock (gate) flushing = false; }
    }

    public void Dispose()
    {
        lock (gate) {
            if (disposed) return;
            disposed = true; generation.Cancel(); generation.Dispose();
        }
    }
}

// Abstract transport permits exact destination checks and payload tests with zero live uploads.
internal interface IPrivateGitHubTransport
{
    Task<string?> GetRepositoryAsync(CancellationToken cancellation);
    Task<bool> PostIssueAsync(string requestJson, CancellationToken cancellation);
}

internal sealed class PrivateGitHubSink(IPrivateGitHubTransport transport) : IReportSink
{
    internal const string Repository = "thomasek983-maker/LibertyLink";
    internal const long RepositoryId = 1510728080;
    internal static bool IsAllowedDestination(string? json)
    {
        if (string.IsNullOrEmpty(json) || json.Length > 8192) return false;
        try {
            using var doc = JsonDocument.Parse(json, new JsonDocumentOptions { MaxDepth = 8 });
            var r = doc.RootElement;
            return r.ValueKind == JsonValueKind.Object &&
                r.TryGetProperty("id", out var id) && id.TryGetInt64(out long n) && n == RepositoryId &&
                r.TryGetProperty("full_name", out var name) && name.ValueKind == JsonValueKind.String &&
                string.Equals(name.GetString(), Repository, StringComparison.OrdinalIgnoreCase) &&
                r.TryGetProperty("private", out var p) && p.ValueKind == JsonValueKind.True &&
                r.TryGetProperty("visibility", out var v) && v.ValueKind == JsonValueKind.String && v.GetString() == "private";
        } catch (Exception e) when (e is JsonException or InvalidOperationException or FormatException) { return false; }
    }

    public async Task<SinkResult> SendAsync(ReportEvent report, CancellationToken cancellation)
    {
        if (!report.IsValid || cancellation.IsCancellationRequested) return SinkResult.Blocked;
        string? repo = await transport.GetRepositoryAsync(cancellation).ConfigureAwait(false);
        if (!IsAllowedDestination(repo) || cancellation.IsCancellationRequested) return SinkResult.Blocked;
        string request = JsonSerializer.Serialize(new { title = $"Automatic diagnostic: {report.Platform} {report.Phase} {report.Code} {report.Module}+{report.Offset:X}", body = report.IssueBody() });
        return await transport.PostIssueAsync(request, cancellation).ConfigureAwait(false) ? SinkResult.Delivered : SinkResult.Retry;
    }
}

// Windows only: use a preinstalled GitHub CLI in the OS Program Files directory and its existing
// interactive account configuration. Never read or copy credentials, accept a token, run a shell,
// prompt for authentication, inherit token overrides, or accept a runtime destination.
internal sealed class ProgramFilesGhTransport : IPrivateGitHubTransport
{
    private static string? LocateGh()
    {
        if (!OperatingSystem.IsWindows()) return null;
        foreach (var folder in new[] { Environment.SpecialFolder.ProgramFiles, Environment.SpecialFolder.ProgramFilesX86 }) {
            string root = Environment.GetFolderPath(folder); if (string.IsNullOrWhiteSpace(root)) continue;
            string directory = Path.Combine(root, "GitHub CLI"), path = Path.Combine(directory, "gh.exe");
            try {
                if ((File.GetAttributes(directory) & FileAttributes.ReparsePoint) == 0 &&
                    (File.GetAttributes(path) & (FileAttributes.Directory | FileAttributes.ReparsePoint)) == 0) return path;
            } catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        }
        return null;
    }

    private static async Task<string> ReadBoundedAsync(StreamReader reader, int cap, CancellationToken token)
    {
        var sb = new StringBuilder(); char[] buffer = new char[1024];
        int n;
        while ((n = await reader.ReadAsync(buffer.AsMemory(), token).ConfigureAwait(false)) > 0) {
            if (sb.Length + n > cap) throw new IOException("CLI result limit.");
            sb.Append(buffer, 0, n);
        }
        return sb.ToString();
    }

    private static async Task<string?> CallAsync(bool post, string? json, CancellationToken cancellation)
    {
        string? gh = LocateGh(); if (gh is null || cancellation.IsCancellationRequested) return null;
        var psi = new ProcessStartInfo(gh) { UseShellExecute = false, CreateNoWindow = true,
            RedirectStandardInput = true, RedirectStandardOutput = true, RedirectStandardError = true };
        foreach (string key in new[] { "GH_TOKEN", "GITHUB_TOKEN", "GH_ENTERPRISE_TOKEN", "GITHUB_ENTERPRISE_TOKEN", "GH_HOST",
            "GH_REPO", "GH_CONFIG_DIR", "GH_DEBUG", "GH_FORCE_TTY", "GH_BROWSER", "BROWSER", "PAGER", "GH_PAGER" })
            psi.Environment.Remove(key);
        psi.Environment["GH_PROMPT_DISABLED"] = "1"; psi.Environment["GH_NO_UPDATE_NOTIFIER"] = "1";
        psi.Environment["GH_NO_EXTENSION_UPDATE_NOTIFIER"] = "1";
        foreach (string arg in new[] { "api", "--hostname", "github.com", "--method", post ? "POST" : "GET",
            "repos/" + PrivateGitHubSink.Repository + (post ? "/issues" : ""), "--jq",
            post ? ".id" : "{id, full_name, private, visibility}" }) psi.ArgumentList.Add(arg);
        if (post) { psi.ArgumentList.Add("--input"); psi.ArgumentList.Add("-"); }
        using var timeout = CancellationTokenSource.CreateLinkedTokenSource(cancellation);
        timeout.CancelAfter(TimeSpan.FromSeconds(15));
        Process? p = null;
        try {
            p = Process.Start(psi); if (p is null) return null;
            Task<string> output = ReadBoundedAsync(p.StandardOutput, 8192, timeout.Token);
            Task<string> err = ReadBoundedAsync(p.StandardError, 4096, timeout.Token);
            if (post) await p.StandardInput.WriteAsync((json ?? "").AsMemory(), timeout.Token).ConfigureAwait(false);
            p.StandardInput.Close();
            await Task.WhenAll(output, err, p.WaitForExitAsync(timeout.Token)).ConfigureAwait(false);
            return p.ExitCode == 0 ? await output.ConfigureAwait(false) : null;
        } catch { return null; } // never expose subprocess output
        finally { if (p is not null) { try { if (!p.HasExited) p.Kill(true); } catch { } p.Dispose(); } }
    }

    public Task<string?> GetRepositoryAsync(CancellationToken cancellation) => CallAsync(false, null, cancellation);
    public async Task<bool> PostIssueAsync(string requestJson, CancellationToken cancellation)
    {
        string? result = await CallAsync(true, requestJson, cancellation).ConfigureAwait(false);
        return long.TryParse(result?.Trim(), NumberStyles.None, CultureInfo.InvariantCulture, out long id) && id > 0;
    }
}

// This is the actual launcher-facing reporter: explicit per-installation opt-in, periodic
// queue retry and bounded reads from the just-launched verified module's current native log.
internal sealed class LauncherDiagnostics : IDisposable
{
    private readonly StructuredReportQueue queue;
    private readonly object monitorGate = new();
    private string? nativeLog;
    private DateTime armed, observedWrite;
    private long observedLength;
    private bool polling;

    internal LauncherDiagnostics(StructuredReportQueue queue) => this.queue = queue;
    internal static LauncherDiagnostics? CreateForCurrentUser()
    {
        try {
            string root = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
            if (string.IsNullOrWhiteSpace(root)) return null;
            return new(new(Path.Combine(root, "LibertyLink"), new PrivateGitHubSink(new ProgramFilesGhTransport())));
        } catch { return null; }
    }

    internal bool Enabled => queue.Enabled;
    internal int Count => queue.Count;
    internal bool SetEnabled(bool value) {
        lock (monitorGate) if (!value) nativeLog = null;
        return queue.SetEnabled(value);
    }
    internal void ReportFailure(ReportPhase phase) { try { queue.Enqueue(ReportEvent.WindowsFailure(phase)); } catch { } }

    // Call only after verified payload/launch preparation; no log path is persisted or sent.
    internal void ArmNativeLog(string gameFolder)
    {
        lock (monitorGate) {
            nativeLog = null;
            if (!Enabled) return;
            try {
                string plugins = Path.Combine(gameFolder, "plugins");
                if ((File.GetAttributes(plugins) & FileAttributes.ReparsePoint) != 0) return;
                string path = Path.Combine(plugins, "iv-coop.log");
                armed = DateTime.UtcNow; observedLength = -1; observedWrite = DateTime.MinValue;
                if (File.Exists(path)) {
                    var existing = new FileInfo(path);
                    observedLength = existing.Length; observedWrite = existing.LastWriteTimeUtc;
                }
                nativeLog = path;
            } catch { /* fail closed; never alter launch behavior */ }
        }
    }

    private void ScanNativeLog()
    {
        lock (monitorGate) {
            if (!Enabled || nativeLog is null) return;
            try {
                var info = new FileInfo(nativeLog);
                if (!info.Exists || (info.Attributes & FileAttributes.ReparsePoint) != 0 || info.LastWriteTimeUtc < armed ||
                    (info.LastWriteTimeUtc == observedWrite && info.Length == observedLength)) return;
                using var f = new FileStream(nativeLog, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
                long size = f.Length, start = Math.Max(0, size - 65536);
                f.Position = start;
                byte[] bytes = new byte[(int)(size - start)];
                int read = 0, n; while (read < bytes.Length && (n = f.Read(bytes, read, bytes.Length - read)) > 0) read += n;
                string text = Encoding.UTF8.GetString(bytes, 0, read);
                string[] lines = text.Split('\n');
                // A first/last fragment is not a trusted complete logger record.
                for (int i = start == 0 ? 0 : 1; i < lines.Length - 1; ++i) {
                    var value = NativeReportParser.Parse(lines[i].TrimEnd('\r'));
                    if (value is not null) queue.Enqueue(value);
                }
                observedWrite = info.LastWriteTimeUtc; observedLength = size;
            } catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException) { }
        }
    }

    internal async Task TickAsync()
    {
        lock (monitorGate) { if (polling || !Enabled) return; polling = true; }
        try {
            await Task.Run(ScanNativeLog).ConfigureAwait(false);
            await queue.FlushAsync().ConfigureAwait(false);
        } catch { /* diagnostic failure cannot interfere with game launch */ }
        finally { lock (monitorGate) polling = false; }
    }

    public void Dispose() => queue.Dispose();
}

