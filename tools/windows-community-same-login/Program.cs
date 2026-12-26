// SPDX-License-Identifier: GPL-3.0-only
// Local OS boundary probe only. No game, account login, cloud, broker or transport.
using System.ComponentModel;
using System.IO.Pipes;
using System.Buffers.Binary;
using System.Runtime.InteropServices;
using System.Runtime.Versioning;
using System.Security.AccessControl;
using System.Security.Principal;
using System.Text;
using Microsoft.Win32.SafeHandles;

internal static class Program
{
    // Fixed child script: no user inputs, inherited handles, networking or real saves.
    internal const string Script = """
        $ErrorActionPreference='Stop'
        $root=[Environment]::CurrentDirectory
        $deny=[IO.Path]::Combine($root,'protected.canary')
        $ok=[IO.Path]::Combine($root,'read.canary')
        $file=[IO.Path]::Combine($root,'own','save.canary')
        try {
            if ([IO.File]::ReadAllText($ok) -cne 'read-control') { exit 11 }
            try { [void][IO.File]::ReadAllText($deny); exit 12 } catch {
                if ($_.Exception.GetBaseException() -isnot [UnauthorizedAccessException]) { exit 13 }
            }
            try { [IO.File]::WriteAllText($deny,'unexpected'); exit 14 } catch {
                if ($_.Exception.GetBaseException() -isnot [UnauthorizedAccessException]) { exit 15 }
            }
            [IO.File]::WriteAllText($file,'own-write')
            if ([IO.File]::ReadAllText($file) -cne 'own-write') { exit 16 }
            exit 0
        } catch {exit 17}
        """;

    // Stage names are fixed at compile time. Never log system error messages,
    // paths, Windows user names, SIDs, command lines or environment contents.
    private enum Stage { Preflight, CreateProfile, CreateScratch, FixtureAcl, IntegrityLabel,
        TokenEnvironment, AttributeSize, AttributeList, SecurityCapabilities, CreateChild, OpenChildToken,
        ChildIdentity, TokenIsContainer, TokenContainerSid, ResumeChild, WaitChild, ChildExit,
        VerifyCanary, RemoveProfile, IpcSetup, IpcHandles, IpcImage, IpcExchange, IpcStop }
    private static Stage stage=Stage.Preflight;
    private static string ipcPidKind="unknown";
    private static string childExit="NA";
    public static int Main(string[] args)
    {
        if(args.Length!=0){Console.WriteLine("Usage: Probe (no arguments)");return 2;}
        if(!OperatingSystem.IsWindows()){Console.WriteLine("NOT RUN: Windows kernel required. No gameplay authorization.");return 3;}
        try { Run(); Console.WriteLine($"PASS: same-login file boundary and inherited x86 CIP2 capability only; pipePid={ipcPidKind}; real GTA/cloud not verified; gameplay closed.");return 0; }
        catch(Exception e) { string native=e is Win32Exception w ? w.NativeErrorCode.ToString(System.Globalization.CultureInfo.InvariantCulture) : "NA";
            Console.WriteLine($"INCONCLUSIVE: stage={stage}; hresult={e.HResult:X8}; win32={native}; childExit={childExit}. No gameplay authorization.");return 2; }
    }

    [SupportedOSPlatform("windows")]
    private static void Run()
    {
        using var id=WindowsIdentity.GetCurrent();
        if(id.User is null||new WindowsPrincipal(id).IsInRole(WindowsBuiltInRole.Administrator))
            throw new InvalidOperationException("Run non-elevated");
        var tmp=new DirectoryInfo(Path.GetTempPath());
        for(var d=tmp;d!=null;d=d.Parent)
            if(!d.Exists||(d.Attributes&FileAttributes.ReparsePoint)!=0)throw new IOException();
        string n="LibertyLink.Probe."+Guid.NewGuid().ToString("N");
        string root=Path.Combine(tmp.FullName,n);
        var sys=new SecurityIdentifier(WellKnownSidType.LocalSystemSid,null);
        var ps=Path.Combine(Environment.SystemDirectory,"WindowsPowerShell","v1.0","powershell.exe");
        if(!File.Exists(ps))throw new FileNotFoundException();
        stage=Stage.CreateProfile;
        int hr=CreateAppContainerProfile(n,n,"Disposable LibertyLink synthetic boundary probe",IntPtr.Zero,0,out var ptr);
        if(hr!=0)Marshal.ThrowExceptionForHR(hr);
        bool created=false;
        try {
            var sid=new SecurityIdentifier(ptr);
            var all=InheritanceFlags.ContainerInherit|InheritanceFlags.ObjectInherit;
            DirectorySecurity Acl(FileSystemRights granted) {
                var a=new DirectorySecurity(); a.SetAccessRuleProtection(true,false);
                foreach(var who in new[]{id.User,sys})
                    a.AddAccessRule(new FileSystemAccessRule(who,FileSystemRights.FullControl,all,PropagationFlags.None,AccessControlType.Allow));
                a.AddAccessRule(new FileSystemAccessRule(sid,granted,all,PropagationFlags.None,AccessControlType.Allow));
                return a;
            }
            stage=Stage.CreateScratch;
            if(!CreateDirectoryW(root,IntPtr.Zero))throw Err();
            created=true;
            stage=Stage.FixtureAcl;
            new DirectoryInfo(root).SetAccessControl(Acl(FileSystemRights.ReadAndExecute));
            string deny=Path.Combine(root,"protected.canary"),marker=Guid.NewGuid().ToString("N");
            File.WriteAllText(deny,marker);
            var f=new FileSecurity();f.SetAccessRuleProtection(true,false);
            foreach(var who in new[]{id.User,sys})
                f.AddAccessRule(new FileSystemAccessRule(who,FileSystemRights.FullControl,AccessControlType.Allow));
            new FileInfo(deny).SetAccessControl(f);
            File.WriteAllText(Path.Combine(root,"read.canary"),"read-control");
            var own=new DirectoryInfo(Path.Combine(root,"own"));own.Create(Acl(FileSystemRights.Modify));
            // Low integrity must be allowed to write ONLY to the synthetic mutable sandbox folder.
            stage=Stage.IntegrityLabel;
            var il=System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo(Path.Combine(Environment.SystemDirectory,"icacls.exe")){
                UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true,
                ArgumentList={own.FullName,"/setintegritylevel","(OI)(CI)L"}
            })??throw new IOException();
            using(il){if(!il.WaitForExit(5000)||il.ExitCode!=0)throw new IOException();}
            LaunchCheck(ps,root,ptr,sid);
            string native=Path.Combine(root,"IpcChild.exe");
            File.Copy(Path.Combine(AppContext.BaseDirectory,"IpcChild.exe"),native);
            LaunchCheck(native,root,ptr,sid, true);
            stage=Stage.VerifyCanary;
            if(File.ReadAllText(deny)!=marker||File.ReadAllText(Path.Combine(own.FullName,"save.canary"))!="own-write")throw new IOException();
        } finally {
            // Fixed names only: never recursively traverse a child-created tree.
            try {
                if(created) {
                if((File.GetAttributes(root)&FileAttributes.ReparsePoint)!=0)throw new IOException();
                string own=Path.Combine(root,"own");
                if(Directory.Exists(own)) {
                    if((File.GetAttributes(own)&FileAttributes.ReparsePoint)!=0)throw new IOException();
                    File.Delete(Path.Combine(own,"save.canary"));Directory.Delete(own);
                }
                foreach(string s in new[]{"IpcChild.exe","read.canary","protected.canary"})File.Delete(Path.Combine(root,s));
                Directory.Delete(root);
                }
            } finally { FreeSid(ptr); int cleanup=DeleteAppContainerProfile(n); if(cleanup<0){stage=Stage.RemoveProfile;Marshal.ThrowExceptionForHR(cleanup);} }
        }
    }

    // Read exactly one path out of a trusted OS-generated, NUL-terminated
    // Unicode block. Skip other values (including credentials) without
    // materialising them as strings. Never pass the OS block to the child.
    private static string SelectLocalAppData(IntPtr block)
    {
        const string prefix="LOCALAPPDATA=";
        int offset=0;string? found=null;
        while(offset<1048576) {
            if(Marshal.ReadInt16(block,2*offset)==0)return found??throw new InvalidDataException();
            int begin=offset;bool matches=true;
            while(offset<1048576&&Marshal.ReadInt16(block,2*offset)!=0) {
                int pos=offset-begin;
                if(pos<prefix.Length&&char.ToUpperInvariant((char)Marshal.ReadInt16(block,2*offset))!=prefix[pos])matches=false;
                offset++;
            }
            if(offset>=1048576)throw new InvalidDataException();
            if(matches&&offset-begin>=prefix.Length) {
                int len=offset-begin-prefix.Length;
                if(found!=null||len<3||len>32767)throw new InvalidDataException();
                found=Marshal.PtrToStringUni(IntPtr.Add(block,2*(begin+prefix.Length)),len)??throw new InvalidDataException();
            }
            offset++;
        }
        throw new InvalidDataException();
    }

    [SupportedOSPlatform("windows")]
    private static string TokenLocalAppData()
    {
        using var impersonated=WindowsIdentity.GetCurrent(ifImpersonating:true);
        if(impersonated!=null)throw new InvalidOperationException();
        // Primary process token: TOKEN_QUERY | TOKEN_DUPLICATE, no elevation.
        if(!OpenProcessToken(GetCurrentProcess(),0x000A,out var token))throw Err();
        using(token) {
            if(!CreateEnvironmentBlock(out var block,token,false))throw Err();
            string local;
            try {local=SelectLocalAppData(block);}
            finally {if(!DestroyEnvironmentBlock(block))throw Err();}
            var folder=new Guid("F1B32785-6FBA-4FCF-9D55-7B8E7F157091");
            Marshal.ThrowExceptionForHR(SHGetKnownFolderPath(ref folder,0,token,out var ptr));
            try {
                string? expected=Marshal.PtrToStringUni(ptr);
                if(local.Length<3||!char.IsAsciiLetter(local[0])||local[1]!=':'||local[2]!='\\'||
                   !string.Equals(local,expected,StringComparison.OrdinalIgnoreCase)||
                   !string.Equals(local,Path.GetFullPath(local),StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException();
                for(var d=new DirectoryInfo(local);d!=null;d=d.Parent)
                    if(!d.Exists||(d.Attributes&FileAttributes.ReparsePoint)!=0)throw new IOException();
                return local;
            }finally{Marshal.FreeCoTaskMem(ptr);}
        }
    }

    // Sorted, double NUL terminated. These are path hints, never ACL grants.
    private static string ChildEnvironment(string local,string win,string scratch) =>
        "LOCALAPPDATA="+local+'\0'+"SystemRoot="+win+'\0'+"TEMP="+scratch+'\0'+"TMP="+scratch+'\0'+"windir="+win+'\0'+'\0';

    [SupportedOSPlatform("windows")]
    static void LaunchCheck(string exe,string cwd,IntPtr sid,SecurityIdentifier expected,bool ipc=false)
    {
        stage=Stage.TokenEnvironment;
        string local=TokenLocalAppData();
        string? previous=Environment.GetEnvironmentVariable("LOCALAPPDATA",EnvironmentVariableTarget.Process);
        stage=Stage.AttributeSize;
        int attributes=ipc?2:1;
        nuint bytes=0;InitializeProcThreadAttributeList(IntPtr.Zero,attributes,0,ref bytes);
        if(bytes==0)throw Err();
        IntPtr list=Marshal.AllocHGlobal(checked((int)bytes)),cap=Marshal.AllocHGlobal(Marshal.SizeOf<Caps>());
        bool initialized=false;
        using var channel=ipc?new IpcProbe():null;
        IntPtr handleList=IntPtr.Zero;
        string win=Path.GetDirectoryName(Environment.SystemDirectory)!;
        IntPtr envBlock=Marshal.StringToHGlobalUni(ChildEnvironment(local,win,Path.Combine(cwd,"own")));
        try {
            // Profile resolution may consult the caller as well. This is a
            // single-purpose process: change only its local variable and restore
            // it after the fixed helper exits; never machine/user settings.
            Environment.SetEnvironmentVariable("LOCALAPPDATA",local,EnvironmentVariableTarget.Process);
            stage=Stage.AttributeList;
            if(!InitializeProcThreadAttributeList(list,attributes,0,ref bytes))throw Err();initialized=true;
            Marshal.StructureToPtr(new Caps{sid=sid},cap,false);
            stage=Stage.SecurityCapabilities;
            if(!UpdateProcThreadAttribute(list,0,(IntPtr)0x20009,cap,(nuint)Marshal.SizeOf<Caps>(),IntPtr.Zero,IntPtr.Zero))throw Err();
            if(channel!=null){
                stage=Stage.IpcHandles;
                handleList=Marshal.AllocHGlobal(2*IntPtr.Size);
                Marshal.WriteIntPtr(handleList,channel.Endpoint);
                Marshal.WriteIntPtr(handleList,IntPtr.Size,channel.ChildStop);
                if(!UpdateProcThreadAttribute(list,0,(IntPtr)0x20002,handleList,(nuint)(2*IntPtr.Size),IntPtr.Zero,IntPtr.Zero))throw Err();
            }
            var si=new Startup{size=Marshal.SizeOf<Startup>(),attributes=list};
            var cmd=new StringBuilder("\""+exe+"\" -NoLogo -NoProfile -NonInteractive -EncodedCommand "+Convert.ToBase64String(Encoding.Unicode.GetBytes(Script)));
            if(channel!=null)cmd=new StringBuilder("\""+exe+"\" "+channel.ChildArguments);
            stage=Stage.CreateChild;
            if(!CreateProcessW(exe,cmd,IntPtr.Zero,IntPtr.Zero,ipc,0x00080000|0x08000000|0x4|0x400,envBlock,cwd,ref si,out var pi))throw Err();
            bool done=false;
            try {
                if(channel!=null){
                    stage=Stage.IpcImage;
                    channel.CloseParentDuplicates();
                    uint capacity=32768;var image=new StringBuilder((int)capacity);
                    if(!QueryFullProcessImageNameW(pi.process,0,image,ref capacity)||
                       !string.Equals(image.ToString(),exe,StringComparison.OrdinalIgnoreCase)||
                       !ProcessIdToSessionId(pi.pid,out uint session)||
                       !ProcessIdToSessionId((uint)Environment.ProcessId,out uint ownSession)||session!=ownSession)
                        throw new IOException();
                }
                stage=Stage.OpenChildToken;
                if(!OpenProcessToken(pi.process,8,out var tok))throw Err();
                using(tok) {
                    stage=Stage.ChildIdentity;
                    using var childId=new WindowsIdentity(tok.DangerousGetHandle());
                    using var parentId=WindowsIdentity.GetCurrent();
                    if(childId.User==null||childId.User!=parentId.User)throw new IOException();
                    var q=Marshal.AllocHGlobal(128);
                    try {
                        stage=Stage.TokenIsContainer;
                        if(!GetTokenInformation(tok,29,q,128,out _)||Marshal.ReadInt32(q)!=1)throw new IOException();
                        stage=Stage.TokenContainerSid;
                        if(!GetTokenInformation(tok,31,q,128,out _))throw Err();
                        if(!new SecurityIdentifier(Marshal.ReadIntPtr(q)).Equals(expected))throw new IOException();
                    }finally{Marshal.FreeHGlobal(q);}
                }
                stage=Stage.ResumeChild;
                if(ResumeThread(pi.thread)!=1)throw new IOException();
                if(channel!=null)channel.Exchange(pi.process,pi.pid);
                stage=Stage.WaitChild;
                if(WaitForSingleObject(pi.process,15000)!=0)throw new IOException();
                done=true;
                stage=Stage.ChildExit;
                if(!GetExitCodeProcess(pi.process,out uint code))throw Err();
                if(code!=0)throw new IOException();
                if(channel!=null)channel.VerifyClosed();
            } finally {
                if(GetExitCodeProcess(pi.process,out uint observed)&&observed!=259)
                    childExit=observed<=255?observed.ToString(System.Globalization.CultureInfo.InvariantCulture):"other";
                if(!done){TerminateProcess(pi.process,2);WaitForSingleObject(pi.process,5000);}
                CloseHandle(pi.thread);CloseHandle(pi.process);
            }
        }finally{Environment.SetEnvironmentVariable("LOCALAPPDATA",previous,EnvironmentVariableTarget.Process);Marshal.FreeHGlobal(envBlock);if(initialized)DeleteProcThreadAttributeList(list);if(handleList!=IntPtr.Zero)Marshal.FreeHGlobal(handleList);Marshal.FreeHGlobal(cap);Marshal.FreeHGlobal(list);}
    }
    // Test-only: preconnect two ordinary desktop endpoints, then pass exactly
    // one overlapped endpoint and one SYNCHRONIZE-only stop handle to the
    // suspended confined native x86 child. No named pipe lookup inside child,
    // broad ACL, credential, actual game, or network. The pipe PID may identify
    // the original opener; this is strictly an OS capability experiment.
    [SupportedOSPlatform("windows")]
    sealed class IpcProbe : IDisposable
    {
        readonly NamedPipeServerStream server;
        readonly NamedPipeClientStream client;
        readonly EventWaitHandle stop=new(false,EventResetMode.ManualReset);
        readonly EventWaitHandle omitted=new(false,EventResetMode.ManualReset);
        IntPtr childStop;
        bool closed;
        public IntPtr Endpoint=>client.SafePipeHandle.DangerousGetHandle();
        public IntPtr ChildStop=>childStop;
        public string ChildArguments=>$"{Endpoint.ToInt64()} {childStop.ToInt64()} {omitted.SafeWaitHandle.DangerousGetHandle().ToInt64()} {Environment.ProcessId}";
        public IpcProbe(){
            stage=Stage.IpcSetup;
            string name="llct1-"+Guid.NewGuid().ToString("N");
            server=new(name,PipeDirection.InOut,1,PipeTransmissionMode.Byte,PipeOptions.Asynchronous|PipeOptions.CurrentUserOnly);
            client=new(".",name,PipeDirection.InOut,PipeOptions.Asynchronous|PipeOptions.CurrentUserOnly);
            try{
                var connected=server.WaitForConnectionAsync();
                client.Connect(2000);
                connected.WaitAsync(TimeSpan.FromSeconds(3)).GetAwaiter().GetResult();
                if(!SetHandleInformation(Endpoint,1,1)||
                   !SetHandleInformation(omitted.SafeWaitHandle.DangerousGetHandle(),1,1)||
                   !DuplicateHandle(GetCurrentProcess(),stop.SafeWaitHandle.DangerousGetHandle(),GetCurrentProcess(),out childStop,0x00100000,true,0))throw Err();
                if(!GetNamedPipeClientProcessId(server.SafePipeHandle,out uint opener)||opener!=(uint)Environment.ProcessId)throw new IOException();
            }catch{Dispose();throw;}
        }
        public void CloseParentDuplicates(){
            if(closed)throw new InvalidOperationException();
            client.Dispose();
            if(childStop==IntPtr.Zero||!CloseHandle(childStop))throw Err();
            childStop=IntPtr.Zero;closed=true;
        }
        public void Exchange(IntPtr exactProcess,uint exactPid){
            stage=Stage.IpcExchange;
            if(!closed||WaitForSingleObject(exactProcess,0)!=0x102||
               !GetNamedPipeClientProcessId(server.SafePipeHandle,out uint reported)||
               (reported!=(uint)Environment.ProcessId&&reported!=exactPid))throw new IOException();
            ipcPidKind=reported==exactPid?"child":"opener";
            // CIP2 self key epoch[0]=1, generation=1. No credentials or
            // real positions; fixture uses exact codec with constants.
            var greeting=new byte[28];greeting[0]=(byte)'C';greeting[1]=(byte)'I';greeting[2]=(byte)'P';greeting[3]=(byte)'2';greeting[4]=1;greeting[27]=1;
            using var limit=new CancellationTokenSource(TimeSpan.FromSeconds(5));
            server.WriteAsync(greeting,limit.Token).AsTask().WaitAsync(limit.Token).GetAwaiter().GetResult();
            var p=new byte[13];server.ReadExactlyAsync(p,limit.Token).AsTask().WaitAsync(limit.Token).GetAwaiter().GetResult();
            if(p[0]!=(byte)'P'||BinaryPrimitives.ReadUInt32BigEndian(p.AsSpan(1))!=0x3f800000u||
               BinaryPrimitives.ReadUInt32BigEndian(p.AsSpan(5))!=0x40000000u||BinaryPrimitives.ReadUInt32BigEndian(p.AsSpan(9))!=0x40400000u)throw new IOException();
            var t=new byte[42];t[0]=(byte)'T';t[1]=1;t[2]=1;t[25]=2;t[29]=1;
            BinaryPrimitives.WriteUInt32BigEndian(t.AsSpan(30),0x40800000u);
            BinaryPrimitives.WriteUInt32BigEndian(t.AsSpan(34),0x40a00000u);
            BinaryPrimitives.WriteUInt32BigEndian(t.AsSpan(38),0x40c00000u);
            server.WriteAsync(t,limit.Token).AsTask().WaitAsync(limit.Token).GetAwaiter().GetResult();
            // Child validates the exact decoded snapshot before ACK. Then it
            // waits only on the inherited stop capability, not an open pipe.
            var ack=new byte[1];server.ReadExactlyAsync(ack,limit.Token).AsTask().WaitAsync(limit.Token).GetAwaiter().GetResult();
            if(ack[0]!=0x7e||WaitForSingleObject(exactProcess,0)!=0x102||omitted.WaitOne(0)||stop.WaitOne(0))throw new IOException();
            stage=Stage.IpcStop;
            if(!stop.Set())throw new IOException();
        }
        public void VerifyClosed(){
            stage=Stage.IpcStop;
            if(!stop.WaitOne(0)||omitted.WaitOne(0))throw new IOException();
            using var limit=new CancellationTokenSource(TimeSpan.FromSeconds(3));
            var extra=new byte[1];
            try{
                if(server.ReadAsync(extra,limit.Token).AsTask().WaitAsync(limit.Token).GetAwaiter().GetResult()!=0)throw new InvalidDataException();
            }catch(IOException e) when ((e.HResult&0xffff)==109){} // broken pipe = all client ends closed
        }
        public void Dispose(){
            if(childStop!=IntPtr.Zero){CloseHandle(childStop);childStop=IntPtr.Zero;}
            client.Dispose();server.Dispose();stop.Dispose();omitted.Dispose();
        }
    }
    [DllImport("kernel32",SetLastError=true)]static extern bool SetHandleInformation(IntPtr handle,uint mask,uint flags);
    [DllImport("kernel32",SetLastError=true)]static extern bool DuplicateHandle(IntPtr srcProcess,IntPtr src,IntPtr targetProcess,out IntPtr target,uint access,bool inherit,uint options);
    [DllImport("kernel32",SetLastError=true)]static extern bool GetNamedPipeClientProcessId(SafePipeHandle pipe,out uint pid);
    [DllImport("kernel32",SetLastError=true)]static extern bool ProcessIdToSessionId(uint pid,out uint session);
    [DllImport("kernel32",SetLastError=true,CharSet=CharSet.Unicode,ExactSpelling=true)]static extern bool QueryFullProcessImageNameW(IntPtr process,uint flags,StringBuilder name,ref uint size);
    static Win32Exception Err()=>new(Marshal.GetLastWin32Error());
    [StructLayout(LayoutKind.Sequential)] struct Caps{public IntPtr sid,capabilities;public int count,reserved;}
    [StructLayout(LayoutKind.Sequential)] struct Startup {
        public int size;public IntPtr reserved,desktop,title;public int x,y,cx,cy,xb,yb,fill,flags;
        public short show,cb;public IntPtr r2,stdin,stdout,stderr,attributes;
    }
    [StructLayout(LayoutKind.Sequential)] struct Pi{public IntPtr process,thread;public uint pid,tid;}
    [DllImport("userenv",CharSet=CharSet.Unicode,ExactSpelling=true)] static extern int CreateAppContainerProfile(string n,string display,string text,IntPtr caps,int count,out IntPtr sid);
    [DllImport("userenv",CharSet=CharSet.Unicode,ExactSpelling=true)] static extern int DeleteAppContainerProfile(string n);
    [DllImport("kernel32")]static extern IntPtr GetCurrentProcess();
    [DllImport("userenv",SetLastError=true)]static extern bool CreateEnvironmentBlock(out IntPtr block,SafeAccessTokenHandle token,bool inherit);
    [DllImport("userenv",SetLastError=true)]static extern bool DestroyEnvironmentBlock(IntPtr block);
    [DllImport("shell32",ExactSpelling=true)]static extern int SHGetKnownFolderPath(ref Guid id,uint flags,SafeAccessTokenHandle token,out IntPtr path);
    [DllImport("advapi32")]static extern IntPtr FreeSid(IntPtr p);
    [DllImport("kernel32",SetLastError=true,CharSet=CharSet.Unicode,ExactSpelling=true)] static extern bool CreateDirectoryW(string path,IntPtr attrs);
    [DllImport("kernel32",SetLastError=true)]static extern bool InitializeProcThreadAttributeList(IntPtr list,int count,int flags,ref nuint size);
    [DllImport("kernel32",SetLastError=true)]static extern bool UpdateProcThreadAttribute(IntPtr list,uint flags,IntPtr attribute,IntPtr val,nuint cb,IntPtr prev,IntPtr ret);
    [DllImport("kernel32")]static extern void DeleteProcThreadAttributeList(IntPtr list);
    [DllImport("kernel32",SetLastError=true,CharSet=CharSet.Unicode,ExactSpelling=true)]static extern bool CreateProcessW(string exe,StringBuilder cmd,IntPtr pa,IntPtr ta,bool inherit,uint flags,IntPtr environment,string cwd,ref Startup si,out Pi pi);
    [DllImport("advapi32",SetLastError=true)]static extern bool OpenProcessToken(IntPtr process,uint access,out SafeAccessTokenHandle token);
    [DllImport("advapi32",SetLastError=true)]static extern bool GetTokenInformation(SafeAccessTokenHandle token,int cls,IntPtr data,int size,out int used);
    [DllImport("kernel32")]static extern uint ResumeThread(IntPtr thread);
    [DllImport("kernel32")]static extern uint WaitForSingleObject(IntPtr handle,uint ms);
    [DllImport("kernel32")]static extern bool GetExitCodeProcess(IntPtr process,out uint code);
    [DllImport("kernel32")]static extern bool TerminateProcess(IntPtr process,uint code);
    [DllImport("kernel32")]static extern bool CloseHandle(IntPtr handle);
}
