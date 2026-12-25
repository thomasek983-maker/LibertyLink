// SPDX-License-Identifier: GPL-3.0-only
using System.Diagnostics;
using System.Text;
using LibertyLink;

static void Check(bool value, string diagnostic)
{
    if (!value) throw new Exception(diagnostic);
}

static void Block(Action action, string expected)
{
    try { action(); }
    catch (IOException error) when (error.Message.Contains(expected, StringComparison.OrdinalIgnoreCase)) { return; }
    throw new Exception("Expected a refusal containing: " + expected);
}

static void Junction(string path, string target)
{
    string Quote(string value) => "'" + value.Replace("'", "''") + "'";
    string command = "$ErrorActionPreference='Stop'; New-Item -ItemType Junction -Path " +
                     Quote(path) + " -Target " + Quote(target) + " | Out-Null";
    var psi = new ProcessStartInfo("powershell.exe") { UseShellExecute = false, CreateNoWindow = true };
    foreach (string arg in new[] {"-NoProfile", "-NonInteractive", "-EncodedCommand",
        Convert.ToBase64String(Encoding.Unicode.GetBytes(command))}) psi.ArgumentList.Add(arg);
    using var process = Process.Start(psi) ?? throw new Exception("Could not start junction fixture.");
    process.WaitForExit();
    Check(process.ExitCode == 0, "Could not create junction fixture.");
}

static (string Documents, string Local, string Slot) Profile(string root, string label)
{
    string docs = Directory.CreateDirectory(Path.Combine(root,label,"Documents")).FullName;
    string local = Directory.CreateDirectory(Path.Combine(root,label,"Local")).FullName;
    string profile = Directory.CreateDirectory(Path.Combine(docs,"Rockstar Games","GTA IV","Profiles","12345678")).FullName;
    string slot = Path.Combine(profile,"SGTA412");
    File.WriteAllText(slot,"original slot");
    return (docs,local,slot);
}

string workspace = Directory.CreateTempSubdirectory("libertylink-guest-test-").FullName;
var links = new List<string>();
try {
    Check(WindowsGuestSession.DescribeSaveMode(true,false).Contains("snapshot"),"Host backup notice missing.");
    Check(WindowsGuestSession.DescribeSaveMode(false,false).Contains("own local saves") && WindowsGuestSession.DescribeSaveMode(false,false).Contains("not verified"),"Remote join must use local save mode with an honest warning, not throw.");
    Check(WindowsGuestSession.DescribeSaveMode(false,true).Contains("místní savy"),"Czech guest notice missing.");
    var (docs,local,slot) = Profile(workspace,"ready");
    int closureChecks = 0;
    void EnsureClosed() { closureChecks++; }
    Block(()=>WindowsGuestSession.Prepare(docs,local,false,EnsureClosed),"cloud saves");
    Check(closureChecks==0 && !Directory.Exists(Path.Combine(local,"LibertyLink")), "Unknown cloud state caused filesystem work.");
    Block(()=>WindowsGuestSession.Prepare(docs,local,true,()=>throw new IOException("GTA IV is running")),"is running");
    Check(!Directory.Exists(Path.Combine(local,"LibertyLink")),"Game-running refusal created a destination.");

    var draft = WindowsGuestSession.Prepare(docs,local,true,EnsureClosed);
    string draftSlot = Path.Combine(draft.Directory,"Profiles","12345678","SGTA412");
    Check(closureChecks==2 && draft.SlotCount==1 && File.ReadAllText(draftSlot)=="original slot", "Ready copy or final process gate did not verify.");
    Check(File.Exists(Path.Combine(draft.Directory,"manifest.json")),"Ready copy missing manifest.");
    File.WriteAllText(draftSlot,"guest progress");
    Check(File.ReadAllText(slot)=="original slot","Guest writes changed the source.");
    Check(WindowsGuestSession.DescribeSaveMode(false,false).Contains("cloud"),"Guest notice must disclose cloud risk.");

    var (cdocs,clocal,cslot)=Profile(workspace,"interrupted");
    int stages=0;
    Block(()=>WindowsGuestSession.Prepare(cdocs,clocal,true,()=>{
        if(++stages==2)throw new IOException("Interrupted before commit");
    }),"Interrupted before commit");
    string croot=Path.Combine(clocal,"LibertyLink","guest-sessions");
    string pending=Directory.GetDirectories(croot).Single();
    Check(Path.GetFileName(pending).StartsWith(".pending-",StringComparison.Ordinal) &&
          File.Exists(Path.Combine(pending,"manifest.json")) && File.ReadAllText(cslot)=="original slot",
          "An incomplete transaction was published or the source was modified.");
    Block(()=>WindowsGuestSession.Prepare(cdocs,clocal,true,()=>{}),"incomplete guest draft");
    Directory.Move(pending,Path.Combine(workspace,"quarantined-pending"));
    Check(WindowsGuestSession.Prepare(cdocs,clocal,true,()=>{}).SlotCount==1,"Manual quarantine did not allow retry.");

    var (vd,vl,vs) = Profile(workspace,"verification");
    string vr = Path.Combine(vl,"LibertyLink","guest-sessions");
    int verifyCalls = 0;
    Block(()=>WindowsGuestSession.Prepare(vd,vl,true,()=>{
        if (++verifyCalls==2) {
            string badCopy = Path.Combine(Directory.GetDirectories(vr).Single(),"Profiles","12345678","SGTA412");
            File.WriteAllText(badCopy,"changed during preparation");
        }
    }),"did not verify");
    Check(Directory.GetDirectories(vr).All(path=>Path.GetFileName(path).StartsWith(".pending-",StringComparison.Ordinal)) &&
          File.ReadAllText(vs)=="original slot","A damaged draft was marked ready or changed the source.");

    var (bdocs,blocal,bslot)=Profile(workspace,"locked");
    using (var locked=File.Open(bslot,FileMode.Open,FileAccess.ReadWrite,FileShare.None)) {
        try {
            WindowsGuestSession.Prepare(bdocs,blocal,true,()=>{});
            throw new Exception("A locked source was accepted.");
        } catch (IOException) {}
    }
    Check(!Directory.EnumerateDirectories(Path.Combine(blocal,"LibertyLink","guest-sessions")).Any(),
          "Locked source published a draft.");

    if (OperatingSystem.IsWindows()) {
        var (ldocs,llocal,lslot)=Profile(workspace,"linked");
        string target=Directory.CreateDirectory(Path.Combine(workspace,"junction-target")).FullName;
        string link=Path.Combine(llocal,"LibertyLink");
        Junction(link,target); links.Add(link);
        Block(()=>WindowsGuestSession.Prepare(ldocs,llocal,true,()=>{}),"real directories");
        Check(!Directory.EnumerateFileSystemEntries(target).Any(),"A linked destination received writes.");
        string redirected=Path.Combine(workspace,"documents-link");
        Junction(redirected,Path.GetDirectoryName(ldocs)!); links.Add(redirected);
        Block(()=>WindowsGuestSession.Prepare(Path.Combine(redirected,"Documents"),local,true,()=>{}),"real directories");
        Check(File.ReadAllText(lslot)=="original slot","Linked source validation modified a source.");
        Console.WriteLine("Native Windows junctions rejected in both source ancestors and destination.");
    }
    Console.WriteLine("Guest draft verification, process and cloud gating, interrupted draft handling, copy isolation and nonblocking PLAY notice passed.");
} finally {
    foreach (string link in links) Directory.Delete(link);
    Directory.Delete(workspace,true);
}
