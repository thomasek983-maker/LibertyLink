// SPDX-License-Identifier: GPL-3.0-only
using System.Diagnostics;
using System.Globalization;
using System.Runtime.InteropServices;
using System.Runtime.Versioning;
using System.Text;
using System.Text.Json;
using Microsoft.Win32.SafeHandles;
using Microsoft.VisualBasic.FileIO;
using LibertyLink;

// A private, human-supervised baseline from the official game. Never starts,
// modifies, debugs, injects or connects GTA; never authorizes Community.
internal static class Acceptance
{
    static int Main(string[] args)
    {
        if(args.SequenceEqual(new[]{"--self-test"})){
            int result=TraceReview.SelfTest();
            if(result==0&&OperatingSystem.IsWindows())TraceHandleSelfTest();
            return result;
        }
        if(args.Length!=4||args[0]!="--observe"){
            Console.Error.WriteLine("Usage: --observe <disposable-local-user-SID> <protected-story-user-SID> <clean-game-folder>");
            return 2;
        }
        if(!OperatingSystem.IsWindows()){Console.WriteLine("windows-runtime-required");return 2;}
        try{return Observe(args[1],args[2],args[3]);}
        catch(Exception ex) when(ex is IOException or UnauthorizedAccessException or InvalidOperationException or
            ArgumentException or System.ComponentModel.Win32Exception or System.Security.SecurityException or NotSupportedException or MalformedLineException)
        {
            // Never disclose user paths, SIDs, save contents, or trace rows.
            Console.WriteLine("Acceptance witness unavailable. Verify local account, clean install, PID and trace; no gameplay enabled.");
            return 2;
        }
    }

    [SupportedOSPlatform("windows")]
    static int Observe(string sid,string storySid,string selectedFolder)
    {
        var pre=WindowsCommunityProfile.Inspect(sid,storySid);
        Console.WriteLine(JsonSerializer.Serialize(new{preflightPassed=pre.PreflightPassed,
            gameLaunchAuthorized=false,blockers=pre.Blockers}));
        if(!pre.PreflightPassed||pre.ProfileDirectory is null||pre.DocumentsDirectory is null||
           pre.LocalAppDataDirectory is null||pre.RoamingAppDataDirectory is null||pre.ProtectedStoryDirectory is null)return 2;
        if(WindowsCommunityProfile.CanonicalDrivePath(selectedFolder) is null)throw new IOException("Explicit local game folder required");
        string folder=GameInstall.Normalize(selectedFolder);
        string exe=Path.Combine(folder,"GTAIV.exe");
        RequireUnlinked(exe,false);
        // Baseline must be an unmodified official game; no ASI loader or
        // existing LibertyLink payload in this selected folder.
        foreach(string name in new[]{"dinput8.dll","ScriptHook.dll","plugins/iv-coop.asi","plugins/libertylink-install.json",
            "plugins/llmp-native-host.txt"})
            if(File.Exists(Path.Combine(folder,name))||Directory.Exists(Path.Combine(folder,name)))
                throw new IOException("Clean baseline required");
        string hash=GameInstall.Check(folder);
        DateTime before=DateTime.UtcNow;
        Console.WriteLine("Preflight passed. Confirm Steam/Rockstar cloud saves are OFF in this disposable account. Start a fresh trace, then manually launch the legitimate unmodified game. Do not copy or open campaign saves.");
        Console.WriteLine("While GTAIV.exe is running, enter its PID from Task Manager Details (blank cancels):");
        string? value=Console.ReadLine();
        if(!uint.TryParse(value,NumberStyles.None,CultureInfo.InvariantCulture,out uint pid)||pid==0)return 2;
        using var process=ObservedProcess.Pin(pid,exe,before,pre);
        Console.WriteLine("Observed exact GTAIV.exe PID: "+pid.ToString(CultureInfo.InvariantCulture)+". Keep this tool open; create a disposable in-game save and then close GTA normally. No gameplay connection is attempted.");
        using var interrupted=new CancellationTokenSource();
        ConsoleCancelEventHandler handler=(_,e)=>{e.Cancel=true;interrupted.Cancel();};
        Console.CancelKeyPress+=handler;
        DateTime end;
        try{
            end=process.WaitForExit(TimeSpan.FromMinutes(15),interrupted.Token);
        }finally{Console.CancelKeyPress-=handler;}
        RequireUnlinked(exe,false);
        if(GameInstall.Check(folder)!=hash)throw new IOException("Game changed during witness");
        Console.WriteLine("Stop capture and export all filtered events for this exact GTA PID as a Process Monitor CSV into the disposable profile; enter its full path (blank cancels):");
        string? csv=Console.ReadLine();
        if(string.IsNullOrWhiteSpace(csv))return 2;
        string tracePath=WindowsCommunityProfile.CanonicalDrivePath(csv)??throw new IOException("Invalid trace path");
        if(!TraceReview.Within(pre.ProfileDirectory,tracePath)||
            !Path.GetExtension(tracePath).Equals(".csv",StringComparison.OrdinalIgnoreCase))
            throw new IOException("Trace must remain a CSV file in the disposable profile");
        using var trace=OpenTraceFile(tracePath);
        if(trace.Length==0||trace.Length>TraceReview.MaxBytes)throw new IOException("Trace size out of bounds");
        using var reader=new StreamReader(trace,new UTF8Encoding(false,true),detectEncodingFromByteOrderMarks:true,bufferSize:4096,leaveOpen:true);
        var result=TraceReview.Read(reader,pid,process.CreatedUtc.ToLocalTime().TimeOfDay,end.ToLocalTime().TimeOfDay,
            pre.DocumentsDirectory,pre.LocalAppDataDirectory,pre.RoamingAppDataDirectory,pre.ProtectedStoryDirectory);
        RequireOpenedTracePath(trace.SafeFileHandle,tracePath); // recheck before any positive report
        Console.WriteLine(JsonSerializer.Serialize(new{actualProcessObserved=true,observedGamePathExeSha256=hash,
            traceReview=result,gameLaunchAuthorized=false,
            remainingGates=new[]{"complete-uncropped-io-trace-review","cloud-save-isolation-witness","account-local-launcher-owned-child-pid",
                "actual-native-CIP2-pipe-peer","exact-engine-entity-ownership-and-cleanup","private-two-platform-runtime-gameplay"}}));
        // Even positive observations never set CanLaunch=true.
        return result.LooksConsistent?3:2;
    }

    [SupportedOSPlatform("windows")]
    static void RequireUnlinked(string path,bool directory)
    {
        string canonical=WindowsCommunityProfile.CanonicalDrivePath(path)??throw new IOException("Invalid local path");
        for(string? p=canonical;p is not null;p=Path.GetDirectoryName(p))
        {
            FileAttributes attr=File.GetAttributes(p);
            if((attr&FileAttributes.ReparsePoint)!=0||((attr&FileAttributes.Directory)!=0)!=(p!=canonical||directory))
                throw new IOException("Redirected or invalid path");
        }
    }

    [SupportedOSPlatform("windows")]
    static FileStream OpenTraceFile(string path)
    {
        if(!Path.GetExtension(path).Equals(".csv",StringComparison.OrdinalIgnoreCase))
            throw new IOException("Explicit CSV required");
        RequireUnlinked(path,false);
        // OPEN_EXISTING, read-only, FILE_SHARE_READ, OPEN_REPARSE_POINT.
        // Never follow an unverified final symlink; check the exact opened
        // handle before reading any bytes, including NTFS hardlink aliases.
        var handle=CreateFile(path,0x80000000,1,IntPtr.Zero,3,0x00200000,IntPtr.Zero);
        try{
            RequireOpenedTracePath(handle,path);
            return new FileStream(handle,FileAccess.Read);
        }catch{handle.Dispose();throw;}
    }
    [SupportedOSPlatform("windows")]
    static void RequireOpenedTracePath(SafeFileHandle handle,string path)
    {
        if(handle.IsInvalid||GetFileType(handle)!=1||!GetFileInformationByHandle(handle,out var info)||
            (info.Attributes&(0x10u|0x40u|0x400u))!=0||info.Links!=1)
            throw new IOException("Trace must be one ordinary, nonlinked local file");
        var actual=new StringBuilder(32768);
        uint count=GetFinalPathNameByHandle(handle,actual,(uint)actual.Capacity,0);
        const string prefix=@"\\?\";
        if(count==0||count>=actual.Capacity||!actual.ToString().StartsWith(prefix,StringComparison.Ordinal)||
           !string.Equals(WindowsCommunityProfile.CanonicalDrivePath(actual.ToString()[prefix.Length..]),
               path,StringComparison.OrdinalIgnoreCase))
            throw new IOException("Trace resolved to a different file");
    }
    [SupportedOSPlatform("windows")]
    static void TraceHandleSelfTest()
    {
        string temp=Directory.CreateTempSubdirectory("ll-trace-handle-").FullName;
        string file=Path.Combine(temp,"trace.csv"),alias=Path.Combine(temp,"alias.csv");
        try{
            File.WriteAllText(file,"synthetic fixture");
            using(var trace=OpenTraceFile(file)){if(trace.ReadByte()!='s')throw new IOException("Trace fixture read");}
            if(!CreateHardLink(alias,file,IntPtr.Zero))throw new IOException("Hardlink fixture unavailable");
            foreach(string path in new[]{file,alias}){
                bool refused=false;
                try{using var rejected=OpenTraceFile(path);}
                catch(IOException){refused=true;}
                if(!refused)throw new InvalidOperationException("Hardlink trace was accepted");
            }
            File.Delete(alias);
            using(var trace=OpenTraceFile(file)){if(trace.ReadByte()!='s')throw new IOException("Single-link trace fixture read");}
            Console.WriteLine("Windows disposable trace-handle and NTFS hardlink fixture passed.");
        }finally{Directory.Delete(temp,true);}
    }
    [StructLayout(LayoutKind.Sequential)] struct FileInformation {
        internal uint Attributes;
        internal System.Runtime.InteropServices.ComTypes.FILETIME Creation,Access,Write;
        internal uint VolumeSerial,SizeHigh,SizeLow,Links,IndexHigh,IndexLow;
    }
    [DllImport("kernel32.dll",EntryPoint="CreateFileW",CharSet=CharSet.Unicode,SetLastError=true)]
    static extern SafeFileHandle CreateFile(string path,uint access,uint share,IntPtr security,uint disposition,uint flags,IntPtr template);
    [DllImport("kernel32.dll",SetLastError=true)] static extern uint GetFileType(SafeFileHandle file);
    [DllImport("kernel32.dll",SetLastError=true)][return:MarshalAs(UnmanagedType.Bool)]
    static extern bool GetFileInformationByHandle(SafeFileHandle file,out FileInformation information);
    [DllImport("kernel32.dll",EntryPoint="CreateHardLinkW",CharSet=CharSet.Unicode,SetLastError=true)][return:MarshalAs(UnmanagedType.Bool)]
    static extern bool CreateHardLink(string newFile,string existingFile,IntPtr security);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)]
    static extern uint GetFinalPathNameByHandle(SafeFileHandle file,StringBuilder path,uint chars,uint flags);

    // Pin the OS process object, not just its recyclable PID. Open only
    // QUERY_LIMITED_INFORMATION + SYNCHRONIZE; no injection/debug/write rights.
    [SupportedOSPlatform("windows")]
    sealed class ObservedProcess : IDisposable
    {
        readonly SafeProcessHandle handle;
        internal DateTime CreatedUtc { get; }
        ObservedProcess(SafeProcessHandle handle,DateTime created){this.handle=handle;CreatedUtc=created;}
        internal static ObservedProcess Pin(uint pid,string image,DateTime after,
            WindowsCommunityProfile.VerifiedProfileEvidence preflight)
        {
            var h=OpenProcess(0x00101000,false,pid);
            try{
                if(h.IsInvalid||WaitForSingleObject(h,0)!=258)throw new IOException("Process unavailable");
                var path=new StringBuilder(32768);uint size=(uint)path.Capacity;
                if(!QueryFullProcessImageName(h,0,path,ref size)||
                    !string.Equals(WindowsCommunityProfile.CanonicalDrivePath(path.ToString()),image,StringComparison.OrdinalIgnoreCase))
                    throw new IOException("Image mismatch");
                if(!GetProcessTimes(h,out long created,out _,out _,out _))throw new IOException("Process time unavailable");
                DateTime createdUtc=DateTime.FromFileTimeUtc(created);
                if(createdUtc<after||createdUtc>DateTime.UtcNow)throw new IOException("Preexisting process");
                if(!OpenProcessToken(h,8,out SafeAccessTokenHandle token))throw new IOException("Token unavailable");
                using(token){
                    if(!WindowsCommunityProfile.MatchesObservedProcessToken(preflight,token))
                        throw new IOException("Token or session mismatch");
                }
                if(WaitForSingleObject(h,0)!=258)throw new IOException("Process exited");
                return new(h,createdUtc);
            }catch{h.Dispose();throw;}
        }
        internal DateTime WaitForExit(TimeSpan limit,CancellationToken cancel)
        {
            var timer=Stopwatch.StartNew();
            while(timer.Elapsed<limit&&!cancel.IsCancellationRequested)
            {
                uint status=WaitForSingleObject(handle,250);
                if(status==0){
                    if(!GetProcessTimes(handle,out long created,out long exited,out _,out _)||
                        DateTime.FromFileTimeUtc(created)!=CreatedUtc||exited<=created||
                        !GetExitCodeProcess(handle,out uint exitCode)||exitCode!=0)
                        throw new IOException("Process identity or exit unavailable");
                    return DateTime.FromFileTimeUtc(exited);
                }
                if(status!=258)throw new IOException("Process observation unavailable");
            }
            throw new IOException("Observation ended without a normal process exit");
        }
        public void Dispose()=>handle.Dispose();
        [DllImport("kernel32.dll",SetLastError=true)] static extern SafeProcessHandle OpenProcess(uint access,bool inherit,uint pid);
        [DllImport("kernel32.dll",SetLastError=true)] static extern uint WaitForSingleObject(SafeProcessHandle process,uint milliseconds);
        [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern bool QueryFullProcessImageName(SafeProcessHandle process,uint flags,StringBuilder name,ref uint size);
        [DllImport("kernel32.dll",SetLastError=true)][return:MarshalAs(UnmanagedType.Bool)] static extern bool GetExitCodeProcess(SafeProcessHandle process,out uint exitCode);
        [DllImport("kernel32.dll",SetLastError=true)] static extern bool GetProcessTimes(SafeProcessHandle process,out long creation,out long exit,out long kernel,out long user);
        [DllImport("advapi32.dll",SetLastError=true)] static extern bool OpenProcessToken(SafeProcessHandle process,uint access,out SafeAccessTokenHandle token);
    }
}
