// SPDX-License-Identifier: GPL-3.0-only
using System.Net;

namespace LibertyLink;

internal sealed partial class Launcher
{
    static async Task Main()
    {
        var origin = CommunityOrigin();
        if (origin == null || origin.Host != "127.0.0.1")
            throw new InvalidOperationException("Expected a loopback HTTPS endpoint");
        // A stale/malicious origin or unlisted route must be refused before HTTP.
        foreach (var bad in new[] { (Origin: origin, Route: "../admin/settings"),
                                    (Origin: new Uri("https://127.0.0.1:1"), Route: "login") })
        {
            try
            {
                await CommunityRequest(bad.Origin, bad.Route, null, null);
                throw new Exception("Unexpected Community request accepted");
            }
            catch (InvalidOperationException e) when (e.Message == "Invalid Community request") { }
        }
        var user = new { username = "ClientTest", password = Guid.NewGuid().ToString("N") };
        var registration = await CommunityRequest(origin, "accounts", null, user);
        var token = CheckedSession(registration, user.username);
        try
        {
            CheckedSession(registration, "OtherUser");
            throw new Exception("Accepted another identity");
        }
        catch (InvalidDataException) { }
        var launcher = new Launcher { communitySession = token, communityEndpoint = origin };
        var challenge = Convert.ToBase64String(System.Security.Cryptography.RandomNumberGenerator.GetBytes(32))
            .TrimEnd('=').Replace('+','-').Replace('/','_');
        string ticket = await launcher.RequestCommunityEntry(challenge, null);
        if (ticket.Length != 43) throw new Exception("Bad ticket");
        Console.WriteLine("Windows HTTPS entry passed");
        var directory = await CommunityRequest(origin, "servers", null, null);
        if (directory.GetProperty("servers")[0].GetProperty("joinable").GetBoolean())
            throw new Exception("Unexpected public join");
        await CommunityRequest(origin, "me", token, new { preferredMode = "Racing" });
        await CommunityRequest(origin, "logout", token, null);
        try
        {
            await CommunityRequest(origin, "me", token, new { preferredMode = "Freeroam" });
            throw new Exception("Revoked session accepted");
        }
        catch (HttpRequestException e) when (e.StatusCode == HttpStatusCode.Unauthorized) { }
        var login = await CommunityRequest(origin, "login", null, user);
        if (login.GetProperty("preferredMode").GetString() != "Racing")
            throw new Exception("Lost mode");
        var changed = new { user.username, password = Guid.NewGuid().ToString("N") };
        var credential = CheckedSession(login, user.username);
        await CommunityRequest(origin, "password", credential,
            new { currentPassword = user.password, newPassword = changed.password });
        try
        {
            await CommunityRequest(origin, "me", credential, new { preferredMode = "Jobs" });
            throw new Exception("Previous password session survived");
        }
        catch (HttpRequestException e) when (e.StatusCode == HttpStatusCode.Unauthorized) { }
        var fresh = await CommunityRequest(origin, "login", null, changed);
        await CommunityRequest(origin, "logout-all", CheckedSession(fresh, user.username), null);
        Console.WriteLine("HTTPS identity validation, password rotation and global sign-out passed");
        Console.WriteLine("Launcher HTTPS registration, directory, preferences, login and revocation passed");
    }
}
