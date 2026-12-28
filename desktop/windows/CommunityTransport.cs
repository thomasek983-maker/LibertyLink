// SPDX-License-Identifier: GPL-3.0-only
using System.Buffers.Binary;
using System.Diagnostics;
using System.Net;
using System.Net.Security;
using System.Net.Sockets;
using System.Security.Authentication;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;
using System.Text;

namespace LibertyLink;

// The LCT1 server is a disposable, loopback-only transport. This is deliberately
// separate from the LAN client and all game/save operations. No bearer crosses it.
internal sealed partial class CommunityTransport : IAsyncDisposable
{
    internal readonly record struct Pose(float X, float Y, float Z)
    {
        internal bool Valid => float.IsFinite(X) && float.IsFinite(Y) && float.IsFinite(Z)
            && Math.Abs(X) <= 100000 && Math.Abs(Y) <= 100000 && Math.Abs(Z) <= 100000;
    }
    internal readonly record struct PeerKey(Guid Epoch, ulong Generation)
    {
        internal bool Valid => Epoch != Guid.Empty && Generation != 0;
    }
    internal readonly record struct PeerSample(byte Slot, uint Sequence, Pose Position, PeerKey Key = default);
    internal enum SceneWeather : byte { Clear = 0, Overcast = 1, Rain = 2 }
    internal readonly record struct SceneState(ulong Tick, ushort MinuteOfDay, SceneWeather Weather);
    internal enum ConnectionState { New, Connected, Interrupted, Closed }

    private readonly Func<string, string?, CancellationToken, Task<string>> issueTicket;
    private readonly Func<bool> identityCurrent;
    // One sign-in generation, never a new account during automatic reconnect.
    internal CancellationToken IdentityChanged { get; }
    private readonly bool generationWire;
    private PeerKey selfKey;
    private bool pipeClaimed;
    private readonly bool sharedGeneration;
    private readonly byte[]? stageLeafDer;
    private readonly bool stageSceneClock;
    // Official public beta uses only the operator-owned HTTPS IP and fixed
    // transport port. It never uses the fixture trust override or an arbitrary
    // address from a directory response.
    private readonly bool officialBeta;
    internal const string OfficialBetaHost = "144.24.204.196";
    internal const int OfficialBetaPort = 9443;
    private SceneState? lastScene;
    private long sceneResponse;
    private int scenePending;
    private readonly SemaphoreSlim gate = new(1, 1);

    // Preview sessions (official beta and its private stage) must be able to
    // say Q while a P or W is still unanswered. One TLS read and one TLS write
    // may overlap, so writes have their own gate and a reply wait can be given
    // up without cancelling the underlying read.
    private bool PreviewWire => stageSceneClock;
    private readonly SemaphoreSlim writeGate = new(1, 1);
    private CancellationTokenSource leaving = new();
    private Task inbound = Task.CompletedTask;
    private long lastPoseSent;
    private bool disposed;
    // The server retires a player on two receipts more than 2 s apart. Its
    // receipt is never before our send; a late reply does not extend this.
    internal static readonly TimeSpan PoseHold = TimeSpan.FromMilliseconds(1700);
    // There is no close acknowledgement on the wire. ServerEnded means Q was
    // written and the server then ended the stream, never "binding closed".
    internal enum LeaveOutcome { NotConnected, ServerEnded, Uncertain }
    internal LeaveOutcome LastLeave { get; private set; }
    private sealed class PoseExpiredException : IOException
    {
        internal PoseExpiredException() : base("Pose is too late for this Community session") { }
    }
    private TcpClient? tcp;
    private SslStream? tls;
    private string? binding; // Memory only. Never return it to game IPC, logs, or callers.
    private byte slot;
    private uint sequence;
    // The full T frame is authoritative for visibility, but a peer may not
    // have submitted a new position since the previous frame. Keep history
    // for this admission only; never republish an omitted old sample.
    private readonly Dictionary<PeerKey,PeerSample> peerHistory = new();
    private readonly HashSet<PeerKey> lastVisible = new();
    private const int MaxRememberedPeers = 4096;
    private long lastResponse;
    private int? port;
    private volatile ConnectionState state;
    internal ConnectionState State => state;
    internal bool IsOfficialBeta => officialBeta;
    internal bool SupportsSharedDomainFixture => sharedGeneration && generationWire && !domainOnly && !stageSceneClock;
    internal bool SupportsScenePipeFixture => stageSceneClock && sharedGeneration && generationWire && !domainOnly;

    internal CommunityTransport(Func<string, string?, CancellationToken, Task<string>> issueTicket,
        Func<bool>? identityCurrent = null, bool generationWire = false, bool domainOnly = false, bool sharedGeneration = false, byte[]? stageLeafDer = null, bool stageSceneClock = false, bool officialBeta = false, CancellationToken identityChanged = default)
    {
        this.issueTicket = issueTicket ?? throw new ArgumentNullException(nameof(issueTicket));
        this.identityCurrent = identityCurrent ?? (() => true); // synthetic fixtures only
        IdentityChanged = identityChanged;
        if (domainOnly && !generationWire) throw new ArgumentException("Domain requires explicit generation admission", nameof(domainOnly));
        if (sharedGeneration && (!generationWire || domainOnly || identityCurrent == null))
            throw new ArgumentException("A dedicated, identity-bound generation is required", nameof(sharedGeneration));
        if (stageLeafDer != null && (!generationWire || !sharedGeneration || identityCurrent == null || stageLeafDer.Length is < 128 or > 16384))
            throw new ArgumentException("Pinned certificate is restricted to explicit identity-bound staging", nameof(stageLeafDer));
        if (officialBeta && (stageLeafDer != null || !sharedGeneration || !generationWire || domainOnly || identityCurrent == null || !stageSceneClock || !identityChanged.CanBeCanceled))
            throw new ArgumentException("Official beta requires system-trusted, generation-notified admission", nameof(officialBeta));
        if (stageSceneClock && ((!officialBeta && stageLeafDer == null) || !sharedGeneration || !generationWire || domainOnly))
            throw new ArgumentException("Scene clock requires an explicit generation-only endpoint", nameof(stageSceneClock));
        this.officialBeta = officialBeta;
        this.stageSceneClock = stageSceneClock;
        this.stageLeafDer = stageLeafDer?.ToArray();
        this.sharedGeneration = sharedGeneration;
        this.generationWire = generationWire;
        this.domainOnly = domainOnly;
    }

    // Called with gate ownership. Identity changes are terminal, not reconnectable.
    private void RequireIdentity()
    {
        if (!IdentityChanged.IsCancellationRequested && identityCurrent()) return;
        binding = null;
        // The original admission may still say Q; it can never be resumed.
        if (PreviewWire) throw new InvalidOperationException("Community account or origin changed; fresh session required");
        DropSocket();
        state = ConnectionState.Closed;
        throw new InvalidOperationException("Community account or origin changed; fresh session required");
    }

    internal async Task EnsureActiveFixtureAsync(CancellationToken cancellationToken = default, PeerKey? expected = null)
    {
        await gate.WaitAsync(cancellationToken).ConfigureAwait(false);
        try
        {
            RequireIdentity();
            if (state != ConnectionState.Connected || tls == null)
                throw new InvalidOperationException("Community connection unavailable");
            if (expected is { } key && selfKey != key) throw new InvalidOperationException("Community admission changed");
        }
        finally { gate.Release(); }
    }

    // A native child owns this exact admission until it leaves. Reconnect is
    // forbidden while that pipe exists, preventing a generation handoff in place.
    internal async Task<PeerKey> ClaimPipeFixtureAsync(CancellationToken ct)
    {
        await gate.WaitAsync(ct).ConfigureAwait(false);
        try
        {
            RequireIdentity();
            if (domainOnly || pipeClaimed || state != ConnectionState.Connected || tls == null ||
                (generationWire && !selfKey.Valid))
                throw new InvalidOperationException("Community native pipe admission unavailable");
            pipeClaimed = true;
            return selfKey;
        }
        finally { gate.Release(); }
    }

    private static bool ValidOpaque(string? value)
    {
        if (value is not { Length: 43 } ||
            value.Any(c => !char.IsAsciiLetterOrDigit(c) && c is not '-' and not '_')) return false;
        try
        {
            var bytes = Convert.FromBase64String(value.Replace('-', '+').Replace('_', '/') + "=");
            try
            {
                return bytes.Length == 32 && Convert.ToBase64String(bytes).TrimEnd('=')
                    .Replace('+', '-').Replace('/', '_') == value;
            }
            finally { CryptographicOperations.ZeroMemory(bytes); }
        }
        catch (FormatException) { return false; }
    }

    private static async Task ReadFull(Stream stream, Memory<byte> data, CancellationToken ct)
        => await stream.ReadExactlyAsync(data, ct).ConfigureAwait(false);

    private async Task WriteWire(byte[] frame, CancellationToken ct)
    {
        await writeGate.WaitAsync(ct).ConfigureAwait(false);
        try
        {
            ct.ThrowIfCancellationRequested();
            // Never cancel a partial TLS record: Q may have to follow it.
            using var limit = new CancellationTokenSource(TimeSpan.FromSeconds(2));
            await tls!.WriteAsync(frame.AsMemory(), limit.Token).ConfigureAwait(false);
        }
        finally { writeGate.Release(); }
    }
    private async Task ReadReply(byte[] data, CancellationToken ct)
    {
        ct.ThrowIfCancellationRequested();
        if (!PreviewWire) { await ReadFull(tls!, data, ct).ConfigureAwait(false); return; }
        var read = tls!.ReadExactlyAsync(data.AsMemory(), CancellationToken.None).AsTask();
        inbound = read;
        _ = read.ContinueWith(t => _ = t.Exception, CancellationToken.None, TaskContinuationOptions.OnlyOnFaulted, TaskScheduler.Default);
        await read.WaitAsync(ct).ConfigureAwait(false);
    }
    // After a timeout or cancel the stream still carries an unread reply, so
    // no further request is possible, but the socket stays open for Q.
    private void RequestFailed(Exception e)
    {
        if (PreviewWire && tls != null && (e is OperationCanceledException || !identityCurrent())) leaving.Cancel();
        else Interrupted();
    }

    private void DropSocket()
    {
        // Close the underlying socket immediately rather than await TLS close on hostile peers.
        tcp?.Dispose();
        tls?.Dispose();
        tls = null;
        tcp = null;
    }

    private void Interrupted()
    {
        DropSocket();
        state = binding is null ? ConnectionState.Closed : ConnectionState.Interrupted;
    }

    // Only the fixed, local fixture endpoint is accepted. A future remote Community endpoint
    // needs a separate reviewed configuration and dedicated native save isolation gate.
    internal Task JoinFixtureAsync(int tlsPort, CancellationToken cancellationToken = default)
    {
        if (officialBeta) throw new InvalidOperationException("Official beta requires its fixed endpoint");
        return JoinEndpointAsync(tlsPort, cancellationToken);
    }

    internal Task JoinOfficialBetaAsync(CancellationToken cancellationToken = default)
    {
        if (!officialBeta) throw new InvalidOperationException("Official beta account required");
        return JoinEndpointAsync(OfficialBetaPort, cancellationToken);
    }

    // Preview entry and re-entry on the SAME instance, which pins the original
    // account, endpoint and auth generation for its whole life. The issuer
    // remains the only judge of an old binding: a fresh ticket is refused with
    // 409 while it lives, a reconnect ticket with 403 once it is gone.
    internal async Task EnterPreviewAsync(int? stagePort = null, CancellationToken cancellationToken = default)
    {
        if (!PreviewWire || officialBeta == stagePort.HasValue) throw new InvalidOperationException("Preview endpoint required");
        await gate.WaitAsync(cancellationToken).ConfigureAwait(false);
        try
        {
            RequireIdentity();
            if (disposed || state == ConnectionState.Connected) throw new InvalidOperationException("Preview session is not available");
            var target = stagePort ?? OfficialBetaPort;
            if (target is < 1024 or > 65535 || port is { } pinned && pinned != target) throw new ArgumentOutOfRangeException(nameof(stagePort));
            port = target;
            DropSocket();
            pipeClaimed = false;
            await OpenAsync(null, cancellationToken, binding, LastLeave == LeaveOutcome.ServerEnded).ConfigureAwait(false);
        }
        finally { gate.Release(); }
    }
    internal bool CanEnterPreview => PreviewWire && !disposed && state != ConnectionState.Connected;

    private async Task JoinEndpointAsync(int tlsPort, CancellationToken cancellationToken)
    {
        await gate.WaitAsync(cancellationToken).ConfigureAwait(false);
        try
        {
            RequireIdentity();
            if (state != ConnectionState.New) throw new InvalidOperationException("Explicit new Community session required");
            if (tlsPort is < 1024 or > 65535) throw new ArgumentOutOfRangeException(nameof(tlsPort));
            port = tlsPort;
            await OpenAsync(null, cancellationToken).ConfigureAwait(false);
        }
        finally { gate.Release(); }
    }

    // Explicit recovery only; never retry as a new join after a failed reconnect.
    internal async Task ReconnectFixtureAsync(CancellationToken cancellationToken = default)
    {
        await gate.WaitAsync(cancellationToken).ConfigureAwait(false);
        try
        {
            RequireIdentity();
            if (pipeClaimed || state is not (ConnectionState.Connected or ConnectionState.Interrupted) || binding is null)
                throw new InvalidOperationException("No prior Community binding");
            var previous = binding;
            DropSocket();
            await OpenAsync(previous, cancellationToken).ConfigureAwait(false);
        }
        finally { gate.Release(); }
    }

    private async Task OpenAsync(string? previous, CancellationToken cancellationToken, string? prior = null, bool preferFresh = false)
    {
        byte[] response = new byte[generationWire ? 68 : 45];
        byte[] greeting = new byte[47];
        byte[]? frame = null;
        bool admissionAttempted = false;
        leaving = new();
        inbound = Task.CompletedTask;
        lastPoseSent = 0;
        lastScene = null;
        sceneResponse = 0;
        using var admission = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken);
        admission.CancelAfter(TimeSpan.FromSeconds(25));
        try
        {
            RequireIdentity();
            tcp = new TcpClient(AddressFamily.InterNetwork) { NoDelay = true };
            using (var handshake = CancellationTokenSource.CreateLinkedTokenSource(admission.Token))
            {
                handshake.CancelAfter(TimeSpan.FromSeconds(5));
                await tcp.ConnectAsync(officialBeta ? IPAddress.Parse(OfficialBetaHost) : IPAddress.Loopback, port!.Value, handshake.Token).ConfigureAwait(false);
                // Normal fixtures use system trust; the explicit private-stage variant
                // uses only its supplied leaf as the trust anchor. Exact IP SAN remains mandatory.
                tls = new SslStream(tcp.GetStream(), leaveInnerStreamOpen: false);
                using var stagingCertificate = stageLeafDer == null ? null : new X509Certificate2(stageLeafDer);
                var options = new SslClientAuthenticationOptions
                {
                    TargetHost = officialBeta ? OfficialBetaHost : IPAddress.Loopback.ToString(),
                    EnabledSslProtocols = SslProtocols.Tls13,
                    CertificateRevocationCheckMode = X509RevocationMode.NoCheck
                };
                if (stagingCertificate != null)
                {
                    // A single, explicitly supplied disposable stage certificate
                    // is a connection-local trust anchor, never installed on the OS.
                    // Standard hostname/validity/EKU checks still apply.
                    options.CertificateChainPolicy = new X509ChainPolicy { TrustMode = X509ChainTrustMode.CustomRootTrust, RevocationMode = X509RevocationMode.NoCheck, DisableCertificateDownloads = true };
                    options.CertificateChainPolicy.CustomTrustStore.Add(stagingCertificate);
                    options.CertificateChainPolicy.ApplicationPolicy.Add(new Oid("1.3.6.1.5.5.7.3.1"));
                }
                await tls.AuthenticateAsClientAsync(options, handshake.Token).ConfigureAwait(false);
                if (stageLeafDer != null && (tls.RemoteCertificate == null || !CryptographicOperations.FixedTimeEquals(tls.RemoteCertificate.GetRawCertData(), stageLeafDer)))
                    throw new AuthenticationException("Exact private-stage TLS certificate required");
                if (tls.SslProtocol != SslProtocols.Tls13) throw new AuthenticationException("TLS 1.3 required");
            }
            await ReadFull(tls, greeting, admission.Token).ConfigureAwait(false);
            if (!greeting.AsSpan(0, 4).SequenceEqual("LCT1"u8)) throw new InvalidDataException("Unsupported Community transport");
            var challenge = Encoding.ASCII.GetString(greeting, 4, 43);
            if (!ValidOpaque(challenge)) throw new InvalidDataException("Invalid Community challenge");
            RequireIdentity();
            string ticket;
            if (prior != null)
            {
                previous = preferFresh ? null : prior;
                // Only ticket issuance is tried both ways. It admits nobody;
                // exactly one J or R frame is ever sent on this connection.
                try { ticket = await issueTicket(challenge, previous, admission.Token).WaitAsync(admission.Token).ConfigureAwait(false); }
                catch (HttpRequestException e) when (e.StatusCode == (previous is null ? HttpStatusCode.Conflict : HttpStatusCode.Forbidden))
                {
                    RequireIdentity();
                    previous = previous is null ? prior : null;
                    ticket = await issueTicket(challenge, previous, admission.Token).WaitAsync(admission.Token).ConfigureAwait(false);
                }
            }
            else ticket = await issueTicket(challenge, previous, admission.Token).WaitAsync(admission.Token).ConfigureAwait(false);
            RequireIdentity();
            if (!ValidOpaque(ticket)) throw new InvalidDataException("Invalid Community entry");
            frame = Encoding.ASCII.GetBytes(previous is null ? (generationWire ? "j" : "J") + ticket : (generationWire ? "r" : "R") + previous + ticket);
            admissionAttempted = true; // even a partial write might have been consumed
            await tls.WriteAsync(frame.AsMemory(), admission.Token).ConfigureAwait(false);
            await ReadFull(tls, response, admission.Token).ConfigureAwait(false);
            RequireIdentity();
            var next = Encoding.ASCII.GetString(response, generationWire ? 25 : 2, 43);
            if (generationWire)
            {
                var key = new PeerKey(new Guid(response.AsSpan(1,16)), BinaryPrimitives.ReadUInt64BigEndian(response.AsSpan(17,8)));
                if (response[0] != (byte)'B' || !key.Valid || !ValidOpaque(next) ||
                    key == selfKey || next == prior ||
                    (previous != null && (key.Epoch != selfKey.Epoch || key.Generation <= selfKey.Generation || next == previous)))
                    throw new InvalidDataException("Invalid generation admission");
                selfKey = key;
            }
            else
            {
                if (response[0] != (byte)'A' || response[1] > 3 || !ValidOpaque(next) ||
                    (previous != null && (response[1] != slot || next == previous)))
                    throw new InvalidDataException("Invalid Community admission");
                slot = response[1];
            }
            binding = next;
            ResetDomainViews(); // a new admission must read durable state before mutation
            peerHistory.Clear();
            lastVisible.Clear();
            sequence = 0;
            lastResponse = 0;
            LastLeave = LeaveOutcome.Uncertain; // until Q and the stream end
            state = ConnectionState.Connected;
        }
        catch
        {
            // Once J/R could have reached the server, a missing or invalid A
            // means the previous binding may be consumed. Never retry a stale R
            // or fall back to J; wait for revocation/expiry and require a new
            // user-confirmed session outside this transport instance.
            if (admissionAttempted) { binding = null; LastLeave = LeaveOutcome.Uncertain; }
            Interrupted();
            throw;
        }
        finally
        {
            if (frame != null) CryptographicOperations.ZeroMemory(frame);
            CryptographicOperations.ZeroMemory(greeting);
            CryptographicOperations.ZeroMemory(response);
        }
    }

    internal async Task<IReadOnlyList<PeerSample>> ExchangeFixturePoseAsync(Pose pose,
        CancellationToken cancellationToken = default, PeerKey? expected = null)
    {
        if (domainOnly) throw new InvalidOperationException("Domain-only fixture cannot exchange player poses");
        if (!pose.Valid) throw new ArgumentException("Invalid synthetic position", nameof(pose));
        await gate.WaitAsync(cancellationToken).ConfigureAwait(false);
        try
        {
            RequireIdentity();
            if (state != ConnectionState.Connected || tls == null) throw new InvalidOperationException("Community connection unavailable");
            if (sharedGeneration && (!pipeClaimed || expected == null))
                throw new InvalidOperationException("Shared session requires a claimed generation");
            if (expected is { } key && selfKey != key) throw new InvalidOperationException("Community admission changed");
            if (sequence == uint.MaxValue) throw new InvalidOperationException("Community sequence exhausted");
            using var timeout = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken, leaving.Token);
            timeout.CancelAfter(TimeSpan.FromSeconds(8));
            try
            {
                if (lastResponse != 0)
                {
                    var wait = TimeSpan.FromMilliseconds(110) - Stopwatch.GetElapsedTime(lastResponse);
                    if (wait > TimeSpan.Zero) await Task.Delay(wait, timeout.Token).ConfigureAwait(false);
                }
                RequireIdentity();
                var frame = new byte[17];
                // Leave with Q instead of sending a pose the server must refuse.
                if (PreviewWire && lastPoseSent != 0 && Stopwatch.GetElapsedTime(lastPoseSent) > PoseHold) throw new PoseExpiredException();
                frame[0] = (byte)'P';
                BinaryPrimitives.WriteUInt32BigEndian(frame.AsSpan(1), ++sequence);
                BinaryPrimitives.WriteSingleBigEndian(frame.AsSpan(5), pose.X);
                BinaryPrimitives.WriteSingleBigEndian(frame.AsSpan(9), pose.Y);
                BinaryPrimitives.WriteSingleBigEndian(frame.AsSpan(13), pose.Z);
                lastPoseSent = Stopwatch.GetTimestamp();
                await WriteWire(frame, timeout.Token).ConfigureAwait(false);

                var hdr = new byte[2];
                await ReadReply(hdr, timeout.Token).ConfigureAwait(false);
                if (hdr[0] != (byte)(generationWire ? 'T' : 'S') || hdr[1] > 3)
                    throw new InvalidDataException("Invalid Community snapshot");
                var samples = new PeerSample[hdr[1]];
                var row = new byte[generationWire ? 40 : 17];
                var seen = 1 << slot;
                var generations = new HashSet<ulong>();
                for (int i = 0; i < samples.Length; i++)
                {
                    await ReadReply(row, timeout.Token).ConfigureAwait(false);
                    var peer = generationWire ? (byte)0 : row[0];
                    var peerKey = generationWire
                        ? new PeerKey(new Guid(row.AsSpan(0,16)), BinaryPrimitives.ReadUInt64BigEndian(row.AsSpan(16,8)))
                        : default;
                    int offset = generationWire ? 24 : 1;
                    uint n = BinaryPrimitives.ReadUInt32BigEndian(row.AsSpan(offset));
                    var p = new Pose(BinaryPrimitives.ReadSingleBigEndian(row.AsSpan(offset+4)),
                        BinaryPrimitives.ReadSingleBigEndian(row.AsSpan(offset+8)), BinaryPrimitives.ReadSingleBigEndian(row.AsSpan(offset+12)));
                    if (n == 0 || !p.Valid ||
                        (generationWire ? (!peerKey.Valid || peerKey.Epoch != selfKey.Epoch || peerKey == selfKey ||
                            !generations.Add(peerKey.Generation)) : (peer > 3 || (seen & (1 << peer)) != 0)))
                        throw new InvalidDataException("Invalid Community peer");
                    if (!generationWire) seen |= 1 << peer;
                    samples[i] = new PeerSample(peer, n, p, peerKey);
                }
                RequireIdentity();
                if (generationWire)
                {
                    int newPeers = 0;
                    foreach (var sample in samples)
                    {
                        if (peerHistory.TryGetValue(sample.Key, out var preceding))
                        {
                            if (sample.Sequence < preceding.Sequence ||
                                (sample.Sequence == preceding.Sequence &&
                                (sample != preceding || !lastVisible.Contains(sample.Key))))
                                throw new InvalidDataException("Stale Community peer sample");
                        }
                        else if (++newPeers > MaxRememberedPeers - peerHistory.Count)
                            throw new InvalidDataException("Community peer history exhausted");
                    }
                    // Commit history only after the entire frame was validated.
                    lastVisible.Clear();
                    foreach (var sample in samples)
                    {
                        peerHistory[sample.Key] = sample;
                        lastVisible.Add(sample.Key);
                    }
                }
                lastResponse = Stopwatch.GetTimestamp();
                return samples;
            }
            catch (PoseExpiredException) { throw; } // nothing was written, Q still works
            catch (Exception e)
            {
                RequestFailed(e);
                throw;
            }
        }
        finally { gate.Release(); }
    }

    // Scene clock is issued by the dedicated server; never infer or send a
    // player's local game clock. This receiver is private QA only.
    internal static SceneState DecodeSceneFrame(ReadOnlySpan<byte> response, PeerKey expected, SceneState? previous)
    {
        if (response.Length != 36 || response[0] != (byte)'w' || !expected.Valid)
            throw new InvalidDataException("Invalid Community scene frame");
        var key = new PeerKey(new Guid(response.Slice(1,16)), BinaryPrimitives.ReadUInt64BigEndian(response.Slice(17,8)));
        ulong tick = BinaryPrimitives.ReadUInt64BigEndian(response.Slice(25,8));
        ushort minute = BinaryPrimitives.ReadUInt16BigEndian(response.Slice(33,2));
        byte weather = response[35];
        // Reduce before adding to avoid overflow on malformed extreme ticks.
        if (key != expected || tick > 9_223_372_036UL || minute != (480 + (tick / 2) % 1440) % 1440 ||
            weather != (tick / 360) % 3 || minute >= 1440 || weather > 2)
            throw new InvalidDataException("Invalid Community scene identity or values");
        var next = new SceneState(tick,minute,(SceneWeather)weather);
        if (previous is { } old && (next.Tick < old.Tick || (next.Tick == old.Tick && next != old)))
            throw new InvalidDataException("Stale Community scene frame");
        return next;
    }

    internal async Task<SceneState> ReadSceneFixtureAsync(PeerKey expected, CancellationToken cancellationToken = default)
    {
        if (!stageSceneClock) throw new InvalidOperationException("Scene QA not enabled");
        if (Interlocked.CompareExchange(ref scenePending, 1, 0) != 0)
            throw new InvalidOperationException("A Community scene query is already pending");
        try
        {
            // Rate pacing outside the shared gate: native P/T must not sit
            // blocked for a full second behind an idle scene request.
            if (sceneResponse != 0)
            {
                var wait = TimeSpan.FromSeconds(1) - Stopwatch.GetElapsedTime(sceneResponse);
                if (wait > TimeSpan.Zero) await Task.Delay(wait,cancellationToken).ConfigureAwait(false);
            }
            await gate.WaitAsync(cancellationToken).ConfigureAwait(false);
            try
            {
                RequireIdentity();
                if (state != ConnectionState.Connected || tls == null || !pipeClaimed || expected != selfKey || !expected.Valid)
                    throw new InvalidOperationException("Community scene requires the exact claimed admission");
                using var timeout = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken, leaving.Token);
                timeout.CancelAfter(TimeSpan.FromMilliseconds(500));
                try
                {
                    RequireIdentity();
                    await WriteWire(new byte[]{(byte)'W'},timeout.Token).ConfigureAwait(false);
                    var frame = new byte[36];
                    await ReadReply(frame,timeout.Token).ConfigureAwait(false);
                    RequireIdentity();
                    var scene = DecodeSceneFrame(frame,expected,lastScene);
                    lastScene = scene;
                    sceneResponse = Stopwatch.GetTimestamp();
                    return scene;
                }
                catch (Exception e) { RequestFailed(e); throw; }
            }
            finally { gate.Release(); }
        }
        finally { Interlocked.Exchange(ref scenePending,0); }
    }

    private readonly SemaphoreSlim leaveGate = new(1, 1);
    // Q goes out first, without waiting for a P or W in progress: the server
    // reads it right after that request. Only then is the wait for the reply
    // given up. The socket is not closed with unread data before the server
    // ends the stream, because a TCP reset could discard Q in transit.
    private async Task<LeaveOutcome> LeavePreviewAsync()
    {
        await leaveGate.WaitAsync().ConfigureAwait(false);
        try
        {
            var stream = tls;
            if (state != ConnectionState.Connected || stream == null) return LastLeave;
            using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(3));
            bool written = false, ended = false, owned = false;
            try
            {
                await WriteWire(new byte[] { (byte)'Q' }, timeout.Token).ConfigureAwait(false);
                written = true;
                leaving.Cancel(); // no P or W may start or keep waiting now
                await gate.WaitAsync(timeout.Token).ConfigureAwait(false);
                owned = true;
                await inbound.WaitAsync(timeout.Token).ConfigureAwait(false);
                var rest = new byte[256];
                while (await stream.ReadAsync(rest.AsMemory(), timeout.Token).ConfigureAwait(false) != 0) { }
                ended = true;
            }
            // The relay closes TCP without a TLS close_notify.
            catch (IOException) { ended = written; }
            catch (Exception e) when (e is SocketException or OperationCanceledException or ObjectDisposedException or InvalidOperationException) { }
            finally
            {
                leaving.Cancel();
                DropSocket(); // releases a P or W that still holds the gate
                if (!owned) await gate.WaitAsync().ConfigureAwait(false);
                LastLeave = written && ended ? LeaveOutcome.ServerEnded : LeaveOutcome.Uncertain;
                state = binding is null ? ConnectionState.Closed : ConnectionState.Interrupted;
                gate.Release();
            }
            return LastLeave;
        }
        finally { leaveGate.Release(); }
    }

    internal async Task<LeaveOutcome> LeaveAsync()
    {
        if (PreviewWire) return await LeavePreviewAsync().ConfigureAwait(false);
        await gate.WaitAsync().ConfigureAwait(false);
        try
        {
            if (state == ConnectionState.Connected && tls != null)
            {
                using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(2));
                try { await tls.WriteAsync(new byte[] { (byte)'Q' }.AsMemory(), timeout.Token).ConfigureAwait(false); }
                catch (Exception ex) when (ex is IOException or SocketException or OperationCanceledException or ObjectDisposedException) { }
            }
        }
        finally
        {
            DropSocket();
            binding = null;
            state = ConnectionState.Closed;
            gate.Release();
        }
        return LeaveOutcome.NotConnected;
    }

    public async ValueTask DisposeAsync()
    {
        await LeaveAsync().ConfigureAwait(false);
        disposed = true;
        if (PreviewWire) { binding = null; state = ConnectionState.Closed; }
    }
}

internal sealed partial class Launcher
{
    // This factory captures the current signed-in identity. Changing user or origin
    // invalidates all later admissions, including reconnect. No UI/Play() fallback.
    internal CommunityTransport CreateCommunityTransportFixture(bool generationWire = false) =>
        CaptureCommunityTransportFixture(generationWire, false);

    // Explicit, loopback-only domain reader/writer; never a game or pipe session.
    internal CommunityTransport CreateCommunityDomainFixture() => CaptureCommunityTransportFixture(true, true);

    // Explicit opt-in for the local CIP2 + domain integration harness only.
    internal CommunityTransport CreateCommunitySharedFixture() =>
        CaptureCommunityTransportFixture(true, false, sharedGeneration: true);

    // Account-backed production transport factory. The caller must retain it
    // for the exact isolated native game lifetime; no ordinary LAN fallback.
    internal CommunityTransport CreateOfficialCommunityBeta()
    {
        var captured = CaptureCommunityIdentity();
        if (captured.Session == null || captured.Endpoint == null ||
            captured.Endpoint.AbsoluteUri != "https://" + CommunityTransport.OfficialBetaHost + "/" ||
            !IsCommunityIdentityCurrent(captured))
            throw new InvalidOperationException("Official Community sign-in required");
        return new CommunityTransport(async (challenge, previous, ct) =>
        {
            if (!IsCommunityIdentityCurrent(captured)) throw new InvalidOperationException("Community account changed");
            var ticket = await IssueCommunityTicket(captured.Endpoint, captured.Session, challenge, previous)
                .WaitAsync(ct).ConfigureAwait(false);
            if (!IsCommunityIdentityCurrent(captured)) throw new InvalidOperationException("Community account changed");
            return ticket;
        }, () => IsCommunityIdentityCurrent(captured), generationWire:true, sharedGeneration:true,
           stageSceneClock:true, officialBeta:true, identityChanged:captured.Changed);
    }

    private CommunityTransport CaptureCommunityTransportFixture(bool generationWire, bool domainOnly,
        bool sharedGeneration = false)
    {
        var captured = CaptureCommunityIdentity();
        if (captured.Session == null || captured.Endpoint == null || !IsCommunityIdentityCurrent(captured))
            throw new InvalidOperationException("Community sign-in required");
        return new CommunityTransport(async (challenge, previous, ct) =>
        {
            if (!IsCommunityIdentityCurrent(captured))
                throw new InvalidOperationException("Community account changed");
            var ticket = await IssueCommunityTicket(captured.Endpoint, captured.Session, challenge, previous)
                .WaitAsync(ct).ConfigureAwait(false);
            if (!IsCommunityIdentityCurrent(captured))
                throw new InvalidOperationException("Community account changed");
            return ticket;
        }, () => IsCommunityIdentityCurrent(captured), generationWire, domainOnly, sharedGeneration, identityChanged:captured.Changed);
    }
}
