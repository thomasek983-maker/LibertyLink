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
internal sealed class Launcher:Form {
    readonly TextBox game=new(), host=new(), port=new(), log=new(), nickname=new();
    readonly string nicknameFile=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"LibertyLink","nickname.txt");
    readonly Label state=new();
    readonly ListBox servers=new();
    readonly ComboBox bind=new(){DropDownStyle=ComboBoxStyle.DropDownList};
    readonly Button install, remove, play, browse, detect, scan, start, stop, diag, cancel;
    CancellationTokenSource? launchCts;
    Process? server;
    string serverEndpoint="", requestPath="", requestToken="", requestBind="";
    int requestPort;
    readonly System.Windows.Forms.Timer requestTimer=new(){Interval=500};
    bool working;
    readonly string payload=Path.Combine(AppContext.BaseDirectory,"payload");
    record Server(string Ip,int Port,int Players,int Cap,long PingMs) {public override string ToString()=>$"Liberty City      {Ip}:{Port}       {Players}/{Cap} players      {PingMs} ms";}
    record InterfaceAddress(string Name,string Ip){public override string ToString()=>$"{Ip} — {Name}";}
    record PortDiagnostic(bool Ok,long LatencyMs,string? Error);
    record NetworkDiagnostic(string Protocol,PortDiagnostic GamePort,PortDiagnostic DiscoveryPort,bool Success,string[]? Recommendations);
    static readonly JsonSerializerOptions JsonOptions=new(){PropertyNameCaseInsensitive=true};
    static readonly Color Bg=Color.FromArgb(22,23,25), Surface=Color.FromArgb(36,38,41), Ink=Color.FromArgb(245,245,240), Accent=Color.FromArgb(250,189,64);
    public Launcher() {
        Text="LibertyLink"; Width=970; Height=795; MinimumSize=new Size(850,695); BackColor=Bg; ForeColor=Ink; Font=new Font("Segoe UI",10);
        var root=new TableLayoutPanel {Dock=DockStyle.Fill,Padding=new Padding(24),ColumnCount=1,RowCount=10};
        root.RowStyles.Add(new RowStyle(SizeType.Absolute,75));
        root.RowStyles.Add(new RowStyle(SizeType.Absolute,44));
        root.RowStyles.Add(new RowStyle(SizeType.Absolute,44));
        root.RowStyles.Add(new RowStyle(SizeType.Absolute,50));
        root.RowStyles.Add(new RowStyle(SizeType.Absolute,48));
        root.RowStyles.Add(new RowStyle(SizeType.Absolute,48));
        root.RowStyles.Add(new RowStyle(SizeType.Absolute,48));
        root.RowStyles.Add(new RowStyle(SizeType.Percent,42));
        root.RowStyles.Add(new RowStyle(SizeType.Percent,58));
        root.RowStyles.Add(new RowStyle(SizeType.Absolute,44));
        Controls.Add(root);
        bool cz=System.Globalization.CultureInfo.CurrentUICulture.TwoLetterISOLanguageName=="cs";
        var langFile=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"LibertyLink","ui-language.txt");
        try { if(File.Exists(langFile))cz=File.ReadAllText(langFile).Trim()=="cs"; }
        catch(IOException) {}
        Environment.SetEnvironmentVariable("LLMP_UI_LANGUAGE",cz?"cs":"en");
        var header=new TableLayoutPanel{Dock=DockStyle.Fill,ColumnCount=2,RowCount=2,Margin=new Padding(0),BackColor=Bg};
        header.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute,58));header.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));
        header.RowStyles.Add(new RowStyle(SizeType.Percent,65));header.RowStyles.Add(new RowStyle(SizeType.Percent,35));
        var mark=new Label{Text="LL",BackColor=Accent,ForeColor=Bg,Font=new Font("Consolas",24,FontStyle.Bold),TextAlign=ContentAlignment.MiddleCenter,Dock=DockStyle.Fill,Margin=new Padding(0,6,8,8),AccessibleName="LibertyLink logo"};
        header.Controls.Add(mark,0,0);header.SetRowSpan(mark,2);
        var title=new Label{Text="LIBERTYLINK",ForeColor=Ink,Font=new Font("Segoe UI",24,FontStyle.Bold),Dock=DockStyle.Fill,TextAlign=ContentAlignment.BottomLeft,Margin=new Padding(0)};
        var strap=new Label{Text=cz?"/// LIBERTY CITY / CO-OP • SERVERY":"/// LIBERTY CITY / CO-OP • SERVER BROWSER",ForeColor=Accent,Font=new Font("Consolas",10,FontStyle.Bold),Dock=DockStyle.Fill,Margin=new Padding(0)};
        header.Controls.Add(title,1,0);header.Controls.Add(strap,1,1);
        var language=new ComboBox{DropDownStyle=ComboBoxStyle.DropDownList,Width=74};
        language.Items.AddRange(new object[]{"CZ","EN"});
        language.SelectedIndex=cz?0:1;
        root.Controls.Add(Row(header,language));
        nickname.Dock=DockStyle.Fill;nickname.BackColor=Surface;nickname.ForeColor=Ink;nickname.MaxLength=24;
        nickname.PlaceholderText=cz?"Přezdívka (volitelná)":"Nickname (optional)";
        try { if(File.Exists(nicknameFile)){var value=File.ReadAllText(nicknameFile);if(GameInstall.ValidNickname(value))nickname.Text=value;} }catch(IOException){}
        root.Controls.Add(Row(nickname,new Label{AutoSize=true,Text=cz?"A–Z, 0–9, mezery, - a _":"A–Z, 0–9, spaces, - and _",TextAlign=ContentAlignment.MiddleLeft,Margin=new Padding(8,8,0,0)}));
        game.Dock=DockStyle.Fill; game.BackColor=Surface; game.ForeColor=Ink; game.PlaceholderText=(cz?"Složka GTA IV":"GTA IV game folder");
        browse=Btn((cz?"Vybrat":"Browse"),()=>{using var f=new FolderBrowserDialog();if(f.ShowDialog()==DialogResult.OK){game.Text=GameInstall.Normalize(f.SelectedPath);RefreshState();}});
        detect=Btn((cz?"Najít":"Detect"),()=>{game.Text=GameInstall.Detect()??"";RefreshState();});
        root.Controls.Add(Row(game,browse,detect));
        install=Btn((cz?"Instalovat / opravit":"Install / Repair"),()=>{var folder=game.Text;Run(()=>GameInstall.Install(folder,payload));});
        remove=Btn((cz?"Odinstalovat mod":"Uninstall mod"),()=>{if(MessageBox.Show((cz?"Odebrat pouze soubory nainstalované LibertyLinkem?":"Remove only files recorded as installed by LibertyLink?"),"Uninstall",MessageBoxButtons.YesNo)==DialogResult.Yes){var folder=game.Text;Run(()=>GameInstall.Remove(folder));}});
        state.Dock=DockStyle.Fill; state.TextAlign=ContentAlignment.MiddleLeft;
        root.Controls.Add(Row(state,install,remove));
        host.Text="127.0.0.1"; host.Dock=DockStyle.Fill; host.BackColor=Surface; host.ForeColor=Ink;
        port.Text="27890";port.Width=90;port.BackColor=Surface;port.ForeColor=Ink;
        start=Btn(cz?"Založit LAN":"Host LAN",StartServer);stop=Btn(cz?"Ukončit LAN":"Stop LAN",StopServer);
        play=Btn(cz?"PŘIPOJIT":"PLAY",Play);play.BackColor=Accent;play.ForeColor=Bg;play.FlatAppearance.BorderSize=0;play.Font=new Font(Font,FontStyle.Bold);play.FlatAppearance.MouseOverBackColor=Color.FromArgb(255,209,111);play.FlatAppearance.MouseDownBackColor=Color.FromArgb(219,155,42);
        cancel=Btn(cz?"Zrušit":"Cancel",CancelPlay);cancel.Enabled=false;
        root.Controls.Add(Row(host,port,play,cancel));
        bind.Dock=DockStyle.Fill;bind.BackColor=Surface;bind.ForeColor=Ink;
        root.Controls.Add(Row(bind,start,stop));
        scan=Btn(cz?"Najít servery LAN":"Find LAN servers",()=>_ = Discover());
        var help=new Label{Text=(cz?"LAN • Pro hru nejdřív založ vlastní server. Kopii savů pro hosta lze připravit níže.":"LAN • Start a local relay to play as host. Guest save copy preparation is below."),Dock=DockStyle.Fill,TextAlign=ContentAlignment.MiddleLeft};
        root.Controls.Add(Row(help,scan));
        servers.Dock=DockStyle.Fill;servers.BackColor=Surface;servers.ForeColor=Ink;servers.BorderStyle=BorderStyle.None;servers.SelectedIndexChanged+=(_,_)=>{if(servers.SelectedItem is Server s){host.Text=s.Ip;port.Text=s.Port.ToString();Play();}};
        servers.DoubleClick+=(_,_)=>{if(servers.SelectedItem is Server s){host.Text=s.Ip;port.Text=s.Port.ToString();try{Play();}catch(Exception e){Append(e.Message);}}};
        root.Controls.Add(servers);
        log.Multiline=true;log.ReadOnly=true;log.ScrollBars=ScrollBars.Vertical;log.Dock=DockStyle.Fill;log.BackColor=Surface;log.ForeColor=Ink;log.Font=new Font("Consolas",10);
        root.Controls.Add(log);
        diag=Btn(cz?"Export diagnostiky":"Export diagnostics",()=>{using var d=new SaveFileDialog{FileName="LibertyLink-diagnostics.txt"};if(d.ShowDialog()==DialogResult.OK){
            var report=new StringBuilder(log.Text);
            try {
                string folder=GameInstall.Normalize(game.Text);
                report.AppendLine("Current module verified: "+GameInstall.Current(folder,payload));
                foreach(string name in new[]{"iv-coop.asi","iv-coop.log","iv-coop.previous.log"}){
                    string f=Path.Combine(folder,"plugins",name);
                    if(!File.Exists(f)){report.AppendLine(name+": missing");continue;}
                    if(name.EndsWith(".asi"))report.AppendLine(name+" SHA-256: "+GameInstall.Hash(f));
                    else {using var stream=new FileStream(f,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete);if(stream.Length>100000)stream.Seek(-100000,SeekOrigin.End);using var reader=new StreamReader(stream);report.AppendLine("\n--- "+name+" ---").AppendLine(reader.ReadToEnd());}
                }
            }catch(Exception e){report.AppendLine("Game diagnostics: "+e.Message);}
            File.WriteAllText(d.FileName,report.ToString());
        }});
        var guestDraft=Btn(cz?"Připravit kopii pro hosta":"Prepare guest save copy",()=>PrepareGuestSaves(cz));
        root.Controls.Add(Row(new Label{Text=(cz?"Vývojová verze — hra neověřena":"Development build — gameplay not verified"),Dock=DockStyle.Fill,TextAlign=ContentAlignment.MiddleLeft},guestDraft,diag));
        language.SelectedIndexChanged+=(_,_)=>{
            try {
                Directory.CreateDirectory(Path.GetDirectoryName(langFile)!);
                File.WriteAllText(langFile,language.SelectedIndex==0?"cs":"en");
                MessageBox.Show(language.SelectedIndex==0?"Jazyk se změní po novém spuštění launcheru a hry.":"Restart the launcher and game to apply the language.");
            }catch(Exception e){Append(e.Message);}
        };
        game.Text=GameInstall.Detect()??"";RefreshState();
        requestTimer.Tick+=(_,_)=>PollGameRequest();requestTimer.Start();
        FormClosing+=(_,_)=>{launchCts?.Cancel();requestTimer.Stop();ClearGameRequest();StopServer();};
        Shown+=async (_,_)=>{await LoadInterfaces();await Discover();};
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
        var p=new TableLayoutPanel{Dock=DockStyle.Fill,ColumnCount=c.Length,RowCount=1,Margin=new Padding(0,4,0,4)};
        for(int i=0;i<c.Length;i++){p.ColumnStyles.Add(i==0?new ColumnStyle(SizeType.Percent,100):new ColumnStyle(SizeType.AutoSize));p.Controls.Add(c[i],i,0);}
        return p;
    }
    void Append(string s) {
        if(IsDisposed)return;
        if(InvokeRequired){BeginInvoke(new Action(()=>Append(s)));return;}
        if(log.TextLength>80000)log.Text=log.Text[^60000..];
        log.AppendText(s+Environment.NewLine);
    }
    void RefreshState() {
        try {
            string hash=GameInstall.Check(game.Text);
            bool protocolReady=File.Exists(Path.Combine(payload,"LibertyLink-Version.txt")) && File.ReadAllText(Path.Combine(payload,"LibertyLink-Version.txt")).Contains("LibertyLink=0.4.0") && File.ReadAllText(Path.Combine(payload,"LibertyLink-Version.txt")).Contains("Protocol=LLN3");
            state.Text=GameInstall.Current(game.Text,payload)&&protocolReady?"Current module verified — LLN3":GameInstall.Installed(game.Text)?"Update required — old module/protocol":"Compatible game — install required";
            Append("GTAIV.exe SHA-256: "+hash);
        } catch(Exception e){state.Text="No verified install";Append(e.Message);}
    }
    async void Run(Action operation) {
        if(working)return;
        working=true;install.Enabled=remove.Enabled=play.Enabled=browse.Enabled=detect.Enabled=false;cancel.Enabled=false;
        try {await Task.Run(operation);Append("Operation completed.");}
        catch(Exception e){Append(e.Message);}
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
        server.Exited+=(_,_)=>Append("LAN server stopped.");
        if(!server.Start())throw new IOException("Server did not start.");
        serverEndpoint=address;
        server.BeginOutputReadLine();server.BeginErrorReadLine();
        _=Discover();
        _=VerifyServerAsync(ip,n);
    }
    void StopServer(){try{if(server is {HasExited:false})server.Kill(true);}catch(Exception e){Append(e.Message);} }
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
                if(report.Success&&report.Protocol=="LLN3"){Append("Host LAN verified on both UDP ports.");return;}
            } catch(Exception e){Append($"Host verification attempt {attempt}: {e.Message}");}
            if(attempt<3)await Task.Delay(300);
        }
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
                (cz ? $"Ověřená kopie ({draft.SlotCount} savů). Spuštění hosta zatím není dostupné.\n"
                    : $"Verified copy ({draft.SlotCount} saves). Guest play is still unavailable.\n")+draft.Directory,
                cz ? "Kopie připravena" : "Guest copy prepared");
        } catch(Exception e) { Append(e.Message); }
        finally { working=false;play.Enabled=true; }
    }

    void RequireLocalHost(string ip,int port) =>
        WindowsGuestSession.RequireSupportedLaunch(server is {HasExited:false} && serverEndpoint==$"{ip}:{port}");

    async void Play() {
        if(working)return;
        working=true;play.Enabled=false;cancel.Enabled=true;
        launchCts?.Dispose();launchCts=new CancellationTokenSource();
        var cancellationToken=launchCts.Token;
        try {
            if(!GameInstall.ValidNickname(nickname.Text))throw new IOException("Nickname: up to 24 ASCII letters, digits, interior spaces, - or _.");
            var(ip,n)=Endpoint();
            RequireLocalHost(ip,n);
            GameInstall.EnsureClosed();
            string folder=GameInstall.Normalize(game.Text);
            if(!GameInstall.Current(folder,payload)){Append("Updating game module before launch.");GameInstall.Install(folder,payload);}
            if(!GameInstall.Current(folder,payload))throw new IOException("Current game module not verified; launch cancelled.");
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
            GameInstall.EnsureClosed();
            var snapshot=await Task.Run(WindowsSaveBackup.CreateForCurrentUser,cancellationToken);
            cancellationToken.ThrowIfCancellationRequested();
            GameInstall.EnsureClosed();
            Append(snapshot.Count>0?$"Local story-save snapshot verified ({snapshot.Count} slots).":"No existing Complete Edition story save slots to back up.");
            RequireLocalHost(ip,n);
            ClearGameRequest();
            string token=Guid.NewGuid().ToString("N");
            GameInstall.Configure(folder,ip,n,localBind,token,nickname.Text);
            try{Directory.CreateDirectory(Path.GetDirectoryName(nicknameFile)!);File.WriteAllText(nicknameFile,nickname.Text);}catch(IOException){}
            requestToken=token;requestBind=localBind;requestPort=n;
            requestPath=Path.Combine(folder,"plugins","llmp-menu-request-"+token+".txt");
            var launcher=Path.Combine(folder,"PlayGTAIV.exe");
            if(!File.Exists(launcher)) launcher=Path.Combine(folder,"GTAIV.exe");
            RequireLocalHost(ip,n);
            Process.Start(new ProcessStartInfo(launcher){UseShellExecute=true,WorkingDirectory=folder});
            Append("Game launched. LibertyLink will auto-join once the playable story world is stable. F10 opens multiplayer; F11 is the manual join shortcut.");
        } catch(OperationCanceledException){Append("Join attempt cancelled before GTA IV was started.");}
        catch(Exception e){Append("PLAY cancelled: "+e.Message);}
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
        }catch(Exception e){Append("Network detection: "+e.Message);}
    }
    async Task Discover() {
        if(!scan.Enabled)return;
        scan.Enabled=false;
        try{
            var(ip,_)=Endpoint();
            var results=JsonSerializer.Deserialize<Server[]>(await Query("discover","--target",ip),JsonOptions)??[];
            servers.Items.Clear();servers.Items.AddRange(results);
            Append(results.Length==0?"No reachable servers found. Check firewall or virtual LAN.":$"Found {results.Length} LAN servers.");
        }catch(Exception e){Append(e.Message);}finally{scan.Enabled=true;}
    }
}
