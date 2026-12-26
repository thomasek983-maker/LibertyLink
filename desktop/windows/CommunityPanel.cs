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
        AllowAutoRedirect = false, UseCookies = false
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

    private static async Task<JsonElement> CommunityRequest(Uri origin, string route, string? token, object? payload)
    {
        var method = route == "servers" ? HttpMethod.Get : route == "me" ? HttpMethod.Patch : HttpMethod.Post;
        using var request = new HttpRequestMessage(method, new Uri(origin, "/v1/" + route));
        if (token != null && route != "servers") request.Headers.Authorization = new("Bearer", token);
        if (payload != null) request.Content = JsonContent.Create(payload);
        using var response = await CommunityHttp.SendAsync(request);
        if (response.StatusCode != HttpStatusCode.OK && response.StatusCode != HttpStatusCode.Created)
            throw new HttpRequestException(null, null, response.StatusCode);
        return await response.Content.ReadFromJsonAsync<JsonElement>();
    }

    // Called only from an authenticated Community connection. Never route this through Play().
    internal async Task<string> RequestCommunityEntry(string challenge, string? previous)
    {
        var origin = CommunityOrigin();
        var session = communitySession;
        if (origin == null || session == null || origin != communityEndpoint)
            throw new InvalidOperationException("Community sign-in required");
        var ticket = await IssueCommunityTicket(origin, session, challenge, previous);
        if (session != communitySession) throw new InvalidOperationException("Session changed");
        return ticket;
    }

    private string? communitySession;
    private Uri? communityEndpoint;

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
