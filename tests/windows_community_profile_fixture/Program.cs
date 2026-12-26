// SPDX-License-Identifier: GPL-3.0-only
using System.Diagnostics;
using System.Security.AccessControl;
using System.Security.Principal;
using System.Text;
using System.Text.Json;
using LibertyLink;

const string disposable="S-1-5-21-1-2-3-1001",protectedSid="S-1-5-21-1-2-3-1002";
static void Check(bool success,string label){if(!success)throw new InvalidOperationException(label);}
if(args.Length!=0){
    if(args.Length!=3||args[0]!="--inspect"){
        Console.Error.WriteLine("Usage: fixture --inspect <disposable-local-user-SID> <protected-story-user-SID>");
        return 2;
    }
    // Never print SIDs, actual filesystem paths, account tokens or save details.
    var result=WindowsCommunityProfile.Inspect(args[1],args[2]);
    Console.WriteLine(JsonSerializer.Serialize(new{preflightPassed=result.PreflightPassed,
        gameLaunchAuthorized=result.CanLaunch,blockers=result.Blockers}));
    // Even a positive read-only preflight cannot authorize a game launch.
    return result.PreflightPassed?3:2;
}
Check(WindowsCommunityProfile.ValidUserSid(disposable),"valid fixture SID");
Check(!WindowsCommunityProfile.ValidUserSid("S-1-5-18"),"service account rejected");
Check(!WindowsCommunityProfile.ValidUserSid("S-1-5-32-544"),"group SID rejected");
Check(!WindowsCommunityProfile.ValidUserSid("S-1-5-21-01-2-3-1001"),"alias SID rejected");
Check(!WindowsCommunityProfile.ValidUserSid("S-1-5-21-9999999999-2-3-1001"),"out of range SID rejected");
Check(WindowsCommunityProfile.CanonicalDrivePath(@"c:\Users\Community")==@"C:\Users\Community","canonical drive");
foreach(var bad in new[]{@"\\server\Users",@"\\?\C:\Users\Community",@"\\.\C:\Users\Community",
    @"C:Users\Community",@"C:/Users/Community",@"C:\Users\..\Story",@"C:\Users\.\Community",
    @"C:\Users\\Community",@"C:\Users\Community.",@"C:\Users\Community ",@"C:\Users\CON",
    @"C:\Users\COM1",@"C:\Users\LPT²",@"C:\Users\COMMUN~1",@"C:\Users\Community:secret",
    @"C:\Users\Community\", "C:\\Users\\a\0b","/tmp/user"})
    Check(WindowsCommunityProfile.CanonicalDrivePath(bad)==null,"reject malformed/alias path "+bad.Replace("\0","NUL"));
const string root=@"C:\Users\Community",story=@"C:\Users\Story",docs=root+@"\Documents",
    local=root+@"\AppData\Local",roam=root+@"\AppData\Roaming";
bool Layout(string registered=root,string protectedRoot=story,string profile=root,string known=root,
    string documents=docs,string localApp=local,string roaming=roam)=>
    WindowsCommunityProfile.TryProfileLayout(registered,protectedRoot,profile,known,documents,localApp,roaming);
Check(Layout(),"disjoint separate profile");
Check(Layout(registered:@"c:\users\community"),"case-insensitive canonical comparison");
Check(Layout(protectedRoot:@"C:\Users\Community-old"),"component boundary");
Check(!Layout(protectedRoot:root),"same protected profile rejected");
Check(!Layout(protectedRoot:root+@"\nested"),"protected root nested in disposable rejected");
Check(!Layout(protectedRoot:@"C:\Users"),"disposable nested in protected root rejected");
Check(!Layout(protectedRoot:@"C:\"),"volume-root protected path rejected");
Check(!Layout(registered:story),"token and registered profile mismatch");
Check(!Layout(known:story),"known profile mismatch");
Check(!Layout(documents:story+@"\Documents"),"redirected Documents rejected");
Check(!Layout(documents:root+@"\OneDrive\Documents"),"cloud-redirection path rejected");
Check(!Layout(documents:root+@"\other"),"nonstandard Documents rejected");
Check(!Layout(localApp:@"D:\Shared"),"outside LocalAppData rejected");
Check(!Layout(roaming:local),"overlapping AppData rejected");
var refusal=WindowsCommunityProfile.Inspect(disposable,disposable);
Check(!refusal.PreflightPassed&&!refusal.CanLaunch,"same user/no runtime fails closed");
Check(refusal.AccountSid is null&&refusal.ProfileDirectory is null&&refusal.DocumentsDirectory is null,"no local identity/path on refusal");
Check(refusal.Blockers.Contains("actual-gta-file-io-witness-missing")&&refusal.Blockers.Contains("actual-cloud-sync-isolation-witness-missing"),
    "runtime blockers are never bypassed");
if(OperatingSystem.IsWindows()){
    bool Acl(string sddl)=>WindowsCommunityProfile.PrivateAclDecision(new RawSecurityDescriptor(sddl),disposable);
    Check(Acl($"O:{disposable}D:(A;;FA;;;{disposable})(A;;FA;;;SY)(A;;FA;;;BA)"),"private ACL");
    Check(Acl($"O:SYD:(A;;FA;;;{disposable})(A;OICIIO;FA;;;CO)(A;;FA;;;SY)(A;;FA;;;BA)"),"safe creator-owner inheritance");
    Check(!Acl($"O:{disposable}D:(A;;FA;;;{disposable})(A;;FR;;;BU)"),"other group read access denied");
    Check(!Acl($"O:{disposable}D:(A;;FA;;;{disposable})(A;;FW;;;{protectedSid})"),"protected account write access denied");
    Check(!Acl($"O:{protectedSid}D:(A;;FA;;;{disposable})"),"untrusted owner denied");
    Check(!Acl($"O:{disposable}D:(D;;FW;;;{disposable})(A;;FA;;;{disposable})"),"deny to current user rejected");
    Check(!Acl($"O:{disposable}D:(D;;FW;;;BU)(A;;FA;;;{disposable})"),"group deny cannot be masked by user allow");
    Check(!Acl($"O:{disposable}D:(A;;FA;;;{disposable})(D;ID;FR;;;AU)"),"inherited group deny rejected");
    Check(!Acl($"O:{disposable}D:(D;OICIIO;FW;;;BU)(A;;FA;;;{disposable})"),"future child group deny rejected");
    Check(!Acl($"O:{disposable}D:(D;;GW;;;WD)(A;;FA;;;{disposable})"),"generic write deny rejected");
    Check(!Acl($"O:{disposable}D:(A;;FA;;;SY)(A;;FA;;;BA)"),"current user not granted private directory");
    using var current=WindowsIdentity.GetCurrent();
    string? actualSid=current.User?.Value;
    if(actualSid is not null&&WindowsCommunityProfile.ValidUserSid(actualSid)&&actualSid!=disposable){
        // Wrong expected SID exits before profile registry/filesystem access.
        var mismatch=WindowsCommunityProfile.Inspect(disposable,protectedSid);
        Check(!mismatch.PreflightPassed&&!mismatch.CanLaunch&&mismatch.Blockers.Contains("not-the-selected-disposable-user"),"actual token mismatch");
    }
    // Actual Windows ACLs and junctions in a new TEMP fixture only.
    string temp=Directory.CreateTempSubdirectory("ll-community-profile-").FullName,link=Path.Combine(temp,"link");
    try{
        var sid=current.User??throw new InvalidOperationException("Current fixture user unavailable");
        void SetFixtureAcl(string path,bool broadAccess){
            var security=new DirectorySecurity();
            security.SetOwner(sid);
            security.SetAccessRuleProtection(true,false);
            foreach(var owner in new[]{sid,new SecurityIdentifier(WellKnownSidType.LocalSystemSid,null),
                new SecurityIdentifier(WellKnownSidType.BuiltinAdministratorsSid,null)})
                security.AddAccessRule(new FileSystemAccessRule(owner,FileSystemRights.FullControl,
                    InheritanceFlags.ContainerInherit|InheritanceFlags.ObjectInherit,PropagationFlags.None,AccessControlType.Allow));
            if(broadAccess)security.AddAccessRule(new FileSystemAccessRule(
                new SecurityIdentifier(WellKnownSidType.AuthenticatedUserSid,null),FileSystemRights.Read,
                InheritanceFlags.ContainerInherit|InheritanceFlags.ObjectInherit,PropagationFlags.None,AccessControlType.Allow));
            new DirectoryInfo(path).SetAccessControl(security);
        }
        string good=Directory.CreateDirectory(Path.Combine(temp,"private")).FullName;
        SetFixtureAcl(good,broadAccess:false);
        string child=Directory.CreateDirectory(Path.Combine(good,"child")).FullName;
        Check(WindowsCommunityProfile.VerifyDirectoryForFixture(good,sid.Value),"actual private directory handle/ACL");
        Check(WindowsCommunityProfile.VerifyDirectoryForFixture(child,sid.Value),"actual inherited private ACL");
        string broad=Directory.CreateDirectory(Path.Combine(temp,"broad")).FullName;
        SetFixtureAcl(broad,broadAccess:true);
        Check(!WindowsCommunityProfile.VerifyDirectoryForFixture(broad,sid.Value),"actual non-private ACL rejected");
        string Quote(string value)=>"'"+value.Replace("'","''")+"'";
        string command="$ErrorActionPreference='Stop'; New-Item -ItemType Junction -Path "+
            Quote(link)+" -Target "+Quote(good)+" | Out-Null";
        var start=new ProcessStartInfo("powershell.exe"){UseShellExecute=false,CreateNoWindow=true};
        foreach(string arg in new[]{"-NoProfile","-NonInteractive","-EncodedCommand",Convert.ToBase64String(Encoding.Unicode.GetBytes(command))})
            start.ArgumentList.Add(arg);
        using var process=Process.Start(start)??throw new Exception("Junction fixture unavailable");
        if(!process.WaitForExit(15000)){process.Kill(entireProcessTree:true);throw new IOException("Junction fixture timeout");}
        Check(process.ExitCode==0,"actual junction created in fixture");
        Check(!WindowsCommunityProfile.VerifyDirectoryForFixture(link,sid.Value),"direct junction refused");
        Check(!WindowsCommunityProfile.VerifyDirectoryForFixture(Path.Combine(link,"child"),sid.Value),"ancestor junction refused");
    }finally{
        if(Directory.Exists(link))Directory.Delete(link);
        Directory.Delete(temp,true);
    }
    Console.WriteLine("Windows ACL/token refusal and native synthetic path fixtures passed (no game or save access).");
}else Console.WriteLine("Windows-only ACL/token fixtures not executed on this OS.");
Console.WriteLine("Windows Community profile policy fixtures passed; launch remains blocked.");
return 0;
