// SPDX-License-Identifier: GPL-3.0-only
using LibertyLink;
static void Check(bool success,string label){if(!success)throw new Exception(label);}
static void Reject(Action action,string label){try{action();}catch(ArgumentException){return;}throw new Exception("Expected refusal: "+label);}
string folder=Path.GetFullPath(Path.Combine(Path.GetTempPath(),"ll-dashboard-fixture"));
string[] good={"--tauri-lan-play",folder,"192.168.10.3","27890","192.168.10.2","Player","cs"};
var parsed=WindowsDashboardBridge.Parse(good);
Check(parsed.Action=="play"&&parsed.GameFolder==folder&&parsed.Host=="192.168.10.3"&&
      parsed.Bind=="192.168.10.2"&&parsed.Port==27890&&parsed.Language=="cs","exact LAN command");
Check(WindowsDashboardBridge.Parse(new[]{"--tauri-lan-install",folder}).Action=="install","install parser");
Check(WindowsDashboardBridge.Protocol=="LibertyLink-LAN-Bridge/2"&&WindowsDashboardBridge.Parse(new[]{"--tauri-lan-status",folder}).Action=="status","read-only v2 status parser");
Reject(()=>WindowsDashboardBridge.Parse(new[]{"--tauri-lan-status",folder,"--community"}),"extra status mode");
foreach(string address in new[]{"10.1.2.3","172.16.0.1","172.31.255.254","192.168.0.1","100.64.10.1","100.127.0.1"})
    Check(WindowsDashboardBridge.TrustedAddress(address)==address,"accepted private address");
foreach(string address in new[]{"8.8.8.8","127.0.0.1","169.254.1.5","172.15.0.1","172.32.0.1","100.63.0.1","100.128.0.1","::1","localhost","192.168.01.1","192.168.1.1:27890"})
    Reject(()=>WindowsDashboardBridge.TrustedAddress(address),"non-private/noncanonical host");
foreach(var change in new (int Index,string Value)[]{(0,"--community"),(1,"relative"),(1,@"\\server\share"),(2,"144.24.0.1"),(3,"1023"),(3,"65536"),(3,"+27890"),(4,"8.8.8.8"),(5,"a; arbitrary command"),(6,"de")}){
    var invalid=(string[])good.Clone();invalid[change.Index]=change.Value;
    Reject(()=>WindowsDashboardBridge.Parse(invalid),"invalid field "+change.Index);
}
Reject(()=>WindowsDashboardBridge.Parse(good.Concat(new[]{"secret"}).ToArray()),"extra argument");
Check(!parsed.SharedWorld&&WindowsDashboardBridge.Parse(good.Concat(new[]{"shared-world-test"}).ToArray()).SharedWorld,"shared world choice");
Reject(()=>WindowsDashboardBridge.Parse(good.Concat(new[]{"shared-world-test","x"}).ToArray()),"argument after shared world choice");
Reject(()=>WindowsDashboardBridge.Parse(new[]{"--tauri-lan-install",folder,"--community"}),"extra install mode");
string temp=Directory.CreateTempSubdirectory("ll-dashboard-manifest-").FullName;
try{
    File.WriteAllText(Path.Combine(temp,"LibertyLink-Version.txt"),"LibertyLink=0.5.0\nProtocol=LLN3\n");
    WindowsDashboardBridge.VerifyPayloadManifest(temp);
    File.WriteAllText(Path.Combine(temp,"LibertyLink-Version.txt"),"LibertyLink=0.5.0\nProtocol=LLN2\n");
    bool refused=false;try{WindowsDashboardBridge.VerifyPayloadManifest(temp);}catch(IOException){refused=true;}
    Check(refused,"old protocol refused");
    // Real managed PE with version 1.2.0.59, no GTA data or game execution.
    string game=Directory.CreateDirectory(Path.Combine(temp,"game")).FullName;
    string exe=Path.Combine(game,"GTAIV.exe");
    string asi=Path.Combine(game,"plugins","iv-coop.asi");
    string receipt=Path.Combine(game,GameInstall.ReceiptPath);
    string payload=Directory.CreateDirectory(Path.Combine(temp,"payload")).FullName;
    File.WriteAllText(Path.Combine(payload,"LibertyLink-Version.txt"),"LibertyLink=0.5.0\nProtocol=LLN3\n");
    string source=Path.Combine(payload,"iv-coop.asi");
    File.WriteAllText(source,"current module fixture");
    File.WriteAllText(Path.Combine(payload,"SHA256SUMS.txt"),GameInstall.Hash(source)+"  iv-coop.asi\n");
    string State()=>WindowsDashboardBridge.InspectGame(game,payload);
    Dictionary<string,string> Snapshot()=>Directory.EnumerateFiles(game,"*",SearchOption.AllDirectories)
        .ToDictionary(p=>p,GameInstall.Hash);
    void Status(string expected) {
        var before=Snapshot();
        Check(State()==expected,"status expected "+expected+" got "+State());
        var after=Snapshot();
        Check(before.Count==after.Count&&before.All(p=>after.TryGetValue(p.Key,out var hash)&&hash==p.Value),"read-only status mutated game");
    }
    Status("missingGame");
    File.WriteAllText(exe,"not a PE executable");Status("unsupportedGame");
    File.Copy(typeof(GameInstall).Assembly.Location,exe,true);
    Check(GameInstall.Check(game)==GameInstall.Hash(exe),"fixture PE version");
    Status("installRequired");
    Check(!Directory.Exists(Path.Combine(game,"plugins")),"status created plugins directory");
    Directory.CreateDirectory(Path.Combine(game,"plugins"));
    File.WriteAllText(asi,"foreign or unrecorded ASI");Status("repairRequired");
    File.Move(asi,asi+".disabled");Status("repairRequired");File.Delete(asi+".disabled");
    File.WriteAllText(asi,"old module");
    File.WriteAllText(Path.Combine(game,"dinput8.dll"),"original loader");
    void WriteReceipt()=>File.WriteAllText(receipt,System.Text.Json.JsonSerializer.Serialize(new GameInstall.Receipt(
        GameInstall.Hash(exe),new List<GameInstall.Entry>{new("plugins/iv-coop.asi",GameInstall.Hash(asi)),new("dinput8.dll",GameInstall.Hash(Path.Combine(game,"dinput8.dll")))})));
    WriteReceipt();Status("updateRequired");
    File.Copy(source,asi,true);Status("repairRequired");WriteReceipt();Status("current");
    File.WriteAllText(asi,"corrupted current module");Status("repairRequired");
    File.WriteAllText(receipt,"{broken");Status("repairRequired");
    File.Copy(source,asi,true);WriteReceipt();File.WriteAllText(source,"tampered payload");Status("bridgeUnavailable");

}finally{Directory.Delete(temp,true);}
Console.WriteLine("Native dashboard v2 parser, manifest and actual synthetic PE/module read-only status verification PASS (no real game/save access).");
