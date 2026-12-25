// SPDX-License-Identifier: GPL-3.0-only
using System.Diagnostics;
using System.Net;
using System.Net.Sockets;
using System.Security.Cryptography;
using System.Buffers.Binary;
using System.Text;
using System.Drawing;
using System.Text.Json;
using System.Windows.Forms;

namespace LibertyLink;
internal static class Program {
    [STAThread] static void Main() {
        ApplicationConfiguration.Initialize();
        Application.Run(new Launcher());
    }
}
internal sealed partial class Launcher:Form {
    readonly TextBox game=new(), host=new(), port=new(), log=new(), nickname=new();
    readonly string nicknameFile=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"LibertyLink","nickname.txt");
    readonly Label state=new();
    readonly ListBox servers=new();
    readonly ComboBox bind=new(){DropDownStyle=ComboBoxStyle.DropDownList};
    Button install=null!, remove=null!, play=null!, browse=null!, detect=null!, scan=null!, start=null!, stop=null!, diag=null!, cancel=null!;
    CancellationTokenSource? launchCts;
    Process? server;
    string serverEndpoint="", requestPath="", requestToken="", requestBind="";
    int requestPort;
    readonly System.Windows.Forms.Timer requestTimer=new(){Interval=500};
    readonly LauncherDiagnostics? structuredDiagnostics = LauncherDiagnostics.CreateForCurrentUser();
    readonly System.Windows.Forms.Timer structuredDiagnosticTimer = new(){Interval=15000};
    bool working;
    readonly string payload=Path.Combine(AppContext.BaseDirectory,"payload");
    record Server(string Ip,int Port,int Players,int Cap,long PingMs) {public override string ToString()=>$"Liberty City      {Ip}:{Port}       {Players}/{Cap} players      {PingMs} ms";}
    record InterfaceAddress(string Name,string Ip){public override string ToString()=>$"{Ip} — {Name}";}
    record PortDiagnostic(bool Ok,long LatencyMs,string? Error);
    record NetworkDiagnostic(string Protocol,PortDiagnostic GamePort,PortDiagnostic DiscoveryPort,bool Success,string[]? Recommendations);
    static readonly JsonSerializerOptions JsonOptions=new(){PropertyNameCaseInsensitive=true};
    static readonly Color Bg=Color.FromArgb(22,23,25), Surface=Color.FromArgb(36,38,41), Ink=Color.FromArgb(245,245,240), Accent=Color.FromArgb(250,189,64);
    public Launcher() {
        Text="LibertyLink";
        Width=1360; Height=900; MinimumSize=new Size(1120,720);
        StartPosition=FormStartPosition.CenterScreen;
        BackColor=DashboardTheme.Background; ForeColor=DashboardTheme.Text;
        Font=new Font("Segoe UI",10);
        bool cz=System.Globalization.CultureInfo.CurrentUICulture.TwoLetterISOLanguageName=="cs";
        var langFile=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"LibertyLink","ui-language.txt");
        try { if(File.Exists(langFile))cz=File.ReadAllText(langFile).Trim()=="cs"; } catch(IOException) {}
        BuildDashboard(cz);
        game.Text=GameInstall.Detect()??"";
        RefreshState();
        requestTimer.Tick+=(_,_)=>PollGameRequest();
        structuredDiagnosticTimer.Tick += async (_,_) => { if(structuredDiagnostics is not null) await structuredDiagnostics.TickAsync(); };
        FormClosing+=(_,_)=>{launchCts?.Cancel();requestTimer.Stop();structuredDiagnosticTimer.Stop();structuredDiagnostics?.Dispose();ClearGameRequest();StopServer();};
        FormClosed+=(_,_)=>structuredDiagnosticTimer.Dispose();
        Shown+=async (_,_)=>{structuredDiagnosticTimer.Start();await LoadInterfaces();await Discover();};
    }
    Button Btn(string name,Action a) {
        var b=new Button{Text=name,AutoSize=true,MinimumSize=new Size(100,34),FlatStyle=FlatStyle.Flat,BackColor=Surface,ForeColor=Ink,Margin=new Padding(4)};
        b.UseVisualStyleBackColor=false;
        b.FlatAppearance.BorderColor=Color.FromArgb(85,82,75);
        b.FlatAppearance.MouseOverBackColor=Color.FromArgb(79,66,42);
        b.FlatAppearance.MouseDownBackColor=Color.FromArgb(104,82,43);
        b.Click+=(_,_)=>{try{a();}catch(Exception e){Append(e.Message);}};return b;
    }
    TableLayoutPanel Row(params Control[] c) {
        var p=new TableLayoutPanel{Dock=DockStyle.Fill,ColumnCount=c.Length,RowCount=1,Margin=new Padding(0,4,0,4),Padding=new Padding(0),BackColor=DashboardTheme.Panel};
        for(int i=0;i<c.Length;i++){p.ColumnStyles.Add(i==0?new ColumnStyle(SizeType.Percent,100):new ColumnStyle(SizeType.AutoSize));p.Controls.Add(c[i],i,0);}
        return p;
    }
    void Append(string s) {
        if(IsDisposed)return;
        if(InvokeRequired){BeginInvoke(new Action(()=>Append(s)));return;}
        if(log.TextLength>80000)log.Text=log.Text[^60000..];
        log.AppendText(s+Environment.NewLine);
        dashboardStatus.Text=s.Length>118?s[..115]+"...":s;
    }
    void RefreshState() {
        try {
            string hash=GameInstall.Check(game.Text);
            bool protocolReady=File.Exists(Path.Combine(payload,"LibertyLink-Version.txt")) && File.ReadAllText(Path.Combine(payload,"LibertyLink-Version.txt")).Contains("LibertyLink=0.4.0") && File.ReadAllText(Path.Combine(payload,"LibertyLink-Version.txt")).Contains("Protocol=LLN3");
            state.Text=GameInstall.Current(game.Text,payload)&&protocolReady?"Current module verified — LLN3":GameInstall.Installed(game.Text)?"Update required — old module/protocol":"Compatible game — install required";
            SetDashboardGameStatus(state.Text);
            Append("GTAIV.exe SHA-256: "+hash);
        } catch(Exception e){state.Text="No verified install";SetDashboardGameStatus(state.Text);Append(e.Message);}
    }
    async void Run(Action operation) {
        if(working)return;
        working=true;install.Enabled=remove.Enabled=play.Enabled=browse.Enabled=detect.Enabled=false;cancel.Enabled=false;
        try {await Task.Run(operation);Append("Operation completed.");}
        catch(Exception e){structuredDiagnostics?.ReportFailure(ReportPhase.ModuleMaintenance);Append(e.Message);}
        finally {working=false;install.Enabled=remove.Enabled=play.Enabled=browse.Enabled=detect.Enabled=true;cancel.Enabled=false;RefreshState();}
    }
    (string,int) Endpoint() {
        if(!IPAddress.TryParse(host.Text,out var ip)||ip.AddressFamily!=AddressFamily.InterNetwork || !int.TryParse(port.Text,out int n)||n<1024||n>65535)throw new ArgumentException("Invalid host IPv4 or port.");
        byte[] b=ip.GetAddressBytes();
        if(!(b[0]==10||b[0]==127||(b[0]==172&&b[1]>=16&&b[1]<=31)||(b[0]==192&&b[1]==168)||(b[0]==169&&b[1]==254)||(b[0]==100&&b[1]>=64&&b[1]<=127)))throw new ArgumentException("Trusted LAN only.");
        return(ip.ToString(),n);
    }
    void StartServer() {
        if(bind.SelectedItem is not InterfaceAddress local || IPAddress.IsLoopback(IPAddress.Parse(local.Ip)))
            throw new IOException("Choose an eligible non-loopback local IPv4 interface before hosting.");
        host.Text=local.Ip;
        var(ip,n)=Endpoint();StartServerAt(ip,n);
    }
    void StartServerAt(string ip,int n) {
        if(IPAddress.IsLoopback(IPAddress.Parse(ip)))throw new IOException("Loopback cannot be used for Host LAN.");
        string address=$"{ip}:{n}";
        if(server is {HasExited:false}){if(serverEndpoint!=address)throw new IOException("Another local server is already running on "+serverEndpoint);return;}
        var psi=new ProcessStartInfo(Path.Combine(AppContext.BaseDirectory,"LibertyLink-Server.exe")){UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true};
        psi.ArgumentList.Add("--bind");psi.ArgumentList.Add(ip);psi.ArgumentList.Add("--port");psi.ArgumentList.Add(n.ToString());
        server=new Process{StartInfo=psi,EnableRaisingEvents=true};
        server.OutputDataReceived+=(_,e)=>{if(e.Data!=null)Append(e.Data);};
        server.ErrorDataReceived+=(_,e)=>{if(e.Data!=null)Append(e.Data);};
        server.Exited+=(_,_)=>{Append("LAN server stopped.");SetDashboardHostStatus("OFFLINE",false);};
        if(!server.Start())throw new IOException("Server did not start.");
        serverEndpoint=address;
        SetDashboardHostStatus("STARTING",false);
        server.BeginOutputReadLine();server.BeginErrorReadLine();
        _=Discover();
        _=VerifyServerAsync(ip,n);
    }
    void StopServer(){
        try{if(server is {HasExited:false})server.Kill(true);}catch(Exception e){Append(e.Message);}
        SetDashboardHostStatus("OFFLINE",false);
    }
    async Task<NetworkDiagnostic> Diagnose(string ip,int port,int timeoutMs=1200,CancellationToken cancellationToken=default) {
        cancellationToken.ThrowIfCancellationRequested();
        string json=await Query("diagnose","--target",ip,"--port",port.ToString(),"--discovery-port","27891","--timeout-ms",timeoutMs.ToString());
        cancellationToken.ThrowIfCancellationRequested();
        return JsonSerializer.Deserialize<NetworkDiagnostic>(json,JsonOptions)??throw new IOException("Invalid diagnostics response.");
    }
    void ShowDiagnostics(NetworkDiagnostic report) {
        Append("Protocol: "+report.Protocol);
        Append($"UDP 27890: {(report.GamePort.Ok?"PASS":"FAIL")}"+(report.GamePort.Ok?$" — {report.GamePort.LatencyMs} ms":" — "+(report.GamePort.Error??"unknown error")));
        Append($"UDP 27891: {(report.DiscoveryPort.Ok?"PASS":"FAIL")}"+(report.DiscoveryPort.Ok?$" — {report.DiscoveryPort.LatencyMs} ms":" — "+(report.DiscoveryPort.Error??"unknown error")));
        foreach(string item in report.Recommendations??[])Append("Repair: "+item);
    }
    async Task VerifyServerAsync(string ip,int port) {
        for(int attempt=1;attempt<=3;attempt++) {
            try {
                var report=await Diagnose(ip,port,500);ShowDiagnostics(report);
                if(report.Success&&report.Protocol=="LLN3"){SetDashboardHostStatus("ONLINE",true);Append("Host LAN verified on both UDP ports.");return;}
            } catch(Exception e){Append($"Host verification attempt {attempt}: {e.Message}");}
            if(attempt<3)await Task.Delay(300);
        }
        SetDashboardHostStatus("CHECK",false);
        structuredDiagnostics?.ReportFailure(ReportPhase.RelayVerification);
        Append("Host started, but UDP verification failed. Check the firewall and Diagnostics.");
    }
    void CancelPlay() {
        if(launchCts is null)return;
        launchCts.Cancel();
        Append("Join cancellation requested; waiting for the current bounded UDP check to finish.");
    }
    async void PrepareGuestSaves(bool cz) {
        if (working) return;
        var confirmation = MessageBox.Show(this,
            cz ? "Potvrďte až po vypnutí cloudových savů ve Steamu i Rockstar Games Launcheru. Vytvoří se jen oddělená kopie. Hra se nespustí."
               : "Confirm only after disabling cloud saves in both Steam and Rockstar Games Launcher. This prepares a separate copy and does not start GTA IV.",
            cz ? "Příprava savů hosta" : "Prepare guest saves", MessageBoxButtons.YesNo, MessageBoxIcon.Information, MessageBoxDefaultButton.Button2);
        if (confirmation != DialogResult.Yes) return;
        working=true;
        play.Enabled=false;
        try {
            var draft=await Task.Run(()=>WindowsGuestSession.PrepareForCurrentUser(true));
            MessageBox.Show(this,
                (cz ? $"Ověřená kopie ({draft.SlotCount} savů). Hra kopii automaticky nepoužívá.\n"
                    : $"Verified copy ({draft.SlotCount} saves). The game does not automatically use this copy.\n")+draft.Directory,
                cz ? "Kopie připravena" : "Guest copy prepared");
        } catch(Exception e) { structuredDiagnostics?.ReportFailure(ReportPhase.SaveSnapshot);Append(e.Message); }
        finally { working=false;play.Enabled=true; }
    }

    bool IsLocalHost(string ip,int port) => server is {HasExited:false} && serverEndpoint==$"{ip}:{port}";

    async void Play() {
        if(working)return;
        working=true;play.Enabled=false;cancel.Enabled=true;
        launchCts?.Dispose();launchCts=new CancellationTokenSource();
        var cancellationToken=launchCts.Token;
        ReportPhase reportPhase = ReportPhase.Preflight;
        try {
            if(!GameInstall.ValidNickname(nickname.Text))throw new IOException("Nickname: up to 24 ASCII letters, digits, interior spaces, - or _.");
            var(ip,n)=Endpoint();
            GameInstall.EnsureClosed();
            string folder=GameInstall.Normalize(game.Text);
            reportPhase = ReportPhase.ModuleMaintenance;
            if(!GameInstall.Current(folder,payload)){Append("Updating game module before launch.");GameInstall.Install(folder,payload);}
            if(!GameInstall.Current(folder,payload))throw new IOException("Current game module not verified; launch cancelled.");
            reportPhase = ReportPhase.Preflight;
            cancellationToken.ThrowIfCancellationRequested();
            string manifest=Path.Combine(payload,"LibertyLink-Version.txt");
            if(!File.Exists(manifest)||!File.ReadAllText(manifest).Contains("LibertyLink=0.4.0")||!File.ReadAllText(manifest).Contains("Protocol=LLN3"))
                throw new IOException("Launcher payload is missing the current LibertyLink LLN3 protocol manifest. Update the launcher package.");
            Append("Verified GTA IV Steam 1.2.0.59 and current ASI payload.");
            var report=await Diagnose(ip,n,1200,cancellationToken);
            cancellationToken.ThrowIfCancellationRequested();
            ShowDiagnostics(report);
            if(!report.Success||report.Protocol!="LLN3")throw new IOException("Preflight failed. GTA IV was not started; fix the diagnostics above and retry.");
            if(bind.SelectedItem is not InterfaceAddress local||IPAddress.IsLoopback(IPAddress.Parse(local.Ip)))
                throw new IOException("No eligible local IPv4 interface is selected. Refresh the interface list and retry.");
            string localBind=local.Ip;
            Append("Preflight passed. Preparing automatic join after the story world is stable.");
            Append(WindowsGuestSession.DescribeSaveMode(IsLocalHost(ip,n), Environment.GetEnvironmentVariable("LLMP_UI_LANGUAGE")=="cs"));
            reportPhase = ReportPhase.SaveSnapshot;
            GameInstall.EnsureClosed();
            var snapshot=await Task.Run(WindowsSaveBackup.CreateForCurrentUser,cancellationToken);
            cancellationToken.ThrowIfCancellationRequested();
            GameInstall.EnsureClosed();
            Append(snapshot.Count>0?$"Local story-save snapshot verified ({snapshot.Count} slots).":"No existing Complete Edition story save slots to back up.");
            reportPhase = ReportPhase.GameLaunch;
            ClearGameRequest();
            string token=Guid.NewGuid().ToString("N");
            GameInstall.Configure(folder,ip,n,localBind,token,nickname.Text);
            try{Directory.CreateDirectory(Path.GetDirectoryName(nicknameFile)!);File.WriteAllText(nicknameFile,nickname.Text);}catch(IOException){}
            requestToken=token;requestBind=localBind;requestPort=n;
            requestPath=Path.Combine(folder,"plugins","llmp-menu-request-"+token+".txt");
            var launcher=Path.Combine(folder,"PlayGTAIV.exe");
            if(!File.Exists(launcher)) launcher=Path.Combine(folder,"GTAIV.exe");
            structuredDiagnostics?.ArmNativeLog(folder);
            Process.Start(new ProcessStartInfo(launcher){UseShellExecute=true,WorkingDirectory=folder});
            Append("Game launched. LibertyLink will auto-join once the playable story world is stable. F10 opens multiplayer; F11 is the manual join shortcut.");
        } catch(OperationCanceledException){Append("Join attempt cancelled before GTA IV was started.");}
        catch(Exception e){structuredDiagnostics?.ReportFailure(reportPhase);Append("PLAY cancelled: "+e.Message);}
        finally {working=false;play.Enabled=true;cancel.Enabled=false;launchCts?.Dispose();launchCts=null;}
    }
    void ClearGameRequest(){
        if(!string.IsNullOrEmpty(requestPath)){try{if(File.Exists(requestPath))File.Delete(requestPath);}catch(Exception e){Append(e.Message);}}
        requestPath=requestToken=requestBind="";
    }
    void PollGameRequest(){
        if(string.IsNullOrEmpty(requestPath)||!File.Exists(requestPath))return;
        try{
            if(new FileInfo(requestPath).Length>512){File.Delete(requestPath);return;}
            string[] lines=File.ReadAllLines(requestPath);
            File.Delete(requestPath);
            if(lines.Length<2||lines[0]!=requestToken)return;
            if(lines[1]=="host"){StartServerAt(requestBind,requestPort);Append("Game menu requested local hosting on "+requestBind+":"+requestPort);}
            else if(lines[1]=="stop"){StopServer();Append("Game menu requested stopping the local server.");}
            else if(lines[1]=="copy"&&lines.Length>=3){
                string[] ep=lines[2].Split(':');
                if(ep.Length==2&&IPAddress.TryParse(ep[0],out var ip)&&ip.AddressFamily==AddressFamily.InterNetwork&&int.TryParse(ep[1],out int p)&&p>=1024&&p<=65535){Clipboard.SetText(ip+":"+p);Append("Invite address copied.");}
            }
        }catch(Exception e){Append("Game menu request: "+e.Message);}
    }
    async Task<string> Query(params string[] args) {
        var psi=new ProcessStartInfo(Path.Combine(AppContext.BaseDirectory,"LibertyLink-Server.exe")){UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true};
        foreach(string arg in args)psi.ArgumentList.Add(arg);
        using var p=Process.Start(psi)??throw new IOException("Network tool did not start.");
        Task<string> output=p.StandardOutput.ReadToEndAsync(), error=p.StandardError.ReadToEndAsync();
        await p.WaitForExitAsync();
        if(p.ExitCode!=0)throw new IOException(await error);
        return await output;
    }
    async Task LoadInterfaces(){
        try{
            var addresses=JsonSerializer.Deserialize<InterfaceAddress[]>(await Query("interfaces"),JsonOptions)??[];
            bind.Items.Clear();bind.Items.AddRange(addresses);
            if(bind.Items.Count>0)bind.SelectedIndex=0;
            else Append("No eligible non-loopback local IPv4 interface found; Host LAN is disabled.");
        }catch(Exception e){structuredDiagnostics?.ReportFailure(ReportPhase.NetworkDiscovery);Append("Network detection: "+e.Message);}
    }
    async Task Discover() {
        if(!scan.Enabled)return;
        scan.Enabled=false;
        try{
            var(ip,_)=Endpoint();
            var results=JsonSerializer.Deserialize<Server[]>(await Query("discover","--target",ip),JsonOptions)??[];
            servers.Items.Clear();servers.Items.AddRange(results);
            SetDashboardServerCount(results.Length);
            Append(results.Length==0?"No reachable servers found. Check firewall or virtual LAN.":$"Found {results.Length} LAN servers.");
        }catch(Exception e){structuredDiagnostics?.ReportFailure(ReportPhase.NetworkDiscovery);Append(e.Message);}finally{scan.Enabled=true;}
    }
}

