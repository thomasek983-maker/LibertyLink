// SPDX-License-Identifier: GPL-3.0-only
using System.Buffers.Binary;
using System.Diagnostics;
using System.Text;
using System.Text.Json;

namespace LibertyLink;

// Domain result data is descriptive only: virtual entitlements and server
// ledger views, never local-world commands, authority, rewards or game handles.
internal sealed partial class CommunityTransport
{
    internal enum DomainStatus : ushort
    {
        Ok = 200, Invalid = 400, Denied = 403, Missing = 404,
        Conflict = 409, RateLimited = 429, Unavailable = 503
    }
    internal sealed record DomainResult<T>(DomainStatus Status, T? Value) where T : class;
    internal sealed record CatalogItem(string Id, string Label, bool? Available, int? Capacity);
    internal sealed record PropertyOwnership(string Id, string Label, string OwnershipId, bool? Available, int? Capacity);
    internal sealed record VirtualVehicle(string VehicleId, CatalogItem Model)
    {
        internal string Status => "virtual-entitlement";
    }
    internal sealed record PropertyState(ulong Revision, PropertyOwnership? Apartment, PropertyOwnership? Garage,
        IReadOnlyList<VirtualVehicle> Vehicles)
    {
        internal bool NativeEffects => false;
    }
    internal sealed record PropertyCatalog(IReadOnlyList<CatalogItem> Apartments, IReadOnlyList<CatalogItem> Garages,
        IReadOnlyList<CatalogItem> VehicleModels);
    internal enum ActivityKind { Taxi, Cargo, Race, CheckpointSprint }
    internal sealed record ActivityRoute(string Id, ActivityKind Kind, int RadiusM, int TimeLimitMs, int Points,
        IReadOnlyList<DomainPoint> Checkpoints);
    internal readonly record struct DomainPoint(double X, double Y, double Z);
    internal sealed record ActivityCatalog(IReadOnlyList<ActivityRoute> Routes);
    internal sealed record ActiveActivity(string RunId, string RouteId, ActivityKind Kind, int NextCheckpoint,
        int Checkpoints, int RemainingMs);
    internal enum ActivityEnd { SampleGap, Expired, NotCredited, UnsafeOrStale, VehicleOrRoleChanged,
        MovementDiscontinuity, Aborted, AdapterInvalidated, Disconnected, Completed }
    internal sealed record ActivityReceipt(string RunId, string RouteId, ActivityKind Kind, int Points, int ElapsedMs);
    internal sealed record ActivityResult(ActivityEnd Status, ActivityReceipt? Receipt);
    internal sealed record ActivityStatus(ActiveActivity? Active, ActivityResult? LastResult);
    internal sealed record ActivityBest(string RouteId, int BestMs, int Completions);
    internal sealed record ActivityProfile(int Points, int Completions, IReadOnlyList<ActivityBest> Best);

    private readonly bool domainOnly;
    private const int DomainMaxResponse = 256 * 1024;
    private const ulong DomainMaxRevision = 9007199254740990;
    private static readonly UTF8Encoding StrictUtf8 = new(false, true);
    private long lastDomainResponse; // deliberately retained across reconnect
    private PropertyState? propertyView;
    private PropertyCatalog? propertyCatalog;
    private bool activityStatusRead;

    private void ResetDomainViews()
    {
        propertyView = null;
        propertyCatalog = null;
        activityStatusRead = false;
    }

    private static bool CatalogId(string? s) => s is { Length: >= 1 and <= 48 } &&
        (s[0] is >= 'a' and <= 'z' || char.IsAsciiDigit(s[0])) &&
        s.All(c => c is >= 'a' and <= 'z' || char.IsAsciiDigit(c) || c is '-' or '_');
    private static bool OwnershipId(string? s) => s is { Length: 32 } && s.All(c => char.IsAsciiDigit(c) || c is >= 'a' and <= 'f');
    private static bool RouteId(string? s) => s is { Length: >= 1 and <= 48 } && s.All(c => char.IsAsciiLetterOrDigit(c) || c is '-' or '_');

    private static byte[] PropertyCommand(byte opcode, ulong revision, string id, bool ownership)
    {
        if (revision > DomainMaxRevision || !(ownership ? OwnershipId(id) : CatalogId(id)))
            throw new ArgumentException("Invalid Community property request");
        var body = new byte[9 + id.Length];
        body[0] = opcode;
        BinaryPrimitives.WriteUInt64BigEndian(body.AsSpan(1), revision);
        Encoding.ASCII.GetBytes(id.AsSpan(), body.AsSpan(9));
        return body;
    }
    private static byte[] GarageTransferCommand(ulong revision, string ownershipId, string catalogId)
    {
        if (revision > DomainMaxRevision || !OwnershipId(ownershipId) || !CatalogId(catalogId))
            throw new ArgumentException("Invalid Community garage transfer");
        // Fixed-width ownership ID followed by the bounded target catalog ID.
        var body = new byte[41 + catalogId.Length];
        body[0] = 12;
        BinaryPrimitives.WriteUInt64BigEndian(body.AsSpan(1), revision);
        Encoding.ASCII.GetBytes(ownershipId.AsSpan(), body.AsSpan(9,32));
        Encoding.ASCII.GetBytes(catalogId.AsSpan(), body.AsSpan(41));
        return body;
    }
    private static byte[] RouteCommand(string route)
    {
        if (!RouteId(route)) throw new ArgumentException("Invalid Community route");
        var body = new byte[1 + route.Length];
        body[0] = 10;
        Encoding.ASCII.GetBytes(route.AsSpan(), body.AsSpan(1));
        return body;
    }

    internal Task<DomainResult<PropertyState>> ReadPropertiesAsync(CancellationToken ct = default)
        => DomainAsync(new byte[] {1}, ParseProperties, ct);
    internal Task<DomainResult<PropertyCatalog>> ReadPropertyCatalogAsync(CancellationToken ct = default)
        => DomainAsync(new byte[] {2}, ParseCatalog, ct);
    internal Task<DomainResult<PropertyState>> ClaimApartmentAsync(ulong revision, string catalogId, CancellationToken ct = default)
        => DomainAsync(PropertyCommand(3, revision, catalogId, false), ParseProperties, ct, revision);
    internal Task<DomainResult<PropertyState>> ClaimGarageAsync(ulong revision, string catalogId, CancellationToken ct = default)
        => DomainAsync(PropertyCommand(4, revision, catalogId, false), ParseProperties, ct, revision);
    internal Task<DomainResult<PropertyState>> ReleaseApartmentAsync(ulong revision, string ownershipId, CancellationToken ct = default)
        => DomainAsync(PropertyCommand(5, revision, ownershipId, true), ParseProperties, ct, revision);
    internal Task<DomainResult<PropertyState>> ReleaseGarageAsync(ulong revision, string ownershipId, CancellationToken ct = default)
        => DomainAsync(PropertyCommand(6, revision, ownershipId, true), ParseProperties, ct, revision);
    internal Task<DomainResult<PropertyState>> TransferGarageAsync(ulong revision, string ownershipId, string catalogId,
        CancellationToken ct = default)
        => DomainAsync(GarageTransferCommand(revision, ownershipId, catalogId), ParseProperties, ct, revision);
    internal Task<DomainResult<ActivityCatalog>> ListActivitiesAsync(CancellationToken ct = default)
        => DomainAsync(new byte[] {7}, v => new ActivityCatalog(Array(v, 0, 128, ParseRoute)), ct);
    internal Task<DomainResult<ActivityStatus>> ReadActivityStatusAsync(CancellationToken ct = default)
        => DomainAsync(new byte[] {8}, ParseActivityStatus, ct);
    internal Task<DomainResult<ActivityProfile>> ReadActivityProfileAsync(CancellationToken ct = default)
        => DomainAsync(new byte[] {9}, ParseActivityProfile, ct);
    internal Task<DomainResult<ActivityStatus>> StartActivityAsync(string routeId, CancellationToken ct = default)
        => DomainAsync(RouteCommand(routeId), ParseActivityStatus, ct, activityMutation: true);
    internal Task<DomainResult<ActivityStatus>> AbortActivityAsync(CancellationToken ct = default)
        => DomainAsync(new byte[] {11}, ParseActivityStatus, ct, activityMutation: true);

    private int sharedDomainPending;

    // Allow at most one pending shared command. Rate pacing happens outside
    // the stream gate so the native child can keep exchanging P/T meanwhile.
    // Unknown or uncertain mutation results are never retried automatically.
    private async Task<DomainResult<T>> DomainAsync<T>(byte[] request, Func<JsonElement, T> parse, CancellationToken ct,
        ulong? expectedRevision = null, bool activityMutation = false) where T : class
    {
        if (stageSceneClock || !generationWire || (!domainOnly && !sharedGeneration))
            throw new InvalidOperationException("Explicit domain generation session required");
        if (!sharedGeneration)
            return await ExchangeDomainAsync(request, parse, ct, expectedRevision, activityMutation).ConfigureAwait(false);
        if (Interlocked.CompareExchange(ref sharedDomainPending, 1, 0) != 0)
            throw new InvalidOperationException("A Community command is already pending");
        try
        {
            // Only this caller may read/write lastDomainResponse in shared mode.
            if (lastDomainResponse != 0)
            {
                var wait = TimeSpan.FromMilliseconds(275) - Stopwatch.GetElapsedTime(lastDomainResponse);
                if (wait > TimeSpan.Zero) await Task.Delay(wait, ct).ConfigureAwait(false);
            }
            return await ExchangeDomainAsync(request, parse, ct, expectedRevision, activityMutation).ConfigureAwait(false);
        }
        finally { Interlocked.Exchange(ref sharedDomainPending, 0); }
    }

    private async Task<DomainResult<T>> ExchangeDomainAsync<T>(byte[] request, Func<JsonElement, T> parse,
        CancellationToken ct, ulong? expectedRevision, bool activityMutation) where T : class
    {
        await gate.WaitAsync(ct).ConfigureAwait(false);
        try
        {
            RequireIdentity();
            if (state != ConnectionState.Connected || tls == null || !selfKey.Valid || pipeClaimed != sharedGeneration)
                throw new InvalidOperationException("Community domain session unavailable");
            // ClaimPipeFixtureAsync pins this generation and forbids reconnect.
            // Only a successful recent T allows the launcher to submit a D.
            if (sharedGeneration && (lastResponse == 0 ||
                Stopwatch.GetElapsedTime(lastResponse) > TimeSpan.FromMilliseconds(750)))
                throw new InvalidOperationException("A recent native exchange is required");
            var previousProperty = propertyView;
            if (expectedRevision is { } revision && previousProperty?.Revision != revision)
                throw new InvalidOperationException("Refresh Community property revision before changing ownership");
            if (request[0] == 12)
            {
                var ownership = Encoding.ASCII.GetString(request,9,32);
                var target = Encoding.ASCII.GetString(request,41,request.Length-41);
                if (previousProperty?.Garage is not { } garage || garage.OwnershipId != ownership ||
                    garage.Id == target || propertyCatalog?.Garages.Any(item => item.Id == target &&
                        item.Available == true && item.Capacity >= previousProperty.Vehicles.Count) != true)
                    throw new InvalidOperationException("Refresh and review a suitable virtual garage before transfer");
            }
            if (activityMutation && !activityStatusRead)
                throw new InvalidOperationException("Refresh Community activity status before changing activity");
            using var timeout = CancellationTokenSource.CreateLinkedTokenSource(ct);
            timeout.CancelAfter(sharedGeneration ? TimeSpan.FromMilliseconds(500) : TimeSpan.FromSeconds(8));
            try
            {
                if (domainOnly && lastDomainResponse != 0)
                {
                    var wait = TimeSpan.FromMilliseconds(275) - Stopwatch.GetElapsedTime(lastDomainResponse);
                    if (wait > TimeSpan.Zero) await Task.Delay(wait, timeout.Token).ConfigureAwait(false);
                }
                RequireIdentity();
                // Invalidate prior reads before writing any potentially committing request.
                if (request[0] == 1 || expectedRevision.HasValue) propertyView = null;
                if (request[0] == 2 || expectedRevision.HasValue) propertyCatalog = null;
                if (request[0] == 8 || activityMutation) activityStatusRead = false;
                var frame = new byte[3 + request.Length];
                frame[0] = (byte)'D';
                BinaryPrimitives.WriteUInt16BigEndian(frame.AsSpan(1), (ushort)request.Length);
                request.CopyTo(frame, 3);
                await tls.WriteAsync(frame.AsMemory(), timeout.Token).ConfigureAwait(false);
                var hdr = new byte[7];
                await ReadFull(tls, hdr, timeout.Token).ConfigureAwait(false);
                var status = (DomainStatus)BinaryPrimitives.ReadUInt16BigEndian(hdr.AsSpan(1));
                var length = BinaryPrimitives.ReadUInt32BigEndian(hdr.AsSpan(3));
                if (hdr[0] != (byte)'d' || !Enum.IsDefined(status) || length > DomainMaxResponse ||
                    (status == DomainStatus.Ok ? length == 0 : length != 0))
                    throw InvalidDomain();
                T? value = null;
                if (status == DomainStatus.Ok)
                {
                    var data = new byte[(int)length];
                    await ReadFull(tls, data, timeout.Token).ConfigureAwait(false);
                    value = ReadResult(data, parse);
                    if (expectedRevision is { } prior)
                    {
                        if (value is not PropertyState property || property.Revision != prior + 1)
                            throw InvalidDomain(); // successful ownership mutation advances the revision
                        var id = Encoding.ASCII.GetString(request, 9, request.Length - 9);
                        if (!(request[0] switch
                        {
                            3 => property.Apartment?.Id == id,
                            4 => property.Garage?.Id == id,
                            5 => property.Apartment == null,
                            6 => property.Garage == null,
                            12 => previousProperty is { Garage: { } oldGarage } &&
                                property.Garage is { } newGarage &&
                                newGarage.Id == Encoding.ASCII.GetString(request,41,request.Length-41) &&
                                newGarage.OwnershipId != oldGarage.OwnershipId && newGarage.Available != false &&
                                newGarage.Capacity is > 0 && newGarage.Capacity >= property.Vehicles.Count &&
                                property.Apartment == previousProperty.Apartment &&
                                property.Vehicles.SequenceEqual(previousProperty.Vehicles),
                            _ => false
                        })) throw InvalidDomain();
                    }
                    if (activityMutation)
                    {
                        if (value is not ActivityStatus activity ||
                            (request[0] == 10 ? activity.Active?.RouteId != Encoding.ASCII.GetString(request,1,request.Length-1)
                                             : activity.Active != null)) throw InvalidDomain();
                    }
                }
                // A transfer may commit before the relay rejects a malformed
                // response or times out. 503 is not a definite negative receipt.
                if (request[0] == 12 && status == DomainStatus.Unavailable) throw InvalidDomain();
                RequireIdentity();
                lastDomainResponse = Stopwatch.GetTimestamp();
                if (value is PropertyState properties) propertyView = properties;
                if (value is PropertyCatalog catalog) propertyCatalog = catalog;
                if (value is ActivityStatus) activityStatusRead = true;
                return new DomainResult<T>(status, value);
            }
            catch
            {
                // Even if cancelled before a reply, the service may have committed.
                // Reconnect is explicit, never retry; refresh the durable state.
                lastDomainResponse = Stopwatch.GetTimestamp();
                ResetDomainViews();
                Interrupted();
                throw;
            }
        }
        finally { gate.Release(); }
    }

    private static InvalidDataException InvalidDomain() => new("Invalid Community domain response");
    private static T ReadResult<T>(byte[] data, Func<JsonElement,T> parse)
    {
        try
        {
            _ = StrictUtf8.GetCharCount(data); // reject invalid UTF-8 before JSON parsing
            using var document = JsonDocument.Parse(data, new JsonDocumentOptions { MaxDepth = 12 });
            return parse(document.RootElement);
        }
        catch (Exception ex) when (ex is JsonException or DecoderFallbackException or InvalidOperationException or
            FormatException or ArgumentException or OverflowException)
        { throw InvalidDomain(); }
    }
    // Exact schema validation, including duplicate/unknown fields at every object.
    private static void Fields(JsonElement v, string[] required, params string[] optional)
    {
        if (v.ValueKind != JsonValueKind.Object) throw InvalidDomain();
        var seen = new HashSet<string>(StringComparer.Ordinal);
        foreach (var p in v.EnumerateObject())
            if (!seen.Add(p.Name) || (!required.Contains(p.Name, StringComparer.Ordinal) &&
                !optional.Contains(p.Name, StringComparer.Ordinal))) throw InvalidDomain();
        if (required.Any(k => !seen.Contains(k))) throw InvalidDomain();
    }
    private static IReadOnlyList<T> Array<T>(JsonElement v, int lo, int hi, Func<JsonElement,T> parse)
    {
        if (v.ValueKind != JsonValueKind.Array || v.GetArrayLength() < lo || v.GetArrayLength() > hi) throw InvalidDomain();
        return System.Array.AsReadOnly(v.EnumerateArray().Select(parse).ToArray());
    }
    private static string Text(JsonElement v, Func<string?,bool> valid)
    {
        if (v.ValueKind != JsonValueKind.String || v.GetString() is not { } s || !valid(s)) throw InvalidDomain();
        return s;
    }
    private static string Label(JsonElement v) => Text(v, s => s != null && StrictUtf8.GetByteCount(s) is >= 1 and <= 256);
    private static int Int(JsonElement v, int lo, int hi)
    {
        if (!v.TryGetInt32(out int n) || n < lo || n > hi) throw InvalidDomain();
        return n;
    }
    private static bool Bool(JsonElement v)
    {
        if (v.ValueKind is not (JsonValueKind.True or JsonValueKind.False)) throw InvalidDomain();
        return v.GetBoolean();
    }
    private static CatalogItem ParseDescriptor(JsonElement v, bool garage, bool available, bool entitlement = false)
    {
        var keys = new List<string> {"id","label"};
        if (garage) keys.Add("capacity");
        if (available) keys.Add("available");
        Fields(v, keys.ToArray(), entitlement ? new[]{"available"} : System.Array.Empty<string>());
        bool? availability = available ? Bool(v.GetProperty("available")) : null;
        if (entitlement && v.TryGetProperty("available",out var retired))
        {
            if (Bool(retired)) throw InvalidDomain();
            availability = false;
        }
        return new(Text(v.GetProperty("id"), CatalogId), Label(v.GetProperty("label")),
            availability, garage ? Int(v.GetProperty("capacity"),1,16) : null);
    }
    private static PropertyOwnership? ParseOwnership(JsonElement v, bool garage)
    {
        if (v.ValueKind == JsonValueKind.Null) return null;
        Fields(v, new[]{"id","label","ownershipId"}, garage ? new[]{"available","capacity"} : new[]{"available"});
        return new(Text(v.GetProperty("id"),CatalogId), Label(v.GetProperty("label")),
            Text(v.GetProperty("ownershipId"),OwnershipId),
            v.TryGetProperty("available",out var a) ? Bool(a) : null,
            v.TryGetProperty("capacity",out var c) ? Int(c,1,16) : null);
    }
    private static PropertyState ParseProperties(JsonElement v)
    {
        Fields(v,new[]{"revision","apartment","garage","vehicles","nativeEffects"});
        if (!v.GetProperty("revision").TryGetUInt64(out ulong revision) || revision > DomainMaxRevision ||
            Bool(v.GetProperty("nativeEffects"))) throw InvalidDomain();
        return new(revision,ParseOwnership(v.GetProperty("apartment"),false),ParseOwnership(v.GetProperty("garage"),true),
            Array(v.GetProperty("vehicles"),0,16,a =>
            {
                Fields(a,new[]{"vehicleId","model","status"});
                _ = Text(a.GetProperty("status"),s => s == "virtual-entitlement");
                return new VirtualVehicle(Text(a.GetProperty("vehicleId"),OwnershipId),ParseDescriptor(a.GetProperty("model"),false,false,entitlement:true));
            }));
    }
    private static PropertyCatalog ParseCatalog(JsonElement v)
    {
        Fields(v,new[]{"apartments","garages","vehicleModels"});
        return new(Array(v.GetProperty("apartments"),0,128,a=>ParseDescriptor(a,false,true)),
            Array(v.GetProperty("garages"),0,128,a=>ParseDescriptor(a,true,true)),
            Array(v.GetProperty("vehicleModels"),0,128,a=>ParseDescriptor(a,false,false)));
    }
    private static ActivityKind Kind(JsonElement v) => Text(v,s=>s is "Taxi" or "Cargo" or "Race" or "CheckpointSprint") switch
    {
        "Taxi" => ActivityKind.Taxi, "Cargo" => ActivityKind.Cargo,
        "Race" => ActivityKind.Race, "CheckpointSprint" => ActivityKind.CheckpointSprint,
        _ => throw InvalidDomain()
    };
    private static double Coordinate(JsonElement v)
    {
        if (!v.TryGetDouble(out double n) || !double.IsFinite(n) || n < -100000 || n > 100000) throw InvalidDomain();
        return n;
    }
    private static ActivityRoute ParseRoute(JsonElement v)
    {
        Fields(v,new[]{"id","kind","radiusM","timeLimitMs","points","checkpoints"});
        return new(Text(v.GetProperty("id"),RouteId),Kind(v.GetProperty("kind")),Int(v.GetProperty("radiusM"),4,30),
            Int(v.GetProperty("timeLimitMs"),30000,1800000),Int(v.GetProperty("points"),1,100000),
            Array(v.GetProperty("checkpoints"),2,16,a =>
            {
                if (a.ValueKind != JsonValueKind.Array || a.GetArrayLength() != 3) throw InvalidDomain();
                return new DomainPoint(Coordinate(a[0]),Coordinate(a[1]),Coordinate(a[2]));
            }));
    }
    private static ActivityStatus ParseActivityStatus(JsonElement v)
    {
        Fields(v,new[]{"active","lastResult"});
        var active = v.GetProperty("active"); var result = v.GetProperty("lastResult");
        if (active.ValueKind != JsonValueKind.Null)
        {
            if (result.ValueKind != JsonValueKind.Null) throw InvalidDomain();
            Fields(active,new[]{"runId","routeId","kind","nextCheckpoint","checkpoints","remainingMs"});
            var checkpoints=Int(active.GetProperty("checkpoints"),2,16);
            return new(new(Text(active.GetProperty("runId"),OwnershipId),Text(active.GetProperty("routeId"),RouteId),
                Kind(active.GetProperty("kind")),Int(active.GetProperty("nextCheckpoint"),0,checkpoints),checkpoints,
                Int(active.GetProperty("remainingMs"),0,1800000)),null);
        }
        if (result.ValueKind == JsonValueKind.Null) return new(null,null);
        if (result.ValueKind != JsonValueKind.Object || !result.TryGetProperty("status",out var status)) throw InvalidDomain();
        var end = Text(status,s=>s != null) switch
        {
            "sample-gap" => ActivityEnd.SampleGap, "expired" => ActivityEnd.Expired, "not-credited" => ActivityEnd.NotCredited,
            "unsafe-or-stale" => ActivityEnd.UnsafeOrStale, "vehicle-or-role-changed" => ActivityEnd.VehicleOrRoleChanged,
            "movement-discontinuity" => ActivityEnd.MovementDiscontinuity, "aborted" => ActivityEnd.Aborted,
            "adapter-invalidated" => ActivityEnd.AdapterInvalidated, "disconnected" => ActivityEnd.Disconnected,
            "completed" => ActivityEnd.Completed, _ => throw InvalidDomain()
        };
        if (end != ActivityEnd.Completed)
        {
            Fields(result,new[]{"status"});
            return new(null,new(end,null));
        }
        Fields(result,new[]{"status","routeId","kind","points","elapsedMs","runId"});
        return new(null,new(end,new(Text(result.GetProperty("runId"),OwnershipId),Text(result.GetProperty("routeId"),RouteId),
            Kind(result.GetProperty("kind")),Int(result.GetProperty("points"),1,100000),Int(result.GetProperty("elapsedMs"),0,1800000))));
    }
    private static ActivityProfile ParseActivityProfile(JsonElement v)
    {
        Fields(v,new[]{"points","completions","best"});
        return new(Int(v.GetProperty("points"),0,204800000),Int(v.GetProperty("completions"),0,2048),
            Array(v.GetProperty("best"),0,2048,a =>
            {
                Fields(a,new[]{"routeId","bestMs","completions"});
                return new ActivityBest(Text(a.GetProperty("routeId"),RouteId),Int(a.GetProperty("bestMs"),0,1800000),
                    Int(a.GetProperty("completions"),1,2048));
            }));
    }
}
