// SPDX-License-Identifier: GPL-3.0-only
// Real WindowsDashboard, widgets, layout and action-availability policy;
// backend callbacks are inert counters. No game, relay, save, settings or
// network process is opened. Run on a disposable Windows desktop test session.
using System.Drawing;
using System.Net;
using System.Reflection;
using System.Windows.Forms;
namespace LibertyLink;
internal sealed class FakeDiagnostics {
    public bool Enabled{get;private set;}
    public bool SetEnabled(bool value){Enabled=value;return true;}
}
internal sealed partial class Launcher:Form {
    readonly TextBox game=new(),host=new(),port=new(),log=new(),nickname=new();
    readonly string nicknameFile=Path.Combine(Path.GetTempPath(),Guid.NewGuid().ToString("N"),"no-file.txt");
    readonly Label state=new();
    readonly ListBox servers=new();readonly ComboBox bind=new();
    Button install=null!,remove=null!,play=null!,browse=null!,detect=null!,scan=null!,start=null!,stop=null!,diag=null!,cancel=null!;
    readonly FakeDiagnostics structuredDiagnostics=new();
    bool working,launching,relayRunning,gameActive;
    bool closing=false,scanning=false,loadingInterfaces=false,serverStopping=false;
    int Count(string name)=>Calls.GetValueOrDefault(name);
    Dictionary<string,int> Calls=new(StringComparer.Ordinal);
    void Call(string name)=>Calls[name]=Count(name)+1;
    record Server(string Ip,int Port,int Players,int Cap,long PingMs);
    record InterfaceAddress(string Ip);
    bool ValidEndpoint=>IPAddress.TryParse(host.Text,out _)&&int.TryParse(port.Text,out int n)&&n>=1024&&n<=65535;
    bool HasInterface=>bind.SelectedItem is InterfaceAddress;
    bool GameActive=>gameActive;
    LauncherControlAvailability Availability=>new(new(working,launching,closing,scanning,loadingInterfaces,HasInterface,
        int.TryParse(port.Text,out int n)&&n>=1024&&n<=65535,ValidEndpoint,!string.IsNullOrWhiteSpace(game.Text),
        GameInstall.ValidNickname(nickname.Text),relayRunning,serverStopping,servers.SelectedItem is Server,jumpInServers?.SelectedItem is Server,GameActive));
    TableLayoutPanel Row(params Control[] c)=>LauncherLayout.Row(c);
    void Append(string text){log.AppendText(text+Environment.NewLine);}
    void BrowseGame()=>Call("browse");
    void DetectGame()=>Call("detect");
    void InstallMod()=>Call("install");
    void RemoveMod()=>Call("remove");
    void ExportDiagnostics()=>Call("export");
    void SaveLanguagePreference(bool cz)=>Call(cz?"language-cs":"language-en");
    void StartServer(){Call("host");relayRunning=true;RefreshControls();}
    void StopServer(){Call("stop");relayRunning=false;RefreshControls();}
    void Play(){if(Availability.Play)Call("play");}
    void CancelPlay(){Call("cancel");launching=false;RefreshControls();}
    Task Discover(){Call("discover");return Task.CompletedTask;}
    void PrepareGuestSaves(bool cz)=>Call("copy");
    internal Launcher(bool cz){
        BuildDashboard(cz);
        game.TextChanged+=(_,_)=>RefreshControls();
        nickname.TextChanged+=(_,_)=>RefreshControls();
        host.TextChanged+=(_,_)=>RefreshControls();
        port.TextChanged+=(_,_)=>RefreshControls();
        bind.SelectedIndexChanged+=(_,_)=>RefreshControls();
        game.Text="C:\\Fixture\\NeverOpened";
        nickname.Text="Tester";
        bind.Items.Add(new InterfaceAddress("192.168.100.2"));bind.SelectedIndex=0;
        host.Text="192.168.100.3";
        RefreshControls();
        ShowInTaskbar=false;Opacity=0;StartPosition=FormStartPosition.Manual;
        Shown+=(_,_)=>FitInitialWindow();
    }
    static void Check(bool condition,string message){if(!condition)throw new InvalidOperationException(message);}
    static IEnumerable<Control> Desc(Control c){foreach(Control child in c.Controls){yield return child;foreach(var nested in Desc(child))yield return nested;}}
    Button FindButton(string caption)=>Desc(this).OfType<Button>().Single(b=>b.Visible&&b.Text==caption);
    void Nav(string target){var item=Desc(this).OfType<DashboardNavButton>().Single(b=>b.Name=="Nav-"+target);
        ScrollTo(item);item.PerformClick();Application.DoEvents();
        Check(Desc(this).Single(c=>c.Name=="Page-"+target).Visible,"navigation: "+target);}
    static void ScrollTo(Control c){for(Control? parent=c.Parent;parent!=null;parent=parent.Parent)
        if(parent is ScrollableControl scroll&&scroll.AutoScroll)scroll.ScrollControlIntoView(c);}
    void ClickButton(Button b,string reason){
        ScrollTo(b);Application.DoEvents();
        Check(b.Visible&&b.Enabled&&b.CanSelect,"button not reachable: "+reason);
        Check(b.Height>=32,"button clipped: "+reason);
        Check(b.Parent!=null&&b.Bounds.Left>=0&&b.Bounds.Right<=b.Parent.ClientRectangle.Right+2&&
            b.Bounds.Top>=0&&b.Bounds.Bottom<=b.Parent.ClientRectangle.Bottom+2,
            "button outside its layout row: "+reason+" "+b.Bounds+" parent "+b.Parent?.ClientRectangle);
        b.PerformClick();Application.DoEvents();
    }
    void Populate(){servers.Items.Clear();servers.Items.Add(new Server("192.168.100.42",27890,1,4,8));SetDashboardServerCount(1);}
    static void ListEvent(ListBox list,string method,EventArgs args){
        typeof(ListBox).GetMethod(method,BindingFlags.Instance|BindingFlags.NonPublic)!.Invoke(list,new object[]{args});
    }
    internal void RunFixture(bool cz){
        Show();Application.DoEvents();
        int testedDpi=DeviceDpi;Check(testedDpi>=96,"unexpected DPI");
        Size=new Size(Math.Min(1120*DeviceDpi/96,Screen.FromControl(this).WorkingArea.Width),
            Math.Min(720*DeviceDpi/96,Screen.FromControl(this).WorkingArea.Height));Application.DoEvents();
        string T(string en,string cs)=>cz?cs:en;
        // Real flat native actions rather than synthetic painted clicks.
        Check(homePlayButton is not null&&homePlayButton is DashboardButton&&homePlayButton.FlatStyle==FlatStyle.Flat,"flat home button");
        ClickButton(homePlayButton!,"home Play");
        Check(Count("play")==1&&Desc(this).Single(x=>x.Name=="Page-Multiplayer").Visible,"home Play reaches direct/cancel page");
        ClickButton(play,"direct Play");Check(Count("play")==2,"direct Play");
        working=true;launching=true;RefreshControls();Check(!play.Enabled&&cancel.Enabled&&!start.Enabled&&!scan.Enabled&&!install.Enabled,"busy control gating");
        ClickButton(cancel,"cancel");Check(Count("cancel")==1&&!cancel.Enabled,"cancel once");
        working=false;RefreshControls();ClickButton(start,"Host");Check(Count("host")==1&&!start.Enabled&&stop.Enabled,"host toggles");
        ClickButton(stop,"Stop");Check(Count("stop")==1&&start.Enabled&&!stop.Enabled,"stop toggles");
        gameActive=true;RefreshControls();Check(!play.Enabled&&!install.Enabled&&!remove.Enabled,"running game safety");
        gameActive=false;RefreshControls();
        Nav("Servers");ClickButton(scan,"scan");Check(Count("discover")==1,"scan dispatch");
        Populate();Check(!joinSelectedButton!.Enabled&&Count("play")==2,"refresh selects nothing");
        servers.SelectedIndex=0;Application.DoEvents();Check(joinSelectedButton.Enabled&&Count("play")==2,"selection does not launch");
        var point=servers.GetItemRectangle(0).Location;var mouse=new MouseEventArgs(MouseButtons.Left,1,point.X+5,point.Y+5,0);
        ListEvent(servers,"OnMouseUp",mouse);Check(Count("play")==2,"single mouse up does not launch");
        ClickButton(joinSelectedButton,"join selected");Check(Count("play")==3&&host.Text=="192.168.100.42","explicit join sets target");
        System.Threading.Thread.Sleep(1100);
        Nav("Home");Populate();Check(!jumpInJoin!.Enabled,"home refresh clears selection");
        jumpInServers!.SelectedIndex=0;Application.DoEvents();Check(jumpInJoin.Enabled,"home selection enables join");
        ClickButton(jumpInJoin,"home Join");Check(Count("play")==4,"home Join dispatch");
        System.Threading.Thread.Sleep(1100);
        Nav("Servers");Populate();servers.SelectedIndex=0;
        ListEvent(servers,"OnKeyDown",new KeyEventArgs(Keys.Enter));Check(Count("play")==5,"Enter explicitly joins");
        System.Threading.Thread.Sleep(1100);
        Nav("Servers");Populate();servers.SelectedIndex=0;
        var origin=servers.GetItemRectangle(0).Location;
        ListEvent(servers,"OnMouseDoubleClick",new MouseEventArgs(MouseButtons.Left,2,origin.X+5,origin.Y+5,0));Check(Count("play")==6,"double-click explicitly joins");
        Nav("Game setup");ClickButton(browse,"browse");ClickButton(detect,"detect");ClickButton(install,"install");ClickButton(remove,"remove");ClickButton(guestCopyButton!,"guest save copy");
        foreach(var name in new[]{"browse","detect","install","remove","copy"})Check(Count(name)==1,name+" dispatch");
        Nav("Diagnostics");ClickButton(diag,"diagnostics export");Check(Count("export")==1,"export route");
        var reports=Desc(this).OfType<CheckBox>().Single(x=>x.Visible);reports.Checked=true;Check(structuredDiagnostics.Enabled,"reports switch");
        reports.Checked=false;Check(!structuredDiagnostics.Enabled,"report off switch");
        Nav("Players");Nav("Mods");Nav("Keybinds");Nav("Settings");
        var language=Desc(this).OfType<ComboBox>().Where(x=>x.Visible&&x.Items.Count==2&&x.Items.Contains("English")).ToArray();
        Check(language.Length==2,"two synchronized language pickers");
        language[1].SelectedIndex=cz?1:0;Check(language[0].SelectedIndex==language[1].SelectedIndex&&Count(cz?"language-en":"language-cs")==1,"language called once");
        language[0].SelectedIndex=cz?0:1;Check(language[0].SelectedIndex==language[1].SelectedIndex&&Count(cz?"language-cs":"language-en")==1,"language reverse sync");
        var profile=Desc(this).OfType<Button>().Single(x=>x.AccessibleName==T("Edit nickname","Upravit přezdívku"));
        ClickButton(profile,"profile");nickname.Text="OtherPlayer";Check(profile.Text.Contains("OtherPlayer"),"nickname updates profile");
        bind.Items.Clear();RefreshControls();Check(!play.Enabled&&!start.Enabled&&scan.Enabled,"interface recovery scan");
        Nav("Settings");ClickButton(exitButton!,"exit");Check(IsDisposed||!Visible,"exit closes launcher");
        Console.WriteLine($"PASS: {(cz?"cs":"en")} actual WinForms input/dispatch, size and layout; DPI {testedDpi}");
    }
}
internal static class Fixture {
    [STAThread] static void Main(){
        Application.SetHighDpiMode(HighDpiMode.PerMonitorV2);Application.EnableVisualStyles();
        using(var en=new Launcher(false))en.RunFixture(false);
        using(var cs=new Launcher(true))cs.RunFixture(true);
    }
}
