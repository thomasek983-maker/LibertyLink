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
    [STAThread] static int Main(string[] args) {
        if(args.Length==0){ApplicationConfiguration.Initialize();Application.Run(new Launcher());return 0;}
        // The dashboard may invoke only this fixed LAN bridge. No Community
        // profile, credentials, arbitrary command or URL is admitted here.
        if(args is ["--tauri-lan-probe"]){
            Console.WriteLine(WindowsDashboardBridge.Protocol);Console.Out.Flush();return 0;
        }
        try {
            var command=WindowsDashboardBridge.Parse(args);
            if(command.Action=="status"){
                string payload=Path.Combine(AppContext.BaseDirectory,"payload");
                WindowsDashboardBridge.Write(new {state=WindowsDashboardBridge.InspectGame(command.GameFolder,payload)});return 0;
            }
            if(command.Action=="install"){
                using var guard=WindowsDashboardBridge.ExclusiveOperation();
                string payload=Path.Combine(AppContext.BaseDirectory,"payload");
                WindowsDashboardBridge.VerifyPayloadManifest(payload);
                GameInstall.EnsureClosed();
                GameInstall.Install(command.GameFolder,payload);
                if(!GameInstall.Current(command.GameFolder,payload))throw new IOException("Module verification failed.");
                WindowsDashboardBridge.Write(new {ok=true,message="Current module verified."});return 0;
            }
            // Keep the original launcher message pump, game-request handling,
            // diagnostics and exact Play() implementation. Never show a second UI.
            ApplicationConfiguration.Initialize();
            using var launcher=new Launcher(command);
            Application.Run(launcher);
            return launcher.DashboardBridgeExitCode;
        }catch(Exception e){WindowsDashboardBridge.Write(new {ok=false,message=e.Message});return 1;}
    }
}
internal sealed partial class Launcher:Form {
    readonly TextBox game=new(), host=new(), port=new(), log=new(), nickname=new();
    readonly TextBox serverName=new(){Text="LibertyLink Session",MaxLength=32};
    readonly string nicknameFile=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"LibertyLink","nickname.txt");
    readonly Label state=new();
    readonly ListBox servers=new();
    readonly ComboBox bind=new(){DropDownStyle=ComboBoxStyle.DropDownList};
    Button install=null!, remove=null!, play=null!, browse=null!, detect=null!, scan=null!, start=null!, stop=null!, diag=null!, cancel=null!;
    CancellationTokenSource? launchCts;
    FileStream? gameLaunchLease;
    Process? server;
    string serverEndpoint="", requestPath="", requestToken="", requestBind="";
    int requestPort;
    readonly System.Windows.Forms.Timer requestTimer=new(){Interval=500};
    readonly LauncherDiagnostics? structuredDiagnostics = LauncherDiagnostics.CreateForCurrentUser();
    readonly System.Windows.Forms.Timer structuredDiagnosticTimer = new(){Interval=15000};
    bool working, launching, scanning, loadingInterfaces, serverStopping, closing;
    int refreshGeneration;
    bool gameProcessRunning;
    long launchPendingUntil, nextProcessCheck;
    bool GameActive=>gameProcessRunning||Environment.TickCount64<launchPendingUntil;
    readonly System.Windows.Forms.Timer gamePathTimer=new(){Interval=400};
    readonly string payload=Path.Combine(AppContext.BaseDirectory,"payload");
    record Server(string Ip,int Port,int Players,int Cap,long PingMs,string? Name=null) {
        public string? AdvertisedName=>LauncherRelayLifetime.ValidName(Name)?Name:null;
        public override string ToString()=>$"{AdvertisedName??"LAN session"}      {Ip}:{Port}       {Players}/{Cap} players      {PingMs} ms";
    }
    record InterfaceAddress(string Name,string Ip){public override string ToString()=>$"{Ip} — {Name}";}
    record PortDiagnostic(bool Ok,long LatencyMs,string? Error);
    record NetworkDiagnostic(string Protocol,PortDiagnostic GamePort,PortDiagnostic DiscoveryPort,bool Success,string[]? Recommendations);
    static readonly JsonSerializerOptions JsonOptions=new(){PropertyNameCaseInsensitive=true};
    static readonly Color Bg=Color.FromArgb(22,23,25), Surface=Color.FromArgb(36,38,41), Ink=Color.FromArgb(245,245,240), Accent=Color.FromArgb(250,189,64);
    private readonly WindowsDashboardBridge.Command? dashboardBridge;
    internal int DashboardBridgeExitCode {get;private set;}=1;
    public Launcher(WindowsDashboardBridge.Command? dashboardBridge=null) {
        this.dashboardBridge=dashboardBridge;
        Text="LibertyLink";
        Width=1360; Height=900; MinimumSize=new Size(1120,720);
        StartPosition=FormStartPosition.CenterScreen;
        BackColor=DashboardTheme.Background; ForeColor=DashboardTheme.Text;
        Font=new Font("Segoe UI",10);
        bool cz=System.Globalization.CultureInfo.CurrentUICulture.TwoLetterISOLanguageName=="cs";
        var langFile=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"LibertyLink","ui-language.txt");
        try { if(File.Exists(langFile))cz=File.ReadAllText(langFile).Trim()=="cs"; } catch(IOException) {}
        BuildDashboard(cz);
        gamePathTimer.Tick+=(_,_)=>{gamePathTimer.Stop();RefreshState();};
        game.TextChanged+=(_,_)=>{refreshGeneration++;gamePathTimer.Stop();gamePathTimer.Start();RefreshControls();};
        host.TextChanged+=(_,_)=>RefreshControls();
        port.TextChanged+=(_,_)=>RefreshControls();
        nickname.TextChanged+=(_,_)=>RefreshControls();
        serverName.TextChanged+=(_,_)=>RefreshControls();
        bind.SelectedIndexChanged+=(_,_)=>RefreshControls();
        requestTimer.Tick+=(_,_)=>{UpdateGameRunning();PollGameRequest();};
        RefreshControls();
        structuredDiagnosticTimer.Tick += async (_,_) => { if(structuredDiagnostics is not null) await structuredDiagnostics.TickAsync(); };
        FormClosing+=(_,e)=>{
            if(working){if(launching)CancelPlay();e.Cancel=true;Append("Wait for the current operation before closing.");return;}
            closing=true;requestTimer.Stop();gamePathTimer.Stop();structuredDiagnosticTimer.Stop();
            structuredDiagnostics?.Dispose();ClearGameRequest();StopServer();
        };
        FormClosed+=(_,_)=>{gameLaunchLease?.Dispose();requestTimer.Dispose();gamePathTimer.Dispose();structuredDiagnosticTimer.Dispose();};
        if(dashboardBridge is null) {
            Shown+=async (_,_)=>{FitInitialWindow();requestTimer.Start();structuredDiagnosticTimer.Start();UpdateGameRunning();await DetectGameAsync();await Discover();};
        }else{
            // The Tauri dashboard is the sole visible window. The existing
            // WinForms engine runs privately to service the native game's menu.
            ShowInTaskbar=false;Opacity=0;
            Shown+=async (_,_)=>await RunDashboardBridge(dashboardBridge);
            requestTimer.Tick+=(_,_)=>{
                if(DashboardBridgeExitCode==0&&!GameActive&&!working)Close();
            };
        }
    }
    TableLayoutPanel Row(params Control[] controls)=>LauncherLayout.Row(controls);
    bool ValidPort => int.TryParse(port.Text,out int n)&&n>=1024&&n<=65535;
    bool HasInterface => bind.SelectedItem is InterfaceAddress local &&
        IPAddress.TryParse(local.Ip,out var ip)&&ip.AddressFamily==AddressFamily.InterNetwork&&!IPAddress.IsLoopback(ip);
    bool ServerRunning {
        get { try {return server is {HasExited:false};} catch(InvalidOperationException){return false;} }
    }
    bool ValidEndpoint { get {try {Endpoint();return true;}catch(ArgumentException){return false;}} }
    LauncherControlAvailability Availability => new(new LauncherInputs(working,launching&&launchCts?.IsCancellationRequested!=true,closing,scanning,loadingInterfaces,
        HasInterface,ValidPort,ValidEndpoint,!string.IsNullOrWhiteSpace(game.Text),GameInstall.ValidNickname(nickname.Text),
        ServerRunning,serverStopping,servers.SelectedItem is Server,jumpInServers?.SelectedItem is Server,GameActive));
    void SetWorking(bool busy,bool preparingLaunch=false){
        working=busy;launching=busy&&preparingLaunch;RefreshControls();
    }
    void BrowseGame(){
        if(!Availability.ChooseGame)return;
        using var dialog = new FolderBrowserDialog();
        if(dialog.ShowDialog(this)==DialogResult.OK){game.Text=GameInstall.Normalize(dialog.SelectedPath);RefreshState();}
    }
    async void DetectGame(){await DetectGameAsync();}
    async Task DetectGameAsync(){
        if(!Availability.ChooseGame)return;
        SetWorking(true);
        try{game.Text=await Task.Run(GameInstall.Detect)??"";RefreshState();}
        catch(Exception e){Append("Game detection: "+e.Message);}
        finally{SetWorking(false);}
    }
    void UpdateGameRunning(){
        long now=Environment.TickCount64;
        if(closing||now<nextProcessCheck)return;
        nextProcessCheck=now+1000;
        bool wasRunning=gameProcessRunning;
        bool activeBefore=wasRunning||launchPendingUntil!=0;
        try{
            var processes=Process.GetProcessesByName("GTAIV");
            gameProcessRunning=processes.Length!=0;
            foreach(var process in processes)process.Dispose();
        }catch{ /* EnsureClosed remains the final launch/maintenance gate. */ }
        if(gameProcessRunning||now>=launchPendingUntil)launchPendingUntil=0;
        if(!GameActive&&gameLaunchLease is not null){gameLaunchLease.Dispose();gameLaunchLease=null;}
        if(wasRunning&&!gameProcessRunning)ClearGameRequest();
        if(activeBefore!=GameActive)RefreshControls();
    }
    void InstallMod(){if(!Availability.MaintainGame)return;var folder=game.Text;Run(()=>GameInstall.Install(folder,payload));}
    void RemoveMod(){
        if(!Availability.MaintainGame)return;
        if(MessageBox.Show(this,dashboardCzech?"Odebrat pouze soubory nainstalované LibertyLinkem?":"Remove only files recorded as installed by LibertyLink?",
            "Uninstall",MessageBoxButtons.YesNo,MessageBoxIcon.Warning)!=DialogResult.Yes)return;
        var folder=game.Text;Run(()=>GameInstall.Remove(folder));
    }
    void SaveLanguagePreference(bool cz){
        var langFile=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"LibertyLink","ui-language.txt");
        try{
            Directory.CreateDirectory(Path.GetDirectoryName(langFile)!);
            File.WriteAllText(langFile,cz?"cs":"en");
            MessageBox.Show(this,cz?"Jazyk se změní po novém spuštění launcheru a hry.":"Restart the launcher and game to apply the language.",
                cz?"Jazyk uložen":"Language saved",MessageBoxButtons.OK,MessageBoxIcon.Information);
        }catch(Exception e){Append(e.Message);}
    }
    void ExportDiagnostics(){
            using var dialog = new SaveFileDialog { FileName = "LibertyLink-diagnostics.txt" };
            if (dialog.ShowDialog(this) != DialogResult.OK) return;
            var report = new System.Text.StringBuilder(log.Text);
            try
            {
                string folder = GameInstall.Normalize(game.Text);
                report.AppendLine("Current module verified: " + GameInstall.Current(folder, payload));
                foreach (string name in new[] { "iv-coop.asi", "iv-coop.log", "iv-coop.previous.log" })
                {
                    string file = Path.Combine(folder, "plugins", name);
                    if (!File.Exists(file)) { report.AppendLine(name + ": missing"); continue; }
                    if (name.EndsWith(".asi")) report.AppendLine(name + " SHA-256: " + GameInstall.Hash(file));
                    else
                    {
                        using var stream = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
                        if (stream.Length > 100000) stream.Seek(-100000, SeekOrigin.End);
                        using var reader = new StreamReader(stream);
                        report.AppendLine("\n--- " + name + " ---").AppendLine(reader.ReadToEnd());
                    }
                }
            }
            catch (Exception e) { report.AppendLine("Game diagnostics: " + e.Message); }
            File.WriteAllText(dialog.FileName, report.ToString());
            Append(dashboardCzech ? "Diagnostika exportována." : "Diagnostics exported.");
    }
    void Append(string s) {
        if(closing||IsDisposed||Disposing)return;
        if(InvokeRequired){try{BeginInvoke(new Action(()=>Append(s)));}catch(InvalidOperationException){}return;}
        if(log.TextLength>80000)log.Text=log.Text[^60000..];
        log.AppendText(s+Environment.NewLine);
        dashboardStatus.Text=s.Length>118?s[..115]+"...":s;
    }
    async void RefreshState() {
        int generation=++refreshGeneration;
        string folder=game.Text;
        if(string.IsNullOrWhiteSpace(folder)){SetDashboardGameStatus("No verified install");RefreshControls();return;}
        try {
            var result=await Task.Run(()=>{
                string verified=WindowsDashboardBridge.InspectGame(folder,payload);
                string message=verified switch {
                    "current"=>"Current module verified — LLN3",
                    "updateRequired"=>"Update required — old module",
                    "installRequired"=>"Compatible game — install required",
                    "unsupportedGame"=>"Unsupported GTA IV version",
                    "repairRequired"=>"Repair required — installation changed",
                    "bridgeUnavailable"=>"Launcher payload unavailable or invalid",
                    _=>"No verified install"
                };
                string? hash=verified is "current" or "updateRequired" or "installRequired"?GameInstall.Check(folder):null;
                return (hash,message);
            });
            if(closing||IsDisposed||generation!=refreshGeneration)return;
            SetDashboardGameStatus(result.message);if(result.hash is not null)Append("GTAIV.exe SHA-256: "+result.hash);
        } catch(Exception e){
            if(closing||IsDisposed||generation!=refreshGeneration)return;
            SetDashboardGameStatus("No verified install");Append(e.Message);
        }
        finally {if(generation==refreshGeneration&&!closing)RefreshControls();}
    }
    async void Run(Action operation) {
        if(working||closing)return;
        SetWorking(true);
        try {await Task.Run(()=>{using var exclusive=WindowsDashboardBridge.ExclusiveOperation();operation();});Append("Operation completed.");}
        catch(Exception e){structuredDiagnostics?.ReportFailure(ReportPhase.ModuleMaintenance);Append(e.Message);}
        finally {SetWorking(false);if(!closing)RefreshState();}
    }
    (string,int) Endpoint() {
        if(!IPAddress.TryParse(host.Text,out var ip)||ip.AddressFamily!=AddressFamily.InterNetwork || !int.TryParse(port.Text,out int n)||n<1024||n>65535)throw new ArgumentException("Invalid host IPv4 or port.");
        byte[] b=ip.GetAddressBytes();
        if(!(b[0]==10||b[0]==127||(b[0]==172&&b[1]>=16&&b[1]<=31)||(b[0]==192&&b[1]==168)||(b[0]==169&&b[1]==254)||(b[0]==100&&b[1]>=64&&b[1]<=127)))throw new ArgumentException("Trusted LAN only.");
        return(ip.ToString(),n);
    }
    void StartServer() {
        if(!Availability.Host)return;
        if(bind.SelectedItem is not InterfaceAddress local || IPAddress.IsLoopback(IPAddress.Parse(local.Ip)))
            throw new IOException("Choose an eligible non-loopback local IPv4 interface before hosting.");
        host.Text=local.Ip;
        var(ip,n)=Endpoint();StartServerAt(ip,n);
    }
    bool CurrentRelay(Process instance)=>ReferenceEquals(server,instance)&&ServerRunning&&!serverStopping&&!closing;
    void RelayExited(Process instance){
        if(closing||IsDisposed||Disposing)return;
        if(InvokeRequired){try{BeginInvoke(new Action(()=>RelayExited(instance)));}catch(InvalidOperationException){}return;}
        if(!ReferenceEquals(server,instance))return;
        server=null;serverEndpoint="";serverStopping=false;
        instance.Dispose();SetDashboardHostStatus("OFFLINE",false);RefreshControls();
        Append("LAN server stopped.");
    }
    void StartServerAt(string ip,int n) {
        if(closing)return;
        if(serverStopping)throw new IOException("Local relay is still stopping; retry shortly.");
        if(IPAddress.IsLoopback(IPAddress.Parse(ip)))throw new IOException("Loopback cannot be used for Host LAN.");
        if(n==27891)throw new IOException("Game port must be distinct from LAN discovery UDP 27891.");
        if(!LauncherRelayLifetime.ValidName(serverName.Text))throw new IOException("Choose a 1–32 character private LAN display name.");
        string address=$"{ip}:{n}";
        if(ServerRunning){if(serverEndpoint!=address)throw new IOException("Another local server is already running on "+serverEndpoint);return;}
        server?.Dispose();server=null;serverEndpoint="";
        var psi=LauncherRelayLifetime.StartInfo(Path.Combine(AppContext.BaseDirectory,"LibertyLink-Server.exe"),ip,n,serverName.Text);
        var instance=new Process{StartInfo=psi,EnableRaisingEvents=true};
        instance.OutputDataReceived+=(_,e)=>{if(e.Data!=null)Append(e.Data);};
        instance.ErrorDataReceived+=(_,e)=>{if(e.Data!=null)Append(e.Data);};
        instance.Exited+=(_,_)=>RelayExited(instance);
        try{
            if(!instance.Start())throw new IOException("Server did not start.");
            server=instance;serverEndpoint=address;
            SetDashboardHostStatus("STARTING",false);RefreshControls();
            instance.BeginOutputReadLine();instance.BeginErrorReadLine();
            if(instance.HasExited){RelayExited(instance);return;}
        }catch{
            if(ReferenceEquals(server,instance)){try{LauncherRelayLifetime.Stop(instance);}catch{}server=null;serverEndpoint="";}
            instance.Dispose();SetDashboardHostStatus("OFFLINE",false);RefreshControls();throw;
        }
        _=Discover();
        _=VerifyServerAsync(instance,ip,n);
    }
    void StopServer(){
        if(server is not Process instance)return;
        try{
            if(!ServerRunning){RelayExited(instance);return;}
            serverStopping=true;SetDashboardHostStatus("STOPPING",false);RefreshControls();
            LauncherRelayLifetime.Stop(instance);
        }catch(Exception e){serverStopping=false;Append(e.Message);RefreshControls();}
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
    async Task VerifyServerAsync(Process instance,string ip,int port) {
        for(int attempt=1;attempt<=3;attempt++) {
            if(!CurrentRelay(instance))return;
            try {
                var report=await Diagnose(ip,port,500);
                if(!CurrentRelay(instance))return;
                ShowDiagnostics(report);
                if(report.Success&&report.Protocol=="LLN3"){SetDashboardHostStatus("ONLINE",true);Append("Host LAN verified on both UDP ports.");return;}
            } catch(Exception e){if(!CurrentRelay(instance))return;Append($"Host verification attempt {attempt}: {e.Message}");}
            if(attempt<3)await Task.Delay(300);
        }
        if(!CurrentRelay(instance))return;
        SetDashboardHostStatus("CHECK",false);
        structuredDiagnostics?.ReportFailure(ReportPhase.RelayVerification);
        Append("Host started, but UDP verification failed. Check the firewall and Diagnostics.");
    }
    void CancelPlay() {
        if(launchCts is null||launchCts.IsCancellationRequested)return;
        launchCts.Cancel();RefreshControls();
        Append("Join cancellation requested; waiting for the current bounded UDP check to finish.");
    }
    async void PrepareGuestSaves(bool cz) {
        if (!Availability.SaveCopy) return;
        var confirmation = MessageBox.Show(this,
            cz ? "Potvrďte až po vypnutí cloudových savů ve Steamu i Rockstar Games Launcheru. Vytvoří se jen oddělená kopie. Hra se nespustí."
               : "Confirm only after disabling cloud saves in both Steam and Rockstar Games Launcher. This prepares a separate copy and does not start GTA IV.",
            cz ? "Příprava savů hosta" : "Prepare guest saves", MessageBoxButtons.YesNo, MessageBoxIcon.Information, MessageBoxDefaultButton.Button2);
        if (confirmation != DialogResult.Yes) return;
        SetWorking(true);
        try {
            string gameFolder=game.Text;
            var result=await Task.Run(()=>{
                var draft=WindowsGuestSession.PrepareForCurrentUser(true);
                // Read-only assessment of the user's selected, still-owned executable.
                // Any failure only limits the candidate isolation preflight.
                WindowsSaveImportAssessment? audit=null;
                if(!string.IsNullOrWhiteSpace(gameFolder)){
                    try{GameInstall.Check(gameFolder);audit=WindowsSaveImportAudit.InspectFile(Path.Combine(GameInstall.Normalize(gameFolder),"GTAIV.exe"));}
                    catch(Exception){/* No reliable audit, never claim isolation. */}
                }
                return(draft,audit);
            });
            var draft=result.draft;
            string auditText=result.audit?.Describe(cz)??(cz?"Statický audit není dostupný.":"Static import audit unavailable.");
            MessageBox.Show(this,
                (cz ? $"Ověřená oddělená složka Documents ({draft.SlotCount} savů). Hra ji zatím nepoužívá. Běžné připojení stále používá vaše místní savy.\n"
                    : $"Verified separate Documents tree ({draft.SlotCount} saves). The game does not yet use it. Ordinary joining still uses your local saves.\n")+
                draft.DocumentsDirectory+"\n\n"+auditText,
                cz ? "Příprava izolované složky" : "Guest isolation preflight");
        } catch(Exception e) { structuredDiagnostics?.ReportFailure(ReportPhase.SaveSnapshot);Append(e.Message); }
        finally { SetWorking(false); }
    }

    bool IsLocalHost(string ip,int port) => ServerRunning && !serverStopping && serverEndpoint==$"{ip}:{port}";

    async void Play()=>await PlayCore();
    private async Task<(bool Ok,string Message)> PlayCore() {
        if(!Availability.Play)return(false,"Game, LAN address and network interface must all be ready.");
        SetWorking(true,true);
        launchCts?.Dispose();launchCts=new CancellationTokenSource();
        var cancellationToken=launchCts.Token;
        ReportPhase reportPhase = ReportPhase.Preflight;
        bool requestReplaced=false;
        FileStream? exclusive=null;
        try {
            exclusive=WindowsDashboardBridge.ExclusiveOperation();
            string playerName=nickname.Text;
            if(!GameInstall.ValidNickname(playerName))throw new IOException("Nickname: up to 24 ASCII letters, digits, interior spaces, - or _.");
            var(ip,n)=Endpoint();
            if(bind.SelectedItem is not InterfaceAddress local||!HasInterface)
                throw new IOException("No eligible local IPv4 interface is selected. Refresh the interface list and retry.");
            string localBind=local.Ip;
            WindowsDashboardBridge.VerifyPayloadManifest(payload);
            GameInstall.EnsureClosed();
            string folder=GameInstall.Normalize(game.Text);
            reportPhase = ReportPhase.ModuleMaintenance;
            await Task.Run(()=>{
                cancellationToken.ThrowIfCancellationRequested();
                if(!GameInstall.Current(folder,payload)){Append("Updating game module before launch.");GameInstall.Install(folder,payload);}
                if(!GameInstall.Current(folder,payload))throw new IOException("Current game module not verified; launch cancelled.");
            },cancellationToken);
            reportPhase = ReportPhase.Preflight;
            cancellationToken.ThrowIfCancellationRequested();
            WindowsDashboardBridge.VerifyPayloadManifest(payload);
            Append("Verified GTA IV 1.2.0.59 and current ASI payload.");
            var report=await Diagnose(ip,n,1200,cancellationToken);
            cancellationToken.ThrowIfCancellationRequested();
            ShowDiagnostics(report);
            if(!report.Success||report.Protocol!="LLN3")throw new IOException("Preflight failed. GTA IV was not started; fix the diagnostics above and retry.");
            Append("Preflight passed. Preparing automatic join after the story world is stable.");
            Append(WindowsGuestSession.DescribeSaveMode(IsLocalHost(ip,n), Environment.GetEnvironmentVariable("LLMP_UI_LANGUAGE")=="cs"));
            reportPhase = ReportPhase.SaveSnapshot;
            GameInstall.EnsureClosed();
            var snapshot=await Task.Run(WindowsSaveBackup.CreateForCurrentUser,cancellationToken);
            cancellationToken.ThrowIfCancellationRequested();
            GameInstall.EnsureClosed();
            Append(snapshot.Count>0?$"Local story-save snapshot verified ({snapshot.Count} slots).":"No existing Complete Edition story save slots to back up.");
            reportPhase = ReportPhase.GameLaunch;
            ClearGameRequest();requestReplaced=true;
            string token=Guid.NewGuid().ToString("N");
            cancellationToken.ThrowIfCancellationRequested();
            GameInstall.Configure(folder,ip,n,localBind,token,playerName);
            // On for both windows; the dashboard can turn it off.
            bool sharedWorld=dashboardBridge?.SharedWorld??true;
            if(!GameInstall.SetSharedWorld(folder,sharedWorld))Append("plugins/llmp-qa.txt was made by hand and is used as it is.");
            else Append(sharedWorld?"Shared world is ON for this game start.":"Shared world is OFF for this game start.");
            try{Directory.CreateDirectory(Path.GetDirectoryName(nicknameFile)!);File.WriteAllText(nicknameFile,playerName);}catch(IOException){}
            requestToken=token;requestBind=localBind;requestPort=n;
            requestPath=Path.Combine(folder,"plugins","llmp-menu-request-"+token+".txt");
            var launcher=Path.Combine(folder,"PlayGTAIV.exe");
            if(!File.Exists(launcher)) launcher=Path.Combine(folder,"GTAIV.exe");
            structuredDiagnostics?.ArmNativeLog(folder);
            using var launchedProcess=Process.Start(new ProcessStartInfo(launcher){UseShellExecute=true,WorkingDirectory=folder});
            if(launchedProcess is null)throw new IOException("GTA IV launch did not return a process.");
            launchPendingUntil=Environment.TickCount64+30000;
            // Keep the cross-process lock through the launch handoff and
            // while GTA IV runs. This also covers Steam's delayed game start.
            gameLaunchLease=exclusive;exclusive=null;
            Append("Game launched. LibertyLink will auto-join once the playable story world is stable. F10 opens multiplayer; F11 is the manual join shortcut.");
            return(true,"GTA IV launch requested after verified module, network and local story-save snapshot.");
        } catch(OperationCanceledException){if(requestReplaced)ClearGameRequest();Append("Join attempt cancelled before GTA IV was started.");return(false,"Join cancelled.");}
        catch(Exception e){if(requestReplaced)ClearGameRequest();structuredDiagnostics?.ReportFailure(reportPhase);Append("PLAY cancelled: "+e.Message);return(false,e.Message);}
        finally {exclusive?.Dispose();launchCts?.Dispose();launchCts=null;SetWorking(false);RefreshState();}
    }
    async Task RunDashboardBridge(WindowsDashboardBridge.Command command){
        try {
            // Validate packaged resources before touching the requested game.
            WindowsDashboardBridge.VerifyPayloadManifest(payload);
            game.Text=command.GameFolder;host.Text=command.Host;port.Text=command.Port.ToString();
            if(command.Action=="community"){
                gamePathTimer.Stop();
                Environment.SetEnvironmentVariable("LLMP_UI_LANGUAGE",command.Language);
                await RunCommunityDashboardAsync(command.Language=="cs");
                Close();return;
            }
            nickname.Text=command.Nickname;
            gamePathTimer.Stop();
            Environment.SetEnvironmentVariable("LLMP_UI_LANGUAGE",command.Language);
            UpdateGameRunning();
            await LoadInterfaces();
            var selected=bind.Items.Cast<InterfaceAddress>().FirstOrDefault(x=>x.Ip==command.Bind);
            if(selected is null)throw new IOException("Selected LAN interface is no longer available.");
            bind.SelectedItem=selected;
            // Do not start a relay automatically or switch to another interface.
            var result=await PlayCore();
            DashboardBridgeExitCode=result.Ok?0:1;
            WindowsDashboardBridge.Write(new {ok=result.Ok,message=result.Message});
            if(result.Ok)requestTimer.Start();
            else Close();
        }catch(Exception e){WindowsDashboardBridge.Write(new {ok=false,message=e.Message});Close();}
    }
    void ClearGameRequest(){
        if(!string.IsNullOrEmpty(requestPath)){try{if(File.Exists(requestPath))File.Delete(requestPath);}catch(Exception e){Append(e.Message);}}
        requestPath=requestToken=requestBind="";
    }
    void PollGameRequest(){
        if(closing||working||string.IsNullOrEmpty(requestPath)||!File.Exists(requestPath))return;
        try{
            if(new FileInfo(requestPath).Length>512){File.Delete(requestPath);return;}
            string[] lines=File.ReadAllLines(requestPath);
            File.Delete(requestPath);
            if(lines.Length<2||lines[0]!=requestToken)return;
            if(dashboardBridge is not null && (lines[1] is "host" or "stop")){
                // Only authenticated LAN menu messages from the existing
                // request token are relayed to the dashboard's single relay owner.
                WindowsDashboardBridge.Write(new {menu=lines[1],bind=requestBind,port=requestPort});
                return;
            }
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
        if(loadingInterfaces||closing||working)return;
        loadingInterfaces=true;RefreshControls();
        try{
            string? prior=(bind.SelectedItem as InterfaceAddress)?.Ip;
            var addresses=JsonSerializer.Deserialize<InterfaceAddress[]>(await Query("interfaces"),JsonOptions)??[];
            if(closing||IsDisposed)return;
            bind.Items.Clear();bind.Items.AddRange(addresses);
            int selected=Array.FindIndex(addresses,a=>a.Ip==prior);
            if(bind.Items.Count>0)bind.SelectedIndex=selected>=0?selected:0;
            else Append("No eligible non-loopback local IPv4 interface found; refresh after joining your LAN.");
        }catch(Exception e){structuredDiagnostics?.ReportFailure(ReportPhase.NetworkDiscovery);Append("Network detection: "+e.Message);}
        finally{loadingInterfaces=false;RefreshControls();}
    }
    async Task Discover() {
        if(!Availability.Scan)return;
        scanning=true;RefreshControls();
        try{
            await LoadInterfaces();
            if(closing||IsDisposed)return;
            var args=new List<string>{"discover"};
            if(IPAddress.TryParse(host.Text,out var target)&&target.AddressFamily==AddressFamily.InterNetwork){
                byte[] b=target.GetAddressBytes();
                if(b[0]==10||b[0]==127||(b[0]==172&&b[1]>=16&&b[1]<=31)||(b[0]==192&&b[1]==168)||(b[0]==169&&b[1]==254)||(b[0]==100&&b[1]>=64&&b[1]<=127))
                    args.AddRange(new[]{"--target",target.ToString()});
            }
            var results=JsonSerializer.Deserialize<Server[]>(await Query(args.ToArray()),JsonOptions)??[];
            if(closing||IsDisposed)return;
            servers.Items.Clear();servers.Items.AddRange(results);
            servers.ClearSelected();
            SetDashboardServerCount(results.Length);
            Append(results.Length==0?"No reachable servers found. Check firewall or virtual LAN.":$"Found {results.Length} LAN servers.");
        }catch(Exception e){structuredDiagnostics?.ReportFailure(ReportPhase.NetworkDiscovery);Append(e.Message);}
        finally{scanning=false;RefreshControls();}
    }
}
