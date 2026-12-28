// SPDX-License-Identifier: GPL-3.0-only
using System.Diagnostics;
using System.Windows.Forms;

namespace LibertyLink;
internal sealed partial class Launcher
{
    private void CommunityDashboardStatus(string message)
    {
        if(dashboardBridge?.Action=="community")
            WindowsDashboardBridge.Write(new {menu="community-status",bind="community",port=0,message});
    }
    private async Task RunCommunityDashboardAsync(bool cz)
    {
        // Only the verified adjacent dashboard sends the already-authenticated
        // session through its anonymous child stdin. No argv/env/file credential.
        using var lifetime=new CancellationTokenSource();
        using var input=Console.OpenStandardInput();
        var secret=new byte[43];
        try {
            await input.ReadExactlyAsync(secret).AsTask().WaitAsync(TimeSpan.FromSeconds(40));
            string token=System.Text.Encoding.ASCII.GetString(secret);
            if(!token.All(c=>char.IsAsciiLetterOrDigit(c)||c is '-' or '_') ||
               CommunityOrigin()?.AbsoluteUri!="https://144.24.204.196/")throw new IOException("Official Community sign-in required.");
            communityEndpoint=CommunityOrigin();communitySession=token;
            _=Task.Run(async ()=>{
                try {await input.ReadAsync(new byte[1]);}catch(IOException){}catch(ObjectDisposedException){}
                try {lifetime.Cancel();}catch(ObjectDisposedException){}
            });
            UpdateGameRunning();
            using var status=new Label();
            await RunOfficialCommunityPreviewAsync(cz,status,lifetime.Token);
        } catch(Exception e) {CommunityDashboardStatus("Community: "+e.Message);}
        finally {Array.Clear(secret);communitySession=null;communityEndpoint=null;DashboardBridgeExitCode=0;}
    }
    // Deliberately separate from normal LAN Play and from the future isolated
    // full gameplay mode. This is a user-run draw-only preview: no remote
    // entity creation, saves, world changes, trainer, jobs or rewards by mod.
    private async Task RunOfficialCommunityPreviewAsync(bool cz, Label message, CancellationToken dashboardLifetime=default)
    {
        if(working||GameActive||closing||communitySession==null){CommunityDashboardStatus("Community launch unavailable.");return;}
        var warning=cz
          ? "Experimentální Community: ve skutečné GTA uvidíš polohy ostatních připojených hráčů jako značky. NPC, auta, postavy a joby ještě nejsou synchronizované. Hra používá tvoje normální savy a sama je může měnit nebo synchronizovat. LibertyLink před startem vytvoří zálohu. Vypni cloudové savy/autosave ručně. Chceš pokračovat?"
          : "Experimental Community: real GTA shows connected players as markers. NPCs, vehicles, physical avatars and jobs are not synchronized yet. GTA uses your ordinary saves and may change or sync them. LibertyLink creates a backup before launch. Disable cloud saves/autosave manually. Continue?";
        if(dashboardBridge is null && MessageBox.Show(this,warning,"LibertyLink Community beta",MessageBoxButtons.YesNo,MessageBoxIcon.Warning,MessageBoxDefaultButton.Button2)!=DialogResult.Yes)return;
        SetWorking(true,true);
        launchCts?.Dispose();launchCts=CancellationTokenSource.CreateLinkedTokenSource(dashboardLifetime);
        var ct=launchCts.Token;
        FileStream? exclusive=null;
        string? config=null,parked=null;
        bool started=false;
        try {
            exclusive=WindowsDashboardBridge.ExclusiveOperation();
            GameInstall.EnsureClosed();
            foreach(string name in new[]{"PlayGTAIV","steam","Launcher","LauncherPatcher","RockstarGamesLauncher"}) {
                var processes=Process.GetProcessesByName(name);
                foreach(var p in processes)p.Dispose();
                if(processes.Length!=0)throw new IOException(cz?"Před Community zavři Steam a Rockstar Launcher, aby nová hra převzala správný kontext.":"Close Steam and Rockstar Launcher so the new game receives the correct context.");
            }
            string folder=GameInstall.Normalize(game.Text);
            string expectedGame=Path.Combine(folder,"GTAIV.exe");
            string expectedHash=GameInstall.Check(folder);
            WindowsDashboardBridge.VerifyPayloadManifest(payload);
            if(!GameInstall.Current(folder,payload))
                await Task.Run(()=>GameInstall.Install(folder,payload),ct);
            if(!GameInstall.Current(folder,payload))throw new IOException("Current Community module not verified.");
            var backup=await Task.Run(WindowsSaveBackup.CreateForCurrentUser,ct);
            Append($"Story save snapshot verified ({backup.Count} slots). Community preview does not isolate native GTA saves.");
            ct.ThrowIfCancellationRequested();GameInstall.EnsureClosed();
            // Park only a receipt-owned LAN configuration; never overwrite
            // a user's manual file or leave an accidental LAN auto-join.
            config=Path.Combine(folder,GameInstall.ConfigPath);
            if(File.Exists(config)){
                var receipt=GameInstall.Read(folder);
                if(receipt?.ConfigHash==null||!GameInstall.Hash(config).Equals(receipt.ConfigHash,StringComparison.OrdinalIgnoreCase)||
                   (File.GetAttributes(config)&FileAttributes.ReparsePoint)!=0)
                    throw new IOException("Back up your custom LAN configuration before enabling Community.");
                parked=config+".community-preview-"+Guid.NewGuid().ToString("N")+".saved";
                File.Move(config,parked);
            }
            await using var transport=CreateOfficialCommunityBeta();
            await using var pipe=new CommunityNativePipe(transport,sceneFixture:true,officialPreview:true);
            string launcher=Path.Combine(folder,"PlayGTAIV.exe");
            if(!File.Exists(launcher))launcher=expectedGame;
            var psi=new ProcessStartInfo(launcher){UseShellExecute=false,WorkingDirectory=folder};
            // No bearer or SSH material crosses the process boundary.
            psi.Environment.Remove("LLMP_NATIVE_HOST");
            psi.Environment["LLCT1_MODE"]="public-preview";
            psi.Environment["LLCT1_PIPE"]=pipe.Name;
            psi.Environment["LLCT1_LAUNCHER_PID"]=Environment.ProcessId.ToString(System.Globalization.CultureInfo.InvariantCulture);
            var earliest=DateTime.UtcNow.AddSeconds(-1);
            ct.ThrowIfCancellationRequested();
            using var launched=Process.Start(psi)??throw new IOException("Official game launch did not return a process.");
            started=true;launchPendingUntil=Environment.TickCount64+180000;
            message.Text=cz?"Spusť volnou hru pěšky. Čekám na připojení GTA…":"Enter on-foot free roam. Waiting for GTA connection…";
            Append("Community preview started; no LAN fallback. Wait for 120 stable on-foot game frames.");
            CommunityDashboardStatus(cz?"Spusť volnou hru pěšky. Čekám na GTA.":"Enter on-foot free roam. Waiting for GTA.");
            await pipe.RunOfficialPreviewAsync(expectedGame,expectedHash,earliest,()=>{
                if(!IsDisposed&&IsHandleCreated)BeginInvoke(new Action(()=>{
                    if(!message.IsDisposed)message.Text=cz?"Připojeno: Community beta":"Connected: Community beta";
                    Append("Actual GTA process admitted to official Community beta.");
                    CommunityDashboardStatus(cz?"Připojeno: Community beta.":"Connected: Community beta.");
                }));
            },ct);
            if(!message.IsDisposed)message.Text=cz?"Community odpojeno.":"Community disconnected.";
            CommunityDashboardStatus("Community disconnected.");
        } catch(OperationCanceledException){Append("Community preview cancelled.");CommunityDashboardStatus("Community preview cancelled.");}
          catch(Exception e){if(!message.IsDisposed)message.Text=cz?"Community se nepřipojila: "+e.Message:"Community connection failed: "+e.Message;Append("Community preview: "+e.Message);CommunityDashboardStatus("Community: "+e.Message);}
        finally{
            // Restore only the exact moved launcher file after game exit,
            // never overwrite a new file. If the launcher is closed first,
            // retain the .saved copy for explicit recovery.
            if(started&&parked!=null) {
                while(!closing) {
                    var all=Process.GetProcessesByName("GTAIV");
                    bool running=all.Length!=0;foreach(var p in all)p.Dispose();
                    if(!running)break;
                    await Task.Delay(750);
                }
            }
            try {
                if(parked!=null&&File.Exists(parked)&&!closing&&config!=null&&!File.Exists(config))
                    File.Move(parked,config);
                else if(parked!=null&&File.Exists(parked))Append("LAN configuration preserved at "+parked);
            } catch(Exception e){Append("LAN configuration restoration: "+e.Message);}
            exclusive?.Dispose();launchCts?.Dispose();launchCts=null;launchPendingUntil=0;
            if(!closing){SetWorking(false);RefreshState();}
        }
    }
}
