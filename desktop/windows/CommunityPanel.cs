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

    private static Uri? CommunityOrigin()
    {
        var value = Environment.GetEnvironmentVariable("LL_COMMUNITY_ORIGIN");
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
        if (origin != CommunityOrigin() || route is not ("servers" or "login" or "accounts") && !CommunityAuthenticatedRoute(route))
            throw new InvalidOperationException("Invalid Community request");
        var method = route == "servers" ? HttpMethod.Get : route == "me" ? HttpMethod.Patch : HttpMethod.Post;
        using var request = new HttpRequestMessage(method, new Uri(origin, "/v1/" + route));
        if (token != null && CommunityAuthenticatedRoute(route)) request.Headers.Authorization = new("Bearer", token);
        if (payload != null) request.Content = JsonContent.Create(payload);
        using var response = await CommunityHttp.SendAsync(request);
        if (response.StatusCode != HttpStatusCode.OK && response.StatusCode != HttpStatusCode.Created)
            throw new HttpRequestException(null, null, response.StatusCode);
        return await response.Content.ReadFromJsonAsync<JsonElement>();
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
    private string? communitySession
    {
        get { lock (communityIdentityGate) return selectedCommunitySession; }
        set { lock (communityIdentityGate) { if (selectedCommunitySession == value) return; selectedCommunitySession = value; ++communityIdentityGeneration; } }
    }
    private Uri? communityEndpoint
    {
        get { lock (communityIdentityGate) return selectedCommunityEndpoint; }
        set { lock (communityIdentityGate) { if (selectedCommunityEndpoint == value) return; selectedCommunityEndpoint = value; ++communityIdentityGeneration; } }
    }
    private (string? Session, Uri? Endpoint, long Generation) CaptureCommunityIdentity()
    {
        lock (communityIdentityGate)
            return (selectedCommunitySession, selectedCommunityEndpoint, communityIdentityGeneration);
    }
    private bool IsCommunityIdentityCurrent((string? Session, Uri? Endpoint, long Generation) captured)
    {
        lock (communityIdentityGate)
            return captured == (selectedCommunitySession, selectedCommunityEndpoint, communityIdentityGeneration)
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
