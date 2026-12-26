// SPDX-License-Identifier: GPL-3.0-only
using System.Diagnostics;
using System.Net.Sockets;
using System.Net.Http.Headers;
using System.Net.Http.Json;
using System.Runtime.InteropServices;
using System.Text.Json;

namespace LibertyLink;

internal static class NativeDomainFixture
{
    private static void Check(bool ok,string label){if(!ok)throw new InvalidOperationException(label);}
    [StructLayout(LayoutKind.Sequential)]
    private struct Credential {internal int Pid;internal uint Uid,Gid;}
    [DllImport("libc",SetLastError=true)] private static extern int getsockopt(int fd,int level,int option,out Credential cred,ref uint len);
    [DllImport("libc")] private static extern uint geteuid();
    private static void VerifyChild(Socket s,Process child)
    {
        uint size=(uint)Marshal.SizeOf<Credential>();
        Check(getsockopt(s.Handle.ToInt32(),1,17,out var cred,ref size)==0&&size==Marshal.SizeOf<Credential>()&&
            cred.Pid==child.Id&&cred.Uid==geteuid()&&!child.HasExited,"Unexpected disposable fixture child");
    }
    private static async Task<JsonElement> Post(HttpClient http,string path,string? token,object body,CancellationToken ct)
    {
        using var req=new HttpRequestMessage(HttpMethod.Post,path){Content=JsonContent.Create(body)};
        if(token!=null)req.Headers.Authorization=new AuthenticationHeaderValue("Bearer",token);
        using var res=await http.SendAsync(req,ct);
        res.EnsureSuccessStatusCode();
        using var doc=JsonDocument.Parse(await res.Content.ReadAsByteArrayAsync(ct));return doc.RootElement.Clone();
    }
    private sealed class DropTransferReply : Stream
    {
        private readonly Stream source;
        internal DropTransferReply(Stream source)=>this.source=source;
        internal bool Dropped{get;private set;}
        public override bool CanRead=>true;public override bool CanWrite=>true;public override bool CanSeek=>false;
        public override long Length=>throw new NotSupportedException();
        public override long Position{get=>throw new NotSupportedException();set=>throw new NotSupportedException();}
        public override int Read(byte[] b,int o,int n)=>source.Read(b,o,n);
        public override ValueTask<int> ReadAsync(Memory<byte> b,CancellationToken ct=default)=>source.ReadAsync(b,ct);
        public override void Write(byte[] b,int o,int n)=>throw new NotSupportedException();
        public override ValueTask WriteAsync(ReadOnlyMemory<byte> b,CancellationToken ct=default)
        {
            if(b.Length>=30&&b.Span[0]=='d'&&b.Span[1]==12&&b.Span[2]==0&&b.Span[3]==200)
            { Dropped=true;throw new IOException("Synthetic lost committed IPC reply"); }
            return source.WriteAsync(b,ct);
        }
        public override void Flush()=>source.Flush();
        public override long Seek(long o,SeekOrigin from)=>throw new NotSupportedException();
        public override void SetLength(long n)=>throw new NotSupportedException();
    }
    internal static async Task Main(string[] args)
    {
        bool windowsPipe=OperatingSystem.IsWindows()&&args.Length==5&&args[4]=="--windows-pipe";
        Check(windowsPipe||OperatingSystem.IsLinux()&&(args.Length==4||args.Length==5&&args[4]=="--tcp"),"Disposable Linux or explicit isolated Windows fixture required");
        bool tcpFixture=args.Length==5&&args[4]=="--tcp";
        int api=int.Parse(args[0]),port=int.Parse(args[1]);string cpp=Path.GetFullPath(args[2]),root=Path.GetFullPath(args[3]);
        using var timeout=new CancellationTokenSource(TimeSpan.FromSeconds(100));var ct=timeout.Token;
        using var http=new HttpClient(new HttpClientHandler{UseProxy=false,AllowAutoRedirect=false}){BaseAddress=new Uri($"http://127.0.0.1:{api}")};
        var password=Guid.NewGuid().ToString("N");
        string a=(await Post(http,"/v1/accounts",null,new{username="NativeA",password},ct)).GetProperty("token").GetString()!;
        string b=(await Post(http,"/v1/accounts",null,new{username="NativeB",password},ct)).GetProperty("token").GetString()!;
        string c=(await Post(http,"/v1/accounts",null,new{username="NativeC",password},ct)).GetProperty("token").GetString()!;
        if(windowsPipe)
        {
            async Task RunPipe(bool wrongPid,string token,bool rendered=false)
            {
                await using var transport=new CommunityTransport(async (challenge,previous,t)=>
                    (await Post(http,"/v1/entry",token,new{version=1,context="Community",server="official-community",mode="Freeroam",challenge,previous},t)).GetProperty("ticket").GetString()!,
                    ()=>true,generationWire:true,sharedGeneration:true);
                await transport.JoinFixtureAsync(port,ct);
                await using var bridge=new CommunityNativePipe(transport,domainFixture:true);
                var start=new ProcessStartInfo(cpp){UseShellExecute=false};
                start.ArgumentList.Add(bridge.Name);start.ArgumentList.Add(Environment.ProcessId.ToString());
                if(rendered)start.ArgumentList.Add("rendered");
                start.Environment.Clear();
                if(Environment.GetEnvironmentVariable("SystemRoot") is { } systemRoot)start.Environment["SystemRoot"]=systemRoot;
                using var child=Process.Start(start)??throw new Exception("Child did not start");
                using var current=Process.GetCurrentProcess();
                try
                {
                    bool denied=false;
                    try{await bridge.RunFixtureAsync(wrongPid?current:child,ct);}
                    catch(UnauthorizedAccessException) when(wrongPid){denied=true;}
                    Check(wrongPid==denied,"Expected exact PID gate result");
                    await child.WaitForExitAsync(ct);
                    Check(wrongPid?child.ExitCode!=0:child.ExitCode==0,"Windows CID2 fixture child failed");
                    Check(transport.State==CommunityTransport.ConnectionState.Closed,"Pipe exit didn't close session");
                }
                finally
                {
                    if(!child.HasExited){child.Kill(entireProcessTree:true);await child.WaitForExitAsync();}
                }
            }
            await RunPipe(false,a);await RunPipe(true,a);
            string rendered=(await Post(http,"/v1/accounts",null,new{username="RenderedD",password},ct)).GetProperty("token").GetString()!;
            await RunPipe(false,rendered,true);
            Console.WriteLine("PASS actual Windows CID2 named pipe and exact launcher/child PID guards; rendered Community confirmation, virtual properties and untrusted job denial");
            return;
        }
        async Task<CommunityTransport.PeerKey> Session(string token,string mode,CommunityTransport.PeerKey prior=default)
        {
            bool identity=true;
            await using var transport=new CommunityTransport(async (challenge,previous,t)=>
                (await Post(http,"/v1/entry",token,new{version=1,context="Community",server="official-community",mode="Freeroam",challenge,previous},t)).GetProperty("ticket").GetString()!,
                ()=>identity,generationWire:true,sharedGeneration:true);
            await transport.JoinFixtureAsync(port,ct);
            var key=await transport.ClaimPipeFixtureAsync(ct);
            Check(key.Valid&&(!prior.Valid||(key.Epoch==prior.Epoch&&key.Generation>prior.Generation)),"Generation not rotated");
            try { await transport.ReconnectFixtureAsync(ct);throw new Exception("Pinned reconnect succeeded"); }
            catch(InvalidOperationException) { }
            string path=Path.Combine(root,"ipc-"+Guid.NewGuid().ToString("N")[..10]);
            using var listener=tcpFixture
                ?new Socket(AddressFamily.InterNetwork,SocketType.Stream,ProtocolType.Tcp)
                :new Socket(AddressFamily.Unix,SocketType.Stream,ProtocolType.Unspecified);
            if(tcpFixture)listener.Bind(new System.Net.IPEndPoint(System.Net.IPAddress.Loopback,0));
            else listener.Bind(new UnixDomainSocketEndPoint(path));
            listener.Listen(1);
            string endpoint=tcpFixture?"tcp:"+((System.Net.IPEndPoint)listener.LocalEndPoint!).Port:path;
            var start=new ProcessStartInfo(cpp){UseShellExecute=false};
            start.ArgumentList.Add(endpoint);start.ArgumentList.Add(Environment.ProcessId.ToString());start.ArgumentList.Add(mode);
            // Native child receives only its routing path, parent PID and test case.
            // No API bearer, account, service key or TLS identity in its environment.
            start.Environment.Clear();
            using var child=Process.Start(start)??throw new Exception("Child did not start");
            try
            {
                using var socket=await listener.AcceptAsync(ct);
                if(tcpFixture)Check(socket.RemoteEndPoint is System.Net.IPEndPoint remote&&System.Net.IPAddress.IsLoopback(remote.Address)&&!child.HasExited,"Unexpected fixture loopback peer");
                else VerifyChild(socket,child);
                using var local=new NetworkStream(socket,ownsSocket:false);
                var loss=new DropTransferReply(local);
                Stream stream=mode=="uncertain"?loss:local;
                await stream.WriteAsync(CommunityNativeDomain.Greeting(key,true),ct);
                int frames=0;
                bool failed=false;
                try
                {
                    while(await CommunityNativeDomain.ExchangeFrameAsync(stream,transport,key,true,ct))
                    {
                        frames++;
                        if((mode=="revoked"||mode=="identity")&&frames==1)
                        {
                            if(mode=="revoked")await Post(http,"/v1/logout",token,new{},ct);
                            else identity=false;
                        }
                    }
                }
                catch(Exception ex) when(ex is IOException or InvalidDataException or InvalidOperationException or SocketException)
                {
                    if(mode is not ("uncertain" or "revoked" or "identity" or "malformed"))throw;
                    failed=true;
                }
                Check(failed==(mode is "uncertain" or "revoked" or "identity" or "malformed"),"Expected native IPC boundary result");
                if(mode=="uncertain")Check(loss.Dropped,"Transfer reply wasn't withheld");
                // Close actual local socket before waiting for child, never fake EOF.
                socket.Dispose();
                await transport.LeaveAsync();
                await child.WaitForExitAsync(ct);
                Check(child.ExitCode==0,"Native process failed: "+mode+" "+child.ExitCode);
            }
            finally
            {
                if(!child.HasExited){child.Kill(entireProcessTree:true);await child.WaitForExitAsync();}
                if(File.Exists(path))File.Delete(path);
            }
            return key;
        }
        var first=await Session(a,"normal");
        // Independent disposable account: actual rendered F10 fixture sends
        // only typed commands through the same PID-bound IPC/TLS owner.
        string d=(await Post(http,"/v1/accounts",null,new{username="RenderedD",password},ct)).GetProperty("token").GetString()!;
        await Session(d,"rendered");
        Console.WriteLine("PASS actual C++ Community menu draw/confirm -> IPC/TLS: apartment, garage transfer/release, real job denial, no rewards");
        await Session(b,"other");
        await Session(a,"restored",first);
        var uncertain=await Session(c,"uncertain");
        await Session(c,"uncertain-restored",uncertain);
        await Session(b,"revoked");
        await Session(a,"identity");
        await Session(c,"malformed");
        Console.WriteLine("PASS native CID2 C++/C# real "+(tcpFixture?"loopback TCP (no OS PID claim)":"PID-pinned Unix socket")+" + TLS: virtual catalog, claims, transfer, identity, stale generation, uncertain reply, revocation");
    }
}
