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
        Text="LibertyLink"; Width=1380; Height=900; MinimumSize=new Size(1180,760);
        StartPosition=FormStartPosition.CenterScreen; BackColor=Bg; ForeColor=Ink; Font=new Font("Segoe UI",10);
        bool cz=System.Globalization.CultureInfo.CurrentUICulture.TwoLetterISOLanguageName=="cs";
        var langFile=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),"LibertyLink","ui-language.txt");
        try { if(File.Exists(langFile))cz=File.ReadAllText(langFile).Trim()=="cs"; } catch(IOException) {}
        Environment.SetEnvironmentVariable("LLMP_UI_LANGUAGE",cz?"cs":"en");

        nickname.Dock=DockStyle.Fill; nickname.BackColor=Surface; nickname.ForeColor=Ink; nickname.MaxLength=24;
        nickname.PlaceholderText=cz?"Přezdívka":"Nickname";
        try { if(File.Exists(nicknameFile)){var value=File.ReadAllText(nicknameFile);if(GameInstall.ValidNickname(value))nickname.Text=value;} } catch(IOException) {}
        game.Dock=DockStyle.Fill; game.BackColor=Surface; game.ForeColor=Ink;
        game.PlaceholderText=cz?"Složka GTA IV":"GTA IV game folder";
        browse=Btn(cz?"Vybrat":"Browse",()=>{using var f=new FolderBrowserDialog();if(f.ShowDialog()==DialogResult.OK){game.Text=GameInstall.Normalize(f.SelectedPath);RefreshState();}});
        detect=Btn(cz?"Najít":"Detect",()=>{game.Text=GameInstall.Detect()??"";RefreshState();});
        install=Btn(cz?"Instalovat / opravit":"Install / Repair",()=>{var folder=game.Text;Run(()=>GameInstall.Install(folder,payload));});
        remove=Btn(cz?"Odinstalovat mod":"Uninstall mod",()=>{if(MessageBox.Show(cz?"Odebrat pouze soubory nainstalované LibertyLinkem?":"Remove only files recorded as installed by LibertyLink?","Uninstall",MessageBoxButtons.YesNo)==DialogResult.Yes){var folder=game.Text;Run(()=>GameInstall.Remove(folder));}});
        state.Dock=DockStyle.Fill; state.TextAlign=ContentAlignment.MiddleLeft; state.ForeColor=Accent;
        host.Text="127.0.0.1"; host.Dock=DockStyle.Fill; host.BackColor=Surface; host.ForeColor=Ink;
        port.Text="27890"; port.Width=90; port.BackColor=Surface; port.ForeColor=Ink;
        start=Btn(cz?"Hostovat LAN":"Host LAN",StartServer); stop=Btn(cz?"Ukončit LAN":"Stop LAN",StopServer);
        play=Btn(cz?"HRÁT / PŘIPOJIT SE":"PLAY / JOIN",Play); play.BackColor=Accent; play.ForeColor=Bg;
        play.FlatAppearance.BorderSize=0; play.Font=new Font(Font,FontStyle.Bold);
        play.FlatAppearance.MouseOverBackColor=Color.FromArgb(255,209,111); play.FlatAppearance.MouseDownBackColor=Color.FromArgb(219,155,42);
        cancel=Btn(cz?"Zrušit":"Cancel",CancelPlay); cancel.Enabled=false;
        bind.Dock=DockStyle.Fill; bind.BackColor=Surface; bind.ForeColor=Ink;
        scan=Btn(cz?"Obnovit servery":"Refresh servers",()=>_ = Discover());
        servers.Dock=DockStyle.Fill; servers.BackColor=Surface; servers.ForeColor=Ink;
        servers.BorderStyle=BorderStyle.None;
        servers.SelectedIndexChanged+=(_,_)=>{if(servers.SelectedItem is Server s){host.Text=s.Ip;port.Text=s.Port.ToString();Play();}};
        servers.DoubleClick+=(_,_)=>{if(servers.SelectedItem is Server s){host.Text=s.Ip;port.Text=s.Port.ToString();try{Play();}catch(Exception e){Append(e.Message);}}};
        log.Multiline=true; log.ReadOnly=true; log.ScrollBars=ScrollBars.Vertical; log.Dock=DockStyle.Fill;
        log.BackColor=Surface; log.ForeColor=Ink; log.Font=new Font("Consolas",9);

        diag=Btn(cz?"Exportovat diagnostiku":"Export diagnostics",()=>{using var d=new SaveFileDialog{FileName="LibertyLink-diagnostics.txt"};if(d.ShowDialog()==DialogResult.OK){
            var report=new StringBuilder(log.Text);
            try {
                string folder=GameInstall.Normalize(game.Text);
                report.AppendLine("Current module verified: "+GameInstall.Current(folder,payload));
                foreach(string name in new[]{"iv-coop.asi","iv-coop.log","iv-coop.previous.log"}){
                    string file=Path.Combine(folder,"plugins",name);
                    if(!File.Exists(file)){report.AppendLine(name+": missing");continue;}
                    if(name.EndsWith(".asi"))report.AppendLine(name+" SHA-256: "+GameInstall.Hash(file));
                    else {using var stream=new FileStream(file,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete);if(stream.Length>100000)stream.Seek(-100000,SeekOrigin.End);using var reader=new StreamReader(stream);report.AppendLine("\n--- "+name+" ---").AppendLine(reader.ReadToEnd());}
                }
            }catch(Exception e){report.AppendLine("Game diagnostics: "+e.Message);}
            File.WriteAllText(d.FileName,report.ToString());
        }});

        var language=new ComboBox{DropDownStyle=ComboBoxStyle.DropDownList,Width=130,BackColor=Surface,ForeColor=Ink};
        language.Items.AddRange(new object[]{"Čeština","English"}); language.SelectedIndex=cz?0:1;
        language.SelectedIndexChanged+=(_,_)=>{
            try { Directory.CreateDirectory(Path.GetDirectoryName(langFile)!); File.WriteAllText(langFile,language.SelectedIndex==0?"cs":"en");
                MessageBox.Show(language.SelectedIndex==0?"Jazyk se změní po novém spuštění launcheru a hry.":"Restart the launcher and game to apply the language.");
            } catch(Exception e){Append(e.Message);}
        };

        var shell=new TableLayoutPanel{Dock=DockStyle.Fill,ColumnCount=2,RowCount=1,Margin=new Padding(0),BackColor=Bg};
        shell.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute,232));
        shell.ColumnStyles.Add(new ColumnStyle(SizeType.Percent,100));
        Controls.Add(shell);

        var sidebar=new TableLayoutPanel{Dock=DockStyle.Fill,ColumnCount=1,RowCount=3,Padding=new Padding(18,22,18,16),BackColor=Color.FromArgb(12,13,15)};
        sidebar.RowStyles.Add(new RowStyle(SizeType.Absolute,105));
        sidebar.RowStyles.Add(new RowStyle(SizeType.Percent,100));
        sidebar.RowStyles.Add(new RowStyle(SizeType.Absolute,86));
        shell.Controls.Add(sidebar,0,0);

        var brand=new Panel{Dock=DockStyle.Fill,BackColor=Color.FromArgb(12,13,15)};
        var mark=new Label{Text="LL",BackColor=Accent,ForeColor=Bg,Font=new Font("Consolas",23,FontStyle.Bold),TextAlign=ContentAlignment.MiddleCenter,Bounds=new Rectangle(0,4,48,48)};
        var brandTitle=new Label{Text="LIBERTYLINK",ForeColor=Ink,Font=new Font("Segoe UI",15,FontStyle.Bold),Bounds=new Rectangle(60,4,145,28)};
        var brandSub=new Label{Text="LIBERTY CITY / MULTIPLAYER",ForeColor=Accent,Font=new Font("Consolas",7,FontStyle.Bold),Bounds=new Rectangle(60,31,155,20)};
        brand.Controls.Add(mark); brand.Controls.Add(brandTitle); brand.Controls.Add(brandSub); sidebar.Controls.Add(brand,0,0);

        var nav=new FlowLayoutPanel{Dock=DockStyle.Fill,FlowDirection=FlowDirection.TopDown,WrapContents=false,AutoScroll=true,BackColor=Color.FromArgb(12,13,15),Padding=new Padding(0,4,0,0)};
        sidebar.Controls.Add(nav,0,1);
        var footer=new Panel{Dock=DockStyle.Fill,BackColor=Color.FromArgb(12,13,15)};
        var footerStatus=new Label{Text=cz?"●  VÝVOJOVÁ VERZE 0.4.0":"●  DEVELOPMENT BUILD 0.4.0",ForeColor=Accent,Font=new Font("Consolas",8,FontStyle.Bold),Dock=DockStyle.Top,Height=24};
        var footerHint=new Label{Text=cz?"Původní svět GTA IV":"Original GTA IV world",ForeColor=Color.FromArgb(145,150,158),Font=new Font("Segoe UI",8),Dock=DockStyle.Top,Height=22};
        footer.Controls.Add(footerHint); footer.Controls.Add(footerStatus); sidebar.Controls.Add(footer,0,2);

        var main=new TableLayoutPanel{Dock=DockStyle.Fill,ColumnCount=1,RowCount=3,BackColor=Bg,Padding=new Padding(0)};
        main.RowStyles.Add(new RowStyle(SizeType.Absolute,78));
        main.RowStyles.Add(new RowStyle(SizeType.Percent,100));
        main.RowStyles.Add(new RowStyle(SizeType.Absolute,34));
        shell.Controls.Add(main,1,0);
        var topbar=new Panel{Dock=DockStyle.Fill,BackColor=Bg,Padding=new Padding(26,16,26,10)};
        var pageTitle=new Label{Text=cz?"DOMŮ":"HOME",ForeColor=Ink,Font=new Font("Segoe UI",19,FontStyle.Bold),Dock=DockStyle.Left,Width=360,TextAlign=ContentAlignment.MiddleLeft};
        var topStatus=new Label{Text="LOCAL / VIRTUAL LAN  •  LLN3",ForeColor=Accent,Font=new Font("Consolas",9,FontStyle.Bold),Dock=DockStyle.Right,Width=250,TextAlign=ContentAlignment.MiddleRight};
        topbar.Controls.Add(topStatus); topbar.Controls.Add(pageTitle); main.Controls.Add(topbar,0,0);
        var pageHost=new Panel{Dock=DockStyle.Fill,BackColor=Bg}; main.Controls.Add(pageHost,0,1);
        var statusbar=new Panel{Dock=DockStyle.Fill,BackColor=Color.FromArgb(12,13,15),Padding=new Padding(26,7,26,5)};
        var statusText=new Label{Text=cz?"Připraveno":"Ready",ForeColor=Color.FromArgb(145,150,158),Font=new Font("Consolas",8),Dock=DockStyle.Fill};
        statusbar.Controls.Add(statusText); main.Controls.Add(statusbar,0,2);

        var pages=new Dictionary<string,Panel>(StringComparer.OrdinalIgnoreCase);
        var navButtons=new Dictionary<string,Button>(StringComparer.OrdinalIgnoreCase);
        var pageNames=new (string Key,string En,string Cz)[]{
            ("Home","HOME","DOMŮ"),("Multiplayer","MULTIPLAYER","MULTIPLAYER"),("Servers","SERVERS","SERVERY"),
            ("Players","PLAYERS","HRÁČI"),("Game setup","GAME SETUP","NASTAVENÍ HRY"),("Mods","MODS","MODY"),
            ("Diagnostics","DIAGNOSTICS","DIAGNOSTIKA"),("Keybinds","KEYBINDS","KLÁVESY"),("Settings","SETTINGS","NASTAVENÍ")
        };
        foreach(var item in pageNames){
            var b=new Button{Text=(cz?item.Cz:item.En),Width=192,Height=40,Margin=new Padding(0,3,0,3),FlatStyle=FlatStyle.Flat,
                BackColor=Color.FromArgb(12,13,15),ForeColor=Color.FromArgb(165,170,178),TextAlign=ContentAlignment.MiddleLeft,
                Font=new Font("Segoe UI",9,FontStyle.Bold),Padding=new Padding(12,0,0,0),Cursor=Cursors.Hand};
            b.FlatAppearance.BorderSize=0;b.FlatAppearance.MouseOverBackColor=Color.FromArgb(43,38,28);
            b.Click+=(_,_)=>ShowPage(item.Key);
            navButtons[item.Key]=b;nav.Controls.Add(b);
        }

        FlowLayoutPanel CreatePage(string key){
            var panel=new Panel{Dock=DockStyle.Fill,BackColor=Bg,Visible=false};
            var flow=new FlowLayoutPanel{Dock=DockStyle.Fill,FlowDirection=FlowDirection.TopDown,WrapContents=false,AutoScroll=true,Padding=new Padding(26,22,26,28),BackColor=Bg};
            panel.Controls.Add(flow);pageHost.Controls.Add(panel);pages[key]=panel;
            flow.SizeChanged+=(_,_)=>{foreach(Control card in flow.Controls)card.Width=Math.Max(650,flow.ClientSize.Width-58);};
            return flow;
        }
        TableLayoutPanel Card(FlowLayoutPanel page,string title,string detail,int height){
            var card=new Panel{BackColor=Surface,Width=900,Height=height,Margin=new Padding(0,0,0,14),Padding=new Padding(18)};
            var body=new TableLayoutPanel{Dock=DockStyle.Fill,ColumnCount=1,RowCount=0,Margin=new Padding(0),Padding=new Padding(0,10,0,0),BackColor=Surface};
            var sub=new Label{Text=detail,ForeColor=Color.FromArgb(145,150,158),Font=new Font("Segoe UI",8),Dock=DockStyle.Top,Height=22};
            var heading=new Label{Text=title.ToUpperInvariant(),ForeColor=Accent,Font=new Font("Segoe UI",9,FontStyle.Bold),Dock=DockStyle.Top,Height=24};
            card.Controls.Add(body);card.Controls.Add(sub);card.Controls.Add(heading);page.Controls.Add(card);
            return body;
        }
        void Add(TableLayoutPanel body,Control control,int height=42){
            int row=body.RowCount++;body.RowStyles.Add(new RowStyle(SizeType.Absolute,height));
            control.Dock=DockStyle.Fill;body.Controls.Add(control,0,row);
        }
        void ShowPage(string key){
            foreach(var pair in pages)pair.Value.Visible=pair.Key==key;
            foreach(var pair in navButtons){bool selected=pair.Key==key;pair.Value.BackColor=selected?Color.FromArgb(63,48,25):Color.FromArgb(12,13,15);pair.Value.ForeColor=selected?Ink:Color.FromArgb(165,170,178);}
            pageTitle.Text=cz?pageNames.First(x=>x.Key==key).Cz:pageNames.First(x=>x.Key==key).En;
            if(pages.TryGetValue(key,out var selectedPage))selectedPage.BringToFront();
        }

        var home=CreatePage("Home");
        var hero=Card(home,"LIBERTYLINK / ORIGINAL LIBERTY CITY",cz?"Původní svět GTA IV. Žádná oddělená multiplayer mapa.":"The original GTA IV world. No separate multiplayer map.",210);
        var welcome=new Label{Text=cz?"MĚSTO ČEKÁ.":"THE CITY IS WAITING.",ForeColor=Ink,Font=new Font("Segoe UI",25,FontStyle.Bold),TextAlign=ContentAlignment.MiddleLeft};
        Add(hero,welcome,50);
        var heroSub=new Label{Text=cz?"Vývojový režim: LAN hostování i připojení; hráči používají vlastní místní savy.":"Development mode: LAN hosting and joining; players use their own local saves.",ForeColor=Color.FromArgb(170,175,182),Font=new Font("Segoe UI",10)};
        Add(hero,heroSub,28);
        var homePlay=Btn(cz?"HRÁT":"PLAY",Play);homePlay.BackColor=Accent;homePlay.ForeColor=Bg;homePlay.Font=new Font(Font,FontStyle.Bold);homePlay.FlatAppearance.BorderSize=0;
        var homeJoin=Btn(cz?"MULTIPLAYER":"MULTIPLAYER",()=>ShowPage("Multiplayer"));
        Add(hero,Row(homePlay,homeJoin),48);
        var overview=Card(home,cz?"RYCHLÝ PŘEHLED":"QUICK OVERVIEW",cz?"Skutečný stav klienta a sítě.":"Live launcher and network status.",120);
        var overviewLabel=new Label{Text=cz?"Stav hry se zobrazí po kontrole instalace.":"Game status appears after installation validation.",ForeColor=Ink,Font=new Font("Segoe UI",10)};
        Add(overview,overviewLabel,38);
        var overviewActions=Card(home,cz?"RYCHLÉ AKCE":"QUICK ACTIONS",cz?"Přejdi přímo na hlavní funkce.":"Jump directly to the core tools.",100);
        Add(overviewActions,Row(Btn(cz?"Nastavení hry":"Game setup",()=>ShowPage("Game setup")),Btn(cz?"Najít servery":"Find servers",()=>{ShowPage("Servers");_ = Discover();}),Btn(cz?"Diagnostika":"Diagnostics",()=>ShowPage("Diagnostics"))),42);

        var multiplayer=CreatePage("Multiplayer");
        var direct=Card(multiplayer,cz?"PŘÍMÉ PŘIPOJENÍ":"DIRECT CONNECT",cz?"Hostujte LAN nebo se připojte. Savy se zálohují před spuštěním.":"Host a LAN session or join. Saves are backed up before launch.",170);
        Add(direct,Row(nickname),42);
        Add(direct,Row(host,port,play,cancel),48);
        var hostCard=Card(multiplayer,cz?"HOSTOVAT LAN":"HOST A LAN SESSION",cz?"Vyber lokální síťové rozhraní.":"Select the local network interface to bind.",110);
        Add(hostCard,Row(bind,start,stop),48);

        var serversPage=CreatePage("Servers");
        var browserCard=Card(serversPage,cz?"LAN SERVER BROWSER":"LAN SERVER BROWSER",cz?"Vyberte server pro automatické připojení. Hra může zapisovat vlastní savy.":"Select a server to join automatically. The game may write your own saves.",310);
        var browserActions=Row(scan);Add(browserCard,browserActions,44);
        Add(browserCard,servers,205);

        var playersPage=CreatePage("Players");
        var playersCard=Card(playersPage,cz?"SEZNAM HRÁČŮ":"PLAYER ROSTER",cz?"LLN3 zatím neposkytuje úplný seznam profilů a hráčských metadat.":"The current LLN3 protocol does not expose a complete player roster or profiles.",160);
        Add(playersCard,new Label{Text=cz?"Tato část zůstává vypnutá, dokud nebude implementována skutečná serverová podpora.":"This section stays unavailable until real server-side roster support is implemented.",ForeColor=Color.FromArgb(165,170,178),Font=new Font("Segoe UI",10)},50);

        var gamePage=CreatePage("Game setup");
        var gameCard=Card(gamePage,cz?"INSTALACE GTA IV":"GTA IV INSTALLATION",cz?"Detekce a bezpečná instalace pouze vlastních souborů LibertyLink.":"Detection and safe installation of only LibertyLink-owned files.",200);
        Add(gameCard,Row(game,browse,detect),44);
        Add(gameCard,Row(state,install,remove),48);
        var guestCard=Card(gamePage,cz?"SAVY HOSTUJÍCÍHO HRÁČE":"GUEST SAVES",cz?"Připraví ověřenou místní kopii. Nespustí hru ani nezmění původní savy.":"Prepare a verified local copy. Does not launch the game or change original saves.",115);
        Add(guestCard,Row(Btn(cz?"Připravit kopii savů":"Prepare guest save copy",()=>PrepareGuestSaves(cz))),44);
        var gameNote=Card(gamePage,cz?"KOMPATIBILITA":"COMPATIBILITY",cz?"Windows adaptér vyžaduje ověřenou verzi GTA IV 1.2.0.59.":"The Windows adapter currently targets verified GTA IV 1.2.0.59.",90);
        Add(gameNote,new Label{Text=cz?"Originální soubory, uložené pozice a ostatní mody zůstávají zachované.":"Original game files, saves and unrelated mods are preserved.",ForeColor=Color.FromArgb(165,170,178),Font=new Font("Segoe UI",9)},38);

        var modsPage=CreatePage("Mods");
        var modsCard=Card(modsPage,"MODS",cz?"Správce modů zatím není implementován.":"Mod management is not implemented in this development build.",120);
        Add(modsCard,new Label{Text=cz?"Launcher nebude zobrazovat falešný seznam ani nabízet nefunkční instalace.":"No fabricated mod list or non-functional install actions are shown.",ForeColor=Color.FromArgb(165,170,178),Font=new Font("Segoe UI",9)},40);

        var diagnosticsPage=CreatePage("Diagnostics");
        var diagnosticsCard=Card(diagnosticsPage,cz?"SYSTÉMOVÝ PROTOKOL":"SYSTEM LOG",cz?"Výstup relay serveru, preflightu a instalace.":"Relay, preflight and installation output.",520);
        Add(diagnosticsCard,log,420);
        Add(diagnosticsCard,Row(diag),42);

        var keyPage=CreatePage("Keybinds");
        var keysCard=Card(keyPage,cz?"VÝCHOZÍ HERNÍ KLÁVESY":"DEFAULT IN-GAME KEYS",cz?"Zobrazené mapování je aktuální; editor přemapování ještě není implementován.":"Current bindings are documented here; rebinding is not implemented yet.",190);
        Add(keysCard,new Label{Text="F10   Multiplayer menu\nF11   Manual join (Windows)\nF4     Original trainer\nF12   Enter / exit replicated vehicle",ForeColor=Ink,Font=new Font("Consolas",10)},110);

        var settingsPage=CreatePage("Settings");
        var settingsCard=Card(settingsPage,cz?"PŘEDVOLBY":"PREFERENCES",cz?"Jazyk launcheru a herního adaptéru.":"Launcher and game adapter preferences.",130);
        Add(settingsCard,Row(new Label{Text=cz?"Jazyk rozhraní":"Interface language",ForeColor=Ink,TextAlign=ContentAlignment.MiddleLeft},language),44);
        Add(settingsCard,new Label{Text=cz?"Animace a pokročilá nastavení budou přidána v dalších částech redesignu.":"Animation and advanced preferences will be implemented in later redesign milestones.",ForeColor=Color.FromArgb(145,150,158),Font=new Font("Segoe UI",8)},26);

        ShowPage("Home");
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
                (cz ? $"Ověřená kopie ({draft.SlotCount} savů). Hra kopii automaticky nepoužívá.\n"
                    : $"Verified copy ({draft.SlotCount} saves). The game does not automatically use this copy.\n")+draft.Directory,
                cz ? "Kopie připravena" : "Guest copy prepared");
        } catch(Exception e) { Append(e.Message); }
        finally { working=false;play.Enabled=true; }
    }

    bool IsLocalHost(string ip,int port) => server is {HasExited:false} && serverEndpoint==$"{ip}:{port}";

    async void Play() {
        if(working)return;
        working=true;play.Enabled=false;cancel.Enabled=true;
        launchCts?.Dispose();launchCts=new CancellationTokenSource();
        var cancellationToken=launchCts.Token;
        try {
            if(!GameInstall.ValidNickname(nickname.Text))throw new IOException("Nickname: up to 24 ASCII letters, digits, interior spaces, - or _.");
            var(ip,n)=Endpoint();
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
            Append(WindowsGuestSession.DescribeSaveMode(IsLocalHost(ip,n), Environment.GetEnvironmentVariable("LLMP_UI_LANGUAGE")=="cs"));
            GameInstall.EnsureClosed();
            var snapshot=await Task.Run(WindowsSaveBackup.CreateForCurrentUser,cancellationToken);
            cancellationToken.ThrowIfCancellationRequested();
            GameInstall.EnsureClosed();
            Append(snapshot.Count>0?$"Local story-save snapshot verified ({snapshot.Count} slots).":"No existing Complete Edition story save slots to back up.");
            ClearGameRequest();
            string token=Guid.NewGuid().ToString("N");
            GameInstall.Configure(folder,ip,n,localBind,token,nickname.Text);
            try{Directory.CreateDirectory(Path.GetDirectoryName(nicknameFile)!);File.WriteAllText(nicknameFile,nickname.Text);}catch(IOException){}
            requestToken=token;requestBind=localBind;requestPort=n;
            requestPath=Path.Combine(folder,"plugins","llmp-menu-request-"+token+".txt");
            var launcher=Path.Combine(folder,"PlayGTAIV.exe");
            if(!File.Exists(launcher)) launcher=Path.Combine(folder,"GTAIV.exe");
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
