// SPDX-License-Identifier: GPL-3.0-only
using System.Net;
using System.Net.Http;
using System.Net.Http.Json;
using System.Text.Json;

namespace LibertyLink;

internal sealed partial class Launcher
{
    private static readonly HttpClient CommunityHttp = new(new HttpClientHandler
    {
        AllowAutoRedirect = false, UseCookies = false, UseProxy = false
    }) { Timeout = TimeSpan.FromSeconds(8), MaxResponseContentBufferSize = 65536 };

    // Official operator-owned HTTPS service; explicit empty/invalid override
    // disables the account client. Never fall back after a failed override.
    private const string OfficialCommunityOrigin = "https://144.24.204.196";
    private static Uri? CommunityOrigin()
    {
        var value = Environment.GetEnvironmentVariable("LL_COMMUNITY_ORIGIN") ?? OfficialCommunityOrigin;
        return Uri.TryCreate(value, UriKind.Absolute, out var u) && u.Scheme == "https"
            && u.UserInfo == "" && u.GetLeftPart(UriPartial.Authority) == value ? u : null;
    }

    private static string CheckedSession(JsonElement data, string username)
    {
        string? token = data.GetProperty("token").GetString();
        if (token is not { Length: 43 } || !token.All(c => char.IsAsciiLetterOrDigit(c) || c is '-' or '_') ||
            !string.Equals(data.GetProperty("account").GetProperty("username").GetString(), username, StringComparison.OrdinalIgnoreCase) ||
            data.GetProperty("preferredMode").GetString() is not ("Freeroam" or "Jobs" or "Racing" or "Minigames"))
            throw new InvalidDataException("Invalid account response");
        return token;
    }

    private static bool CommunityAuthenticatedRoute(string route) => route is "me" or "logout" or "logout-all" or "password" or "entry";

    private static async Task<JsonElement> CommunityRequest(Uri origin, string route, string? token, object? payload)
    {
        if (origin != CommunityOrigin() || route is not ("health" or "servers" or "login" or "accounts") && !CommunityAuthenticatedRoute(route))
            throw new InvalidOperationException("Invalid Community request");
        var method = route is "health" or "servers" ? HttpMethod.Get : route == "me" ? HttpMethod.Patch : HttpMethod.Post;
        using var request = new HttpRequestMessage(method, new Uri(origin, route == "health" ? "/health" : "/v1/" + route));
        request.Headers.Accept.ParseAdd("application/json");
        request.Headers.CacheControl = new() { NoStore = true };
        if (token != null && CommunityAuthenticatedRoute(route)) request.Headers.Authorization = new("Bearer", token);
        if (payload != null) request.Content = JsonContent.Create(payload);
        using var response = await CommunityHttp.SendAsync(request);
        if (response.StatusCode != HttpStatusCode.OK && response.StatusCode != HttpStatusCode.Created)
            throw new HttpRequestException(null, null, response.StatusCode);
        if (!string.Equals(response.Content.Headers.ContentType?.MediaType, "application/json", StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Invalid Community response content type");
        return await response.Content.ReadFromJsonAsync<JsonElement>();
    }

    // Companion to the Tauri and Mac strict directory checks. Anonymous
    // health/list traffic cannot authorize gameplay or revoke a session.
    internal static (JsonElement Row, bool RegistrationOpen) ValidateCommunityDirectory(JsonElement health, JsonElement directory)
    {
        static string CheckedText(JsonElement row, string key, int max, bool allowEmpty)
        {
            var value = row.GetProperty(key).GetString() ?? throw new InvalidDataException("Missing Community text");
            if ((!allowEmpty && string.IsNullOrWhiteSpace(value)) || value.Length > max || value.Any(char.IsControl))
                throw new InvalidDataException("Invalid Community text");
            return value;
        }
        if (health.GetProperty("status").GetString() != "ok" || health.GetProperty("service").GetString() != "libertylink-community" || health.GetProperty("version").GetInt32() != 1)
            throw new InvalidDataException("Invalid Community health");
        var registrationOpen = health.GetProperty("registrationOpen").GetBoolean();
        var rows = directory.GetProperty("servers");
        if (rows.GetArrayLength() != 1) throw new InvalidDataException("Unexpected Community directory");
        var row = rows[0];
        var capacity = row.GetProperty("maxPlayers").GetInt32();
        var players = row.GetProperty("players");
        int? count = players.ValueKind == JsonValueKind.Null ? null : players.GetInt32();
        bool online = row.GetProperty("online").GetBoolean(), joinable = row.GetProperty("joinable").GetBoolean();
        var activities = row.GetProperty("plannedActivities").EnumerateArray().Select(a => a.GetString()).ToArray();
        if (row.GetProperty("id").GetString() != "official-community" || row.GetProperty("mode").GetString() != "Freeroam" ||
            !row.GetProperty("persistent").GetBoolean() || row.GetProperty("campaign").GetBoolean() ||
            !row.GetProperty("equalPlayerAccess").GetBoolean() || row.GetProperty("playerOperators").GetBoolean() || row.GetProperty("privilegedTrainer").GetBoolean() ||
            capacity is < 1 or > 4 || (count.HasValue && (count.Value < 0 || count.Value > capacity)) ||
            (!online && (count.HasValue || joinable)) || (joinable && !count.HasValue) ||
            activities.Length != 5 || !new HashSet<string?>(activities).SetEquals(new[] { "Jobs", "Apartments", "Garages", "Racing", "Minigames" }))
            throw new InvalidDataException("Invalid Community directory policy");
        _ = CheckedText(row, "name", 64, false);
        _ = CheckedText(row, "description", 280, true);
        _ = CheckedText(row, "reason", 280, true);
        return (row, registrationOpen);
    }

    private static async Task<(JsonElement Row, bool RegistrationOpen)> ReadCommunityDirectory(Uri origin)
    {
        var health = await CommunityRequest(origin, "health", null, null);
        var listing = await CommunityRequest(origin, "servers", null, null);
        return ValidateCommunityDirectory(health, listing);
    }

    // Called only from an authenticated Community connection. Never route this through Play().
    internal async Task<string> RequestCommunityEntry(string challenge, string? previous)
    {
        var captured = CaptureCommunityIdentity();
        if (captured.Endpoint == null || captured.Session == null || !IsCommunityIdentityCurrent(captured))
            throw new InvalidOperationException("Community sign-in required");
        var ticket = await IssueCommunityTicket(captured.Endpoint, captured.Session, challenge, previous);
        if (!IsCommunityIdentityCurrent(captured)) throw new InvalidOperationException("Session changed");
        return ticket;
    }

    // The launcher UI changes this selection on its own thread. Capture a
    // monotonic generation, so switching away and back still invalidates the
    // old transport. No credentials enter the native IPC protocol.
    private readonly object communityIdentityGate = new();
    private string? selectedCommunitySession;
    private Uri? selectedCommunityEndpoint;
    private long communityIdentityGeneration;
    private CancellationTokenSource communityIdentityChanged = new();
    private string? communitySession
    {
        get { lock (communityIdentityGate) return selectedCommunitySession; }
        set {
            CancellationTokenSource old;
            lock (communityIdentityGate) {
                if (selectedCommunitySession == value) return;
                selectedCommunitySession = value; ++communityIdentityGeneration;
                old = communityIdentityChanged; communityIdentityChanged = new();
            }
            // Cancel outside the identity lock: callbacks may inspect identity.
            old.Cancel();
        }
    }
    private Uri? communityEndpoint
    {
        get { lock (communityIdentityGate) return selectedCommunityEndpoint; }
        set {
            CancellationTokenSource old;
            lock (communityIdentityGate) {
                if (selectedCommunityEndpoint == value) return;
                selectedCommunityEndpoint = value; ++communityIdentityGeneration;
                old = communityIdentityChanged; communityIdentityChanged = new();
            }
            old.Cancel();
        }
    }
    private (string? Session, Uri? Endpoint, long Generation, CancellationToken Changed) CaptureCommunityIdentity()
    {
        lock (communityIdentityGate)
            return (selectedCommunitySession, selectedCommunityEndpoint, communityIdentityGeneration, communityIdentityChanged.Token);
    }
    private bool IsCommunityIdentityCurrent((string? Session, Uri? Endpoint, long Generation, CancellationToken Changed) captured)
    {
        lock (communityIdentityGate)
            return captured == (selectedCommunitySession, selectedCommunityEndpoint, communityIdentityGeneration, communityIdentityChanged.Token) && !captured.Changed.IsCancellationRequested
                && captured.Endpoint is not null && CommunityOrigin() == captured.Endpoint;
    }

    private static async Task<string> IssueCommunityTicket(Uri origin, string session, string challenge, string? previous)
    {
        static bool Valid(string? s) => s is { Length: 43 } && s.All(c => char.IsAsciiLetterOrDigit(c) || c is '-' or '_');
        if (origin != CommunityOrigin() || !Valid(session) || !Valid(challenge) || (previous != null && !Valid(previous)))
            throw new InvalidOperationException("Invalid community connection");
        var reply = await CommunityRequest(origin, "entry", session, new {
            version = 1, server = "official-community", context = "Community", mode = "Freeroam",
            challenge, previous
        });
        string? ticket = reply.GetProperty("ticket").GetString();
        if (reply.EnumerateObject().Count() != 8 || reply.GetProperty("version").GetInt32() != 1 ||
            reply.GetProperty("server").GetString() != "official-community" ||
            reply.GetProperty("context").GetString() != "Community" ||
            reply.GetProperty("mode").GetString() != "Freeroam" ||
            reply.GetProperty("challenge").GetString() != challenge ||
            reply.GetProperty("previous").GetString() != previous ||
            reply.GetProperty("expiresInMs").GetInt32() != 30000 || !Valid(ticket))
            throw new InvalidOperationException("Invalid community reply");
        return ticket!;
    }
}
