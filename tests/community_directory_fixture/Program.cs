// SPDX-License-Identifier: GPL-3.0-only
using System.Text.Json;
using System.Text.Json.Nodes;
namespace LibertyLink;
internal sealed partial class Launcher
{
    static void Check(bool success) { if (!success) throw new Exception("Directory contract failed"); }
    static JsonElement Element(JsonNode value) => JsonSerializer.SerializeToElement(value);
    static void Denied(JsonNode health, JsonNode directory) {
        try { _ = ValidateCommunityDirectory(Element(health), Element(directory)); }
        catch (Exception error) when (error is InvalidDataException or InvalidOperationException or KeyNotFoundException or FormatException) { return; }
        throw new Exception("Malformed directory accepted");
    }
    static int Main() {
        // Tests set only this process's environment. No network calls.
        Environment.SetEnvironmentVariable("LL_COMMUNITY_ORIGIN", null);
        Check(CommunityOrigin()?.AbsoluteUri == "https://144.24.204.196/");
        Environment.SetEnvironmentVariable("LL_COMMUNITY_ORIGIN", "https://fixture.invalid");
        Check(CommunityOrigin()?.Host == "fixture.invalid");
        foreach (var invalid in new[]{"http://fixture.invalid", "https://fixture.invalid/admin", "https://user@fixture.invalid", "disabled"}) {
            Environment.SetEnvironmentVariable("LL_COMMUNITY_ORIGIN", invalid); Check(CommunityOrigin() == null);
        }
        var health=JsonNode.Parse("""{"status":"ok","service":"libertylink-community","version":1,"registrationOpen":false}""")!;
        var directory=JsonNode.Parse("""{"servers":[{"id":"official-community","name":"Community","description":"","mode":"Freeroam","persistent":true,"campaign":false,"equalPlayerAccess":true,"playerOperators":false,"privilegedTrainer":false,"plannedActivities":["Jobs","Apartments","Garages","Racing","Minigames"],"maxPlayers":4,"online":false,"players":null,"joinable":false,"reason":"closed"}]}""")!;
        var (row,reg)=ValidateCommunityDirectory(Element(health),Element(directory)); Check(!reg&&!row.GetProperty("joinable").GetBoolean());
        health["registrationOpen"]=true; Check(ValidateCommunityDirectory(Element(health),Element(directory)).RegistrationOpen);
        foreach (var field in new[]{"campaign","playerOperators","privilegedTrainer","joinable"}) {
            var copy=directory.DeepClone();copy["servers"]![0]![field]=true;Denied(health,copy);
        }
        foreach (var field in new[]{"equalPlayerAccess","persistent"}) { var copy=directory.DeepClone();copy["servers"]![0]![field]=false;Denied(health,copy); }
        var wrong=directory.DeepClone();wrong["servers"]![0]!["players"]=1;Denied(health,wrong);
        wrong=directory.DeepClone();wrong["servers"]![0]!["maxPlayers"]=5;Denied(health,wrong);
        wrong=directory.DeepClone();wrong["servers"]![0]!["plannedActivities"]![0]="Story";Denied(health,wrong);
        wrong=health.DeepClone();wrong["service"]="other";Denied(wrong,directory);
        wrong=health.DeepClone();wrong["registrationOpen"]="true";Denied(wrong,directory);
        Console.WriteLine("Official origin, strict anonymous directory and closed registration contract passed (no network).");return 0;
    }
}
