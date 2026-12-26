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
}
