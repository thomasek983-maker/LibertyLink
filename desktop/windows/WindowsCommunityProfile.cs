// SPDX-License-Identifier: GPL-3.0-only
using System.Diagnostics;
using System.Buffers.Binary;
using System.Runtime.InteropServices;
using System.Runtime.Versioning;
using System.Security.AccessControl;
using System.Security.Principal;
using System.Text;
using System.Text.RegularExpressions;
using Microsoft.Win32;
using Microsoft.Win32.SafeHandles;

namespace LibertyLink;

// Read-only preflight for an independently disposable, EXISTING Windows account.
// No save drafts, transfers, user creation, registry/cloud modification or launch.
internal static class WindowsCommunityProfile
{
    internal static VerifiedProfileEvidence Inspect(string expectedSid,string protectedStorySid) =>
        VerifiedProfileEvidence.InspectExisting(expectedSid,protectedStorySid);

    internal sealed class VerifiedProfileEvidence
    {
        internal bool PreflightPassed { get; }
        // Static OS checks do NOT prove actual GTA I/O or cloud isolation.
        internal bool CanLaunch => false;
        internal IReadOnlyList<string> Blockers { get; }
        // Local only; never send to service or diagnostic logs.
        internal string? AccountSid { get; }
        internal string? ProfileDirectory { get; }
        internal string? DocumentsDirectory { get; }
        internal string? LocalAppDataDirectory { get; }
        internal string? RoamingAppDataDirectory { get; }
        internal string? ProtectedStoryDirectory { get; }
        private VerifiedProfileEvidence(bool preflightPassed,IEnumerable<string> blockers,
            string? sid=null,string? profile=null,string? docs=null,string? local=null,string? roaming=null,string? protectedStory=null)
        {
            PreflightPassed=preflightPassed;
            Blockers=Array.AsReadOnly(blockers.Concat(new[]{"actual-gta-file-io-witness-missing","actual-cloud-sync-isolation-witness-missing"}).ToArray());
            AccountSid=preflightPassed?sid:null;
            ProfileDirectory=preflightPassed?profile:null;
            DocumentsDirectory=preflightPassed?docs:null;
            LocalAppDataDirectory=preflightPassed?local:null;
            RoamingAppDataDirectory=preflightPassed?roaming:null;
            ProtectedStoryDirectory=preflightPassed?protectedStory:null;
        }
        private static VerifiedProfileEvidence Refuse(string blocker)=>new(false,new[]{blocker});
        internal static VerifiedProfileEvidence InspectExisting(string expectedSid,string protectedStorySid)
        {
            if(!OperatingSystem.IsWindows())return Refuse("windows-runtime-required");
            if(!ValidUserSid(expectedSid)||!ValidUserSid(protectedStorySid)||expectedSid==protectedStorySid)
                return Refuse("distinct-disposable-and-protected-user-sids-required");
            try{return InspectWindows(expectedSid,protectedStorySid);}
            catch(Exception e) when(e is IOException or UnauthorizedAccessException or
                System.ComponentModel.Win32Exception or InvalidOperationException or ArgumentException or
                System.Security.SecurityException or NotSupportedException or IdentityNotMappedException)
            {return Refuse("windows-inspection-failed");}
        }
        [SupportedOSPlatform("windows")]
        private static VerifiedProfileEvidence InspectWindows(string expectedSid,string protectedStorySid)
        {
            // A thread's impersonated token isn't the actual child process token.
            using(var impersonated=WindowsIdentity.GetCurrent(ifImpersonating:true))
                if(impersonated is not null)return Refuse("impersonated-token-refused");
            using var identity=WindowsIdentity.GetCurrent(TokenAccessLevels.Query);
            var active=identity.User;
            if(active is null||active.Value!=expectedSid)return Refuse("not-the-selected-disposable-user");
            var token=identity.AccessToken;
            if(!IsStandardLocalToken(identity,token))return Refuse("standard-local-interactive-token-required");

            string registered=RegisteredProfile(active.Value);
            string protectedRoot=RegisteredProfile(protectedStorySid);
            string profile=TokenProfile(token);
            string known=KnownFolder(new("5E6C858F-0E22-4760-9AFE-EA3317B67173"));
            string docs=KnownFolder(new("FDD39AD0-238F-46AF-ADB4-6C85480369C7"));
            string local=KnownFolder(new("F1B32785-6FBA-4FCF-9D55-7B8E7F157091"));
            string roaming=KnownFolder(new("3EB685DB-65F9-4CF6-A03A-E3EF65729F3D"));
            if(!TryProfileLayout(registered,protectedRoot,profile,known,docs,local,roaming))
                return Refuse("registered-profile-or-known-folder-layout-refused");
            if(!IsFixedNtfsDrive(profile)||!IsFixedNtfsDrive(protectedRoot))
                return Refuse("local-fixed-ntfs-profiles-required");
            // Read only directory metadata and permission probes on the protected
            // root, never its files or directory listing. If the OS denies even
            // metadata, this preflight cannot establish disjoint canonical roots.
            if(!CheckDirectoryTree(protectedRoot,active.Value,false,true))
                return Refuse("protected-profile-canonical-metadata-unavailable");
            if(!ProtectedRootDeniesDataAccess(protectedRoot))
                return Refuse("protected-profile-access-not-denied");
            foreach(string path in new[]{profile,docs,profile+@"\AppData",local,roaming})
                if(!CheckDirectoryTree(path,active.Value,true))
                    return Refuse("profile-ancestor-link-or-non-private-directory");
            foreach(string root in new[]{docs,local,roaming})
                if(!EmptyKnownGameTree(root,active.Value))return Refuse("isolated-gta-directory-not-fresh");
            if(!GameProcessesClosed())return Refuse("close-visible-game-and-cloud-launcher-processes");
            return new(true,Array.Empty<string>(),active.Value,CanonicalDrivePath(profile),
                CanonicalDrivePath(docs),CanonicalDrivePath(local),CanonicalDrivePath(roaming),CanonicalDrivePath(protectedRoot));
        }
    }

    // A real, pinned game process may be inspected after the disposable-account
    // preflight. This is observation only, never a launch authorization.
    [SupportedOSPlatform("windows")]
    internal static bool MatchesObservedProcessToken(VerifiedProfileEvidence preflight,SafeAccessTokenHandle token)
    {
        if(!preflight.PreflightPassed||preflight.AccountSid is null||preflight.ProfileDirectory is null||token.IsInvalid)
            return false;
        using var identity=new WindowsIdentity(token.DangerousGetHandle());
        using var caller=WindowsIdentity.GetCurrent(TokenAccessLevels.Query);
        return identity.User?.Value==preflight.AccountSid&&caller.User?.Value==preflight.AccountSid&&
            IsStandardLocalToken(identity,token)&&TokenInt(token,12)==TokenInt(caller.AccessToken,12)&&
            CanonicalDrivePath(TokenProfile(token)) is string profile&&Equal(profile,preflight.ProfileDirectory);
    }

    // Keep known game-directory aliases in one place for both preflight and
    // the trace reviewer. Other paths still need real full trace review.
    internal static IReadOnlyList<string> KnownGameFolderNames { get; }=Array.AsReadOnly(new[]{"GTA IV","GTAIV"});
    private static readonly Regex UserSid=new(@"^S-1-5-21-(?:[0-9]{1,10}-){3}[0-9]{1,10}$",RegexOptions.CultureInvariant);
    internal static bool ValidUserSid(string? value)=>value is not null&&UserSid.IsMatch(value)&&
        value.Split('-').Skip(4).All(part=>uint.TryParse(part,out uint number)&&number!=0&&
            number.ToString(System.Globalization.CultureInfo.InvariantCulture)==part);
    private static bool Equal(string a,string b)=>a.Equals(b,StringComparison.OrdinalIgnoreCase);
    // Pure Windows path syntax on every test OS. Only real handle checks may
    // establish actual canonicality; no lexical redirection is installed.
    internal static string? CanonicalDrivePath(string? path)
    {
        if(path is null||path.Length<3||path.Length>32760||!char.IsAsciiLetter(path[0])||path[1]!=':'||path[2]!='\\')return null;
        if(path.Length==3)return char.ToUpperInvariant(path[0])+":\\";
        foreach(string part in path[3..].Split('\\')){
            if(part.Length==0||part.Length>255||part=="."||part==".."||part.EndsWith(' ')||part.EndsWith('.')||
                part.Any(c=>c<32||c is ':' or '<' or '>' or '"' or '/' or '|' or '?' or '*' or '~'))return null;
            var stem=part.Split('.')[0].ToUpperInvariant();
            if(stem is "CON" or "PRN" or "AUX" or "NUL" or "CONIN$" or "CONOUT$"||
                Regex.IsMatch(stem,@"^(COM|LPT)[1-9¹²³]$",RegexOptions.CultureInvariant))return null;
        }
        return char.ToUpperInvariant(path[0])+path[1..];
    }
    private static bool Contains(string root,string path)=>Equal(root,path)||
        path.StartsWith(root.EndsWith('\\')?root:root+"\\",StringComparison.OrdinalIgnoreCase);
    internal static bool TryProfileLayout(string registered,string protectedRoot,string tokenProfile,string knownProfile,
        string docs,string local,string roaming)
    {
        var canonical=new[]{registered,protectedRoot,tokenProfile,knownProfile,docs,local,roaming}.Select(CanonicalDrivePath).ToArray();
        if(canonical.Any(p=>p is null))return false;
        string reg=canonical[0]!,story=canonical[1]!,profile=canonical[2]!,known=canonical[3]!;
        return reg.Length>3&&story.Length>3&&Equal(reg,profile)&&Equal(profile,known)&&
            !Contains(story,profile)&&!Contains(profile,story)&&Equal(canonical[4]!,profile+"\\Documents")&&
            Equal(canonical[5]!,profile+"\\AppData\\Local")&&Equal(canonical[6]!,profile+"\\AppData\\Roaming");
    }

    [SupportedOSPlatform("windows")]
    private static bool IsStandardLocalToken(WindowsIdentity identity,SafeAccessTokenHandle token)
    {
        string name=identity.User!.Translate(typeof(NTAccount)).Value;
        int split=name.IndexOf('\\');
        if(split<=0||!Equal(name[..split],Environment.MachineName)||new WindowsPrincipal(identity).IsInRole(WindowsBuiltInRole.Administrator))return false;
        // TokenType(8)=primary, SessionId(12)>0, ElevationType(18)=default
        // (neither split/limited nor full), Elevation(20)=false, AppContainer(29)=false.
        return TokenInt(token,8)==1&&TokenInt(token,12)>0&&TokenInt(token,18)==1&&
            TokenInt(token,20)==0&&TokenInt(token,29)==0&&IntegritySid(token)=="S-1-16-8192"&&
            InteractiveWithoutAdminGroup(token);
    }
    [SupportedOSPlatform("windows")]
    private static IntPtr ReadToken(SafeAccessTokenHandle token,int kind,out int size)
    {
        GetTokenInformation(token,kind,IntPtr.Zero,0,out size);
        if(size<=0||size>1024*1024)throw new IOException("Invalid token information");
        var ptr=Marshal.AllocHGlobal(size);
        if(!GetTokenInformation(token,kind,ptr,size,out int returned)||returned<=0||returned>size){
            Marshal.FreeHGlobal(ptr);throw Win32();
        }
        size=returned;
        return ptr;
    }
    [SupportedOSPlatform("windows")]
    private static int TokenInt(SafeAccessTokenHandle token,int kind)
    {
        IntPtr ptr=ReadToken(token,kind,out int size);
        try{if(size<4)throw new IOException("Invalid token value");return Marshal.ReadInt32(ptr);}
        finally{Marshal.FreeHGlobal(ptr);}
    }
    [SupportedOSPlatform("windows")]
    private static string IntegritySid(SafeAccessTokenHandle token)
    {
        IntPtr ptr=ReadToken(token,25,out int size);
        try{
            if(size<IntPtr.Size+4)throw new IOException("Invalid token integrity");
            return new SecurityIdentifier(Marshal.ReadIntPtr(ptr)).Value;
        }finally{Marshal.FreeHGlobal(ptr);}
    }
    [SupportedOSPlatform("windows")]
    private static bool InteractiveWithoutAdminGroup(SafeAccessTokenHandle token)
    {
        IntPtr ptr=ReadToken(token,2,out int size);
        try{
            if(size<IntPtr.Size)throw new IOException("Invalid token groups");
            int count=Marshal.ReadInt32(ptr),first=IntPtr.Size,stride=2*IntPtr.Size;
            if(count<0||count>4096||first+(long)count*stride>size)throw new IOException("Invalid token group count");
            bool interactive=false;
            for(int i=0;i<count;i++){
                string group=new SecurityIdentifier(Marshal.ReadIntPtr(ptr,first+i*stride)).Value;
                int flags=Marshal.ReadInt32(ptr,first+i*stride+IntPtr.Size);
                if(group=="S-1-5-32-544")return false; // even deny-only administrators
                if(group=="S-1-5-4"&&(flags&0x4)!=0&&(flags&0x10)==0)interactive=true;
            }
            return interactive;
        }finally{Marshal.FreeHGlobal(ptr);}
    }
    [SupportedOSPlatform("windows")]
    private static string RegisteredProfile(string sid)
    {
        using var root=RegistryKey.OpenBaseKey(RegistryHive.LocalMachine,RegistryView.Registry64);
        using var key=root.OpenSubKey(@"SOFTWARE\Microsoft\Windows NT\CurrentVersion\ProfileList\"+sid,writable:false);
        string? value=key?.GetValue("ProfileImagePath",null,RegistryValueOptions.DoNotExpandEnvironmentNames) as string;
        if(value is null)throw new IOException("Profile not registered");
        const string prefix="%SystemDrive%";
        if(value.StartsWith(prefix,StringComparison.OrdinalIgnoreCase)){
            var system=new StringBuilder(32768);
            uint n=GetWindowsDirectory(system,(uint)system.Capacity);
            if(n==0||n>=system.Capacity)throw Win32();
            value=(CanonicalDrivePath(system.ToString())??throw new IOException("Invalid Windows directory"))[..2]+value[prefix.Length..];
        }
        return CanonicalDrivePath(value)??throw new IOException("Nonlocal profile metadata");
    }
    [SupportedOSPlatform("windows")]
    private static string TokenProfile(SafeAccessTokenHandle token)
    {
        uint n=0;GetUserProfileDirectory(token,null,ref n);
        if(n==0||n>32768)throw Win32();
        var result=new StringBuilder((int)n);
        if(!GetUserProfileDirectory(token,result,ref n))throw Win32();
        return result.ToString();
    }
    [SupportedOSPlatform("windows")]
    private static string KnownFolder(Guid folder)
    {
        // No KF_FLAG_CREATE and no environment-based path routing.
        int hr=SHGetKnownFolderPath(ref folder,0,IntPtr.Zero,out IntPtr ptr);
        try{if(hr!=0||ptr==IntPtr.Zero)throw new IOException("Known folder unavailable");return Marshal.PtrToStringUni(ptr)!;}
        finally{if(ptr!=IntPtr.Zero)Marshal.FreeCoTaskMem(ptr);}
    }

    private const uint ReadAttributes=0x80,ReadControl=0x20000,OpenExisting=3,BackupSemantics=0x02000000,
        OpenReparsePoint=0x00200000,DirectoryAttr=0x10,ReparseAttr=0x400;
    [SupportedOSPlatform("windows")]
    private static bool IsFixedNtfsDrive(string path)
    {
        string drive=(CanonicalDrivePath(path)??throw new IOException("Invalid volume path"))[..3];
        var fs=new StringBuilder(32);
        return GetDriveType(drive)==3&&GetVolumeInformation(drive,IntPtr.Zero,0,out _,out _,out uint flags,fs,(uint)fs.Capacity)&&
            (flags&0x8)!=0&&Equal(fs.ToString(),"NTFS");
    }
    [SupportedOSPlatform("windows")]
    internal static bool VerifyDirectoryForFixture(string path,string sid)=>
        CanonicalDrivePath(path)!=null&&IsFixedNtfsDrive(path)&&CheckDirectoryTree(path,sid,true);
    [SupportedOSPlatform("windows")]
    private static bool CheckDirectoryTree(string raw,string sid,bool privateLeaf,bool metadataOnly=false)
    {
        string path=CanonicalDrivePath(raw)??throw new IOException("Invalid local path");
        string current=path[..3];
        var components=path.Length==3?Array.Empty<string>():path[3..].Split('\\');
        for(int i=0;i<=components.Length;i++){
            if(i>0)current+=(current.EndsWith('\\')?"":"\\")+components[i-1];
            bool leaf=i==components.Length;
            using var handle=CreateFile(current,metadataOnly?0:ReadAttributes|(leaf&&privateLeaf?ReadControl:0),7,
                IntPtr.Zero,OpenExisting,BackupSemantics|OpenReparsePoint,IntPtr.Zero);
            if(!MatchesDirectoryHandle(handle,current,sid,leaf&&privateLeaf))return false;
        }
        return true;
    }
    [SupportedOSPlatform("windows")]
    private static bool MatchesDirectoryHandle(SafeFileHandle handle,string expected,string sid,bool requirePrivate)
    {
        if(handle.IsInvalid||!GetFileInformationByHandle(handle,out var info))return false;
        if((info.Attributes&(DirectoryAttr|ReparseAttr))!=DirectoryAttr)return false;
        var finalPath=new StringBuilder(32768);
        uint len=GetFinalPathNameByHandle(handle,finalPath,(uint)finalPath.Capacity,0);
        if(len==0||len>=finalPath.Capacity)return false;
        string final=finalPath.ToString();
        if(!final.StartsWith(@"\\?\",StringComparison.Ordinal)||CanonicalDrivePath(final[4..]) is not string canonical||
            !Equal(canonical,expected))return false;
        return !requirePrivate||PrivateAcl(handle,sid);
    }
    [SupportedOSPlatform("windows")]
    private static bool ProtectedRootDeniesDataAccess(string path)
    {
        // OPEN_EXISTING: only permission probes, never enumerate/write/read.
        // Include child deletion and permission/owner changes; denying list
        // and add-file alone is not a proof that the root cannot be mutated.
        foreach(uint mask in new uint[]{0x1,0x2,0x4,0x8,0x10,0x40,0x100,0x10000,0x40000,0x80000}){
            using var handle=CreateFile(path,mask,7,IntPtr.Zero,OpenExisting,BackupSemantics|OpenReparsePoint,IntPtr.Zero);
            int error=Marshal.GetLastWin32Error();
            if(!handle.IsInvalid||error!=5)return false; // no path/sharing failure as proof
        }
        return true;
    }
    [SupportedOSPlatform("windows")]
    private static bool PrivateAcl(SafeFileHandle handle,string sid)
    {
        const uint ownerAndDacl=0x1|0x4;
        uint error=GetSecurityInfo(handle,1,ownerAndDacl,out _,out _,out _,out _,out IntPtr security);
        if(error!=0||security==IntPtr.Zero)return false;
        try{
            if(!ConvertSecurityDescriptorToStringSecurityDescriptor(security,1,ownerAndDacl,out IntPtr text,out _))return false;
            try{return PrivateAclDecision(new RawSecurityDescriptor(Marshal.PtrToStringUni(text)??""),sid);}
            finally{LocalFree(text);}
        }finally{LocalFree(security);}
    }
    [SupportedOSPlatform("windows")]
    internal static bool PrivateAclDecision(RawSecurityDescriptor descriptor,string sid)
    {
        bool trusted(string? x)=>x==sid||x=="S-1-5-18"||x=="S-1-5-32-544";
        if(!trusted(descriptor.Owner?.Value)||(descriptor.ControlFlags&ControlFlags.DiscretionaryAclPresent)==0||
            descriptor.DiscretionaryAcl is not RawAcl acl)return false;
        const uint needed=0x000201a7,genericAll=0x10000000;
        bool userAllow=false;
        foreach(GenericAce raw in acl){
            if(raw is not CommonAce ace||ace.IsCallback)return false;
            string owner=ace.SecurityIdentifier.Value;
            bool inheritOnly=(ace.AceFlags&AceFlags.InheritOnly)!=0;
            uint mask=unchecked((uint)ace.AccessMask);
            if(ace.AceQualifier==AceQualifier.AccessAllowed){
                if(!trusted(owner)&&!(owner=="S-1-3-0"&&inheritOnly))return false;
                if(owner==sid&&!inheritOnly&&((mask&needed)==needed||(mask&genericAll)!=0))userAllow=true;
            }else if(ace.AceQualifier==AceQualifier.AccessDenied){
                // Fail closed on any deny ACE. It could apply via an enabled or
                // deny-only group, or be inherited by a future game-save child.
                // An explicit user allow is not proof of effective access.
                if(mask!=0)return false;
            }else return false;
        }
        return userAllow;
    }
    internal enum DirectoryObservation { Missing, PrivateDirectory, Empty, NonEmpty, Refused }
    // This predicate is testable using disposable directory fixtures, but
    // cannot itself construct VerifiedProfileEvidence. Production supplies a
    // verified, pinned-handle observer; no file contents are opened.
    internal static bool KnownGameTreesAreFresh(string root,Func<string,bool,DirectoryObservation> observe)
    {
        string rockstar=Path.Combine(root,"Rockstar Games");
        var parent=observe(rockstar,false);
        if(parent==DirectoryObservation.Missing)return true;
        if(parent!=DirectoryObservation.PrivateDirectory)return false;
        foreach(string folder in KnownGameFolderNames){
            var game=observe(Path.Combine(rockstar,folder),true);
            if(game is not (DirectoryObservation.Missing or DirectoryObservation.Empty))return false;
        }
        return true;
    }

    internal enum DirectoryPage { DotEntriesOnly, ContainsEntries, Invalid }
    // FILE_FULL_DIR_INFO has a 68-byte fixed prefix and a counted UTF-16
    // filename. Only distinguish "." and ".." from any actual entry; never
    // expose the names (including save names) to diagnostics.
    internal static DirectoryPage ReviewDirectoryPage(ReadOnlySpan<byte> page)
    {
        const int prefix=68,maxNameBytes=510;
        int offset=0;
        while(true){
            if(offset<0||offset>page.Length-prefix)return DirectoryPage.Invalid;
            var row=page[offset..];
            uint next=BinaryPrimitives.ReadUInt32LittleEndian(row);
            uint bytes=BinaryPrimitives.ReadUInt32LittleEndian(row[60..]);
            if(bytes==0||bytes>maxNameBytes||(bytes&1)!=0||bytes>row.Length-prefix)return DirectoryPage.Invalid;
            if(next!=0&&(next%8!=0||next<prefix+bytes||next>row.Length-prefix))return DirectoryPage.Invalid;
            var name=row.Slice(prefix,(int)bytes);
            bool dot=name.Length==2&&name[0]==46&&name[1]==0;
            bool dotdot=name.Length==4&&name[0]==46&&name[1]==0&&name[2]==46&&name[3]==0;
            if(!dot&&!dotdot)return DirectoryPage.ContainsEntries;
            if(next==0)return DirectoryPage.DotEntriesOnly;
            offset+=(int)next;
        }
    }
    [SupportedOSPlatform("windows")]
    private static DirectoryObservation ObserveKnownDirectory(string raw,string sid,bool requireEmpty)
    {
        string? path=CanonicalDrivePath(raw);
        if(path is null)return DirectoryObservation.Refused;
        // Open the final directory without following a reparse point, then
        // validate its actual final path and private ACL on that exact handle.
        // FILE_LIST_DIRECTORY is requested only for a selected game dir.
        using var handle=CreateFile(path,ReadAttributes|ReadControl|(requireEmpty?1u:0u),1,
            IntPtr.Zero,OpenExisting,BackupSemantics|OpenReparsePoint,IntPtr.Zero);
        if(handle.IsInvalid){
            int error=Marshal.GetLastWin32Error();
            return error is 2 or 3?DirectoryObservation.Missing:DirectoryObservation.Refused;
        }
        if(!MatchesDirectoryHandle(handle,path,sid,true))return DirectoryObservation.Refused;
        if(!requireEmpty)return DirectoryObservation.PrivateDirectory;
        // Query the already checked directory, not an independently reopened
        // path that might now resolve through a substituted junction.
        var page=new byte[32768];
        for(int attempt=0;attempt<4;attempt++){
            Array.Clear(page);
            if(!GetFileInformationByHandleEx(handle,14,page,(uint)page.Length))
                return Marshal.GetLastWin32Error()==18?DirectoryObservation.Empty:DirectoryObservation.Refused;
            switch(ReviewDirectoryPage(page)){
                case DirectoryPage.ContainsEntries:return DirectoryObservation.NonEmpty;
                case DirectoryPage.Invalid:return DirectoryObservation.Refused;
                case DirectoryPage.DotEntriesOnly:break;
            }
        }
        return DirectoryObservation.Refused;
    }
    [SupportedOSPlatform("windows")]
    private static bool EmptyKnownGameTree(string root,string sid)=>
        KnownGameTreesAreFresh(root,(path,empty)=>ObserveKnownDirectory(path,sid,empty));
    [SupportedOSPlatform("windows")]
    internal static bool VerifyKnownGameTreesForFixture(string root,string sid)=>
        VerifyDirectoryForFixture(root,sid)&&EmptyKnownGameTree(root,sid);

    private static bool GameProcessesClosed()
    {
        foreach(string name in new[]{"GTAIV","PlayGTAIV","Launcher","LauncherPatcher","RockstarGamesLauncher",
            "RockstarService","SocialClubHelper","steam","steamwebhelper"}){
            var processes=Process.GetProcessesByName(name);
            foreach(var process in processes)process.Dispose();
            if(processes.Length!=0)return false; // do not terminate
        }
        return true;
    }
    private static System.ComponentModel.Win32Exception Win32()=>new(Marshal.GetLastWin32Error());
    [StructLayout(LayoutKind.Sequential)]private struct FileInformation {
        internal uint Attributes;
        internal System.Runtime.InteropServices.ComTypes.FILETIME Creation,Access,Write;
        internal uint VolumeSerial,SizeHigh,SizeLow,Links,IndexHigh,IndexLow;
    }
    [DllImport("advapi32.dll",SetLastError=true)][return:MarshalAs(UnmanagedType.Bool)]
    private static extern bool GetTokenInformation(SafeAccessTokenHandle token,int kind,IntPtr information,int bytes,out int returned);
    [DllImport("userenv.dll",EntryPoint="GetUserProfileDirectoryW",CharSet=CharSet.Unicode,SetLastError=true)][return:MarshalAs(UnmanagedType.Bool)]
    private static extern bool GetUserProfileDirectory(SafeAccessTokenHandle token,StringBuilder? profile,ref uint size);
    [DllImport("shell32.dll")]private static extern int SHGetKnownFolderPath(ref Guid folder,uint flags,IntPtr token,out IntPtr path);
    [DllImport("kernel32.dll",EntryPoint="GetWindowsDirectoryW",CharSet=CharSet.Unicode,SetLastError=true)]
    private static extern uint GetWindowsDirectory(StringBuilder path,uint size);
    [DllImport("kernel32.dll",EntryPoint="GetDriveTypeW",CharSet=CharSet.Unicode)]private static extern uint GetDriveType(string root);
    [DllImport("kernel32.dll",EntryPoint="GetVolumeInformationW",CharSet=CharSet.Unicode,SetLastError=true)][return:MarshalAs(UnmanagedType.Bool)]
    private static extern bool GetVolumeInformation(string root,IntPtr volume,uint volumeSize,out uint serial,out uint maxComponent,out uint flags,
        StringBuilder filesystem,uint filesystemSize);
    [DllImport("kernel32.dll",EntryPoint="CreateFileW",CharSet=CharSet.Unicode,SetLastError=true)]
    private static extern SafeFileHandle CreateFile(string path,uint access,uint sharing,IntPtr security,uint disposition,uint flags,IntPtr template);
    [DllImport("kernel32.dll",SetLastError=true)][return:MarshalAs(UnmanagedType.Bool)]
    private static extern bool GetFileInformationByHandle(SafeFileHandle handle,out FileInformation info);
    [DllImport("kernel32.dll",SetLastError=true)][return:MarshalAs(UnmanagedType.Bool)]
    private static extern bool GetFileInformationByHandleEx(SafeFileHandle handle,int informationClass,[Out] byte[] information,uint bytes);
    [DllImport("kernel32.dll",EntryPoint="GetFinalPathNameByHandleW",CharSet=CharSet.Unicode,SetLastError=true)]
    private static extern uint GetFinalPathNameByHandle(SafeFileHandle handle,StringBuilder path,uint size,uint flags);
    [DllImport("advapi32.dll")]private static extern uint GetSecurityInfo(SafeFileHandle handle,uint objectType,uint securityInfo,
        out IntPtr owner,out IntPtr group,out IntPtr dacl,out IntPtr sacl,out IntPtr descriptor);
    [DllImport("advapi32.dll",EntryPoint="ConvertSecurityDescriptorToStringSecurityDescriptorW",CharSet=CharSet.Unicode,SetLastError=true)]
    [return:MarshalAs(UnmanagedType.Bool)]
    private static extern bool ConvertSecurityDescriptorToStringSecurityDescriptor(IntPtr descriptor,uint revision,uint information,out IntPtr text,out uint length);
    [DllImport("kernel32.dll")]private static extern IntPtr LocalFree(IntPtr memory);
}
