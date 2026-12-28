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
            // Steam and Rockstar may already be running. Do not rely on
            // their child process inheriting environment variables.
            ct.ThrowIfCancellationRequested();GameInstall.EnsureClosed();
            var earliest=DateTime.UtcNow.AddSeconds(-1);
            using var rendezvous=new CommunityPreviewRendezvous(pipe.Name);
            string launcher=Path.Combine(folder,"PlayGTAIV.exe");
            if(!File.Exists(launcher))launcher=expectedGame;
            var psi=new ProcessStartInfo(launcher){UseShellExecute=false,WorkingDirectory=folder};
            // No Community credential or discovery record is in the game env.
            foreach(string key in new[]{"LLMP_NATIVE_HOST","LLCT1_MODE","LLCT1_PIPE","LLCT1_LAUNCHER_PID"})
                psi.Environment.Remove(key);
            ct.ThrowIfCancellationRequested();
            started=true;launchPendingUntil=Environment.TickCount64+CommunityPreviewRendezvous.WindowMs;
            Process? launched=null;
            try {launched=Process.Start(psi);}
            catch(System.ComponentModel.Win32Exception) {
                // The normal Steam/Rockstar Play button can finish this exact
                // launch handoff. No process is killed and no DRM is bypassed.
                CommunityDashboardStatus(cz?"Spusť GTA IV tlačítkem Hrát ve Steamu nebo Rockstar Launcheru.":"Start GTA IV using Play in Steam or Rockstar Launcher.");
            }
            using var launchedLifetime=launched;
            message.Text=cz?"Spusť volnou hru pěšky. Pokud se GTA neotevře, stiskni Hrát ve Steamu.":"Enter on-foot free roam. If GTA does not open, press Play in Steam/Rockstar.";
            Append("Community preview armed; Steam/Rockstar may stay open. No LAN fallback. Wait for 120 stable on-foot game frames.");
            CommunityDashboardStatus(message.Text);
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
