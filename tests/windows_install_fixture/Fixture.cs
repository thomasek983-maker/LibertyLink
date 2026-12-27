// SPDX-License-Identifier: GPL-3.0-only
using LibertyLink;
using System.Reflection;

static void Require(bool condition, string message) {
    if (!condition) throw new InvalidOperationException(message);
}
static void ExpectFailure(Action work, string message) {
    try { work(); }
    catch (IOException) { return; }
    throw new InvalidOperationException(message);
}
static string MakeGame(string prefix, string folder) {
    var game = Path.Combine(prefix, "steamapps", "common", folder, "GTAIV");
    Directory.CreateDirectory(game);
    File.Copy(Assembly.GetExecutingAssembly().Location, Path.Combine(game, "GTAIV.exe"));
    return game;
}
static void SharedWorldMigration(string workspace) {
    // All files here are synthetic, including the versioned fixture assembly
    // copied as GTAIV.exe. No game install, profile, process or real save.
    string folder=Directory.CreateDirectory(Path.Combine(workspace,"shared-world")).FullName;
    string plugins=Directory.CreateDirectory(Path.Combine(folder,"plugins")).FullName;
    string exe=Path.Combine(folder,"GTAIV.exe");
    File.Copy(Assembly.GetExecutingAssembly().Location,exe);
    string asi=Path.Combine(plugins,"iv-coop.asi"),loader=Path.Combine(folder,"dinput8.dll");
    File.WriteAllText(asi,"synthetic ASI"); File.WriteAllText(loader,"synthetic loader");
    string receipt=Path.Combine(folder,GameInstall.ReceiptPath);
    File.WriteAllText(receipt,System.Text.Json.JsonSerializer.Serialize(new GameInstall.Receipt(
        GameInstall.Hash(exe),new(){new("plugins/iv-coop.asi",GameInstall.Hash(asi)),new("dinput8.dll",GameInstall.Hash(loader))})));
    Require(GameInstall.Installed(folder),"Synthetic installation receipt failed verification.");
    string path=Path.Combine(folder,GameInstall.SharedWorldPath);
    const string previous="LLMP_SYNC_ENVIRONMENT=1\r\nLLMP_SYNC_WEATHER_TEST=1\r\nLLMP_SYNC_HOST_WORLD=1\r\nLLMP_SYNC_AMBIENT_PEDS=1\r\nLLMP_SYNC_AMBIENT_VEHICLES=1\r\nLLMP_SYNC_MOVING_TRAFFIC=1\r\nLLMP_SYNC_MOVING_TRAFFIC_VISUAL_TEST=1\r\nLLMP_SYNC_THIN_GUEST_POPULATION=1\r\nLLMP_SYNC_TAKE_HOST_CARS=1\r\nLLMP_WINDOWS_REPLICA_MODE=full\r\n";
    byte[] legacy=System.Text.Encoding.ASCII.GetBytes(previous);
    byte[] current=System.Text.Encoding.ASCII.GetBytes(GameInstall.SharedWorldSwitches);
    File.WriteAllBytes(path,legacy);
    Require(GameInstall.SetSharedWorld(folder,true)&&File.ReadAllBytes(path).SequenceEqual(current),
        "Enabling shared world left the previous managed guest-thinning or take-car switches on.");
    var timestamp=new DateTime(2020,1,1,0,0,0,DateTimeKind.Utc);
    File.SetLastWriteTimeUtc(path,timestamp);
    Require(GameInstall.SetSharedWorld(folder,true)&&File.GetLastWriteTimeUtc(path)==timestamp,
        "An exact current managed file was unnecessarily rewritten.");
    Require(GameInstall.SetSharedWorld(folder,false)&&!File.Exists(path),"Current managed disable failed.");
    File.WriteAllBytes(path,legacy);
    Require(GameInstall.SetSharedWorld(folder,false)&&!File.Exists(path),"Previous managed disable failed.");

    File.WriteAllBytes(path,legacy);
    File.WriteAllText(asi,"receipt mismatch");
    ExpectFailure(()=>GameInstall.SetSharedWorld(folder,true),"Migration without verified installation must refuse.");
    Require(File.ReadAllBytes(path).SequenceEqual(legacy),"Refused migration changed the old configuration.");
    Require(GameInstall.SetSharedWorld(folder,false)&&!File.Exists(path),"Disable should still work without installed module.");
    File.WriteAllText(asi,"synthetic ASI");
    Require(GameInstall.Installed(folder),"Synthetic module restore failed.");

    foreach(byte[] handmade in new[]{System.Text.Encoding.ASCII.GetBytes("LLMP_SYNC_HOST_WORLD=1\r\n"),
        System.Text.Encoding.ASCII.GetBytes(previous+"# custom\r\n"),
        new byte[]{0xef,0xbb,0xbf}.Concat(legacy).ToArray()}) {
        File.WriteAllBytes(path,handmade);
        Require(!GameInstall.SetSharedWorld(folder,true)&&!GameInstall.SetSharedWorld(folder,false)&&
            File.ReadAllBytes(path).SequenceEqual(handmade),"Hand-made or non-byte-exact configuration changed.");
    }
    File.Delete(path);
    Directory.CreateDirectory(path);
    Require(!GameInstall.SetSharedWorld(folder,true)&&!GameInstall.SetSharedWorld(folder,false)&&Directory.Exists(path),
        "Config directory was not preserved.");
    Directory.Delete(path);
    if(!OperatingSystem.IsWindows()) {
        // Windows CI might not enable symlink creation; actual Unix reparse
        // paths still exercise File.GetAttributes(ReparsePoint).
        string outside=Path.Combine(workspace,"shared-world-canary");
        File.WriteAllBytes(outside,legacy);
        File.CreateSymbolicLink(path,outside);
        Require(!GameInstall.SetSharedWorld(folder,true)&&!GameInstall.SetSharedWorld(folder,false)&&
            (File.GetAttributes(path)&FileAttributes.ReparsePoint)!=0&&File.ReadAllBytes(outside).SequenceEqual(legacy),
            "Reparse config or its target was changed.");
        File.Delete(path);
        string missing=Path.Combine(workspace,"missing-target");
        File.CreateSymbolicLink(path,missing);
        Require(!GameInstall.SetSharedWorld(folder,true)&&!GameInstall.SetSharedWorld(folder,false)&&
            (File.GetAttributes(path)&FileAttributes.ReparsePoint)!=0&&!File.Exists(missing),
            "Dangling config link was not preserved.");
        File.Delete(path);
        string redirected=Directory.CreateDirectory(Path.Combine(workspace,"redirected-plugins")).FullName;
        File.WriteAllBytes(Path.Combine(redirected,"llmp-qa.txt"),legacy);
        string dummy=Directory.CreateDirectory(Path.Combine(workspace,"redirected-game")).FullName;
        Directory.CreateSymbolicLink(Path.Combine(dummy,"plugins"),redirected);
        Require(!GameInstall.SetSharedWorld(dummy,true)&&!GameInstall.SetSharedWorld(dummy,false)&&
            File.ReadAllBytes(Path.Combine(redirected,"llmp-qa.txt")).SequenceEqual(legacy),
            "Redirected config folder was not preserved.");
    }
    Require(GameInstall.SetSharedWorld(folder,true)&&File.ReadAllBytes(path).SequenceEqual(current),"Fresh managed enable failed.");
    Require(!Directory.EnumerateFiles(plugins,"*.tmp").Any(),"Atomic operation left temporary files.");
    Console.WriteLine("Shared-world managed byte migration, current/no-op, disable, verified receipt and reparse refusal passed.");
}
var workspace = Directory.CreateTempSubdirectory("libertylink-install-").FullName;
try {
    SharedWorldMigration(workspace);
    if(args.SequenceEqual(new[]{"--shared-world-only"}))return;
    var root = Path.Combine(workspace, "Steam");
    var library = Path.Combine(workspace, "Second Library");
    var fallback = MakeGame(root, "Grand Theft Auto IV");
    var game = MakeGame(library, "Grand Theft Auto IV Complete");
    File.WriteAllText(Path.Combine(root,"steamapps","libraryfolders.vdf"),$"\"path\"\t\"{library.Replace(@"\", @"\\")}\"\n");
    var manifest = Path.Combine(library,"steamapps","appmanifest_12210.acf");
    File.WriteAllText(manifest,"\"AppState\"\r\n{\r\n  \"installdir\"\t\"Grand Theft Auto IV Complete\"\r\n}\r\n");
    Require(GameInstall.DetectSteamGame(new[]{root}) == game,"Steam manifest did not take precedence.");
    File.WriteAllText(manifest,"\"installdir\" \"../../..\"\n");
    Require(GameInstall.DetectSteamGame(new[]{root}) == fallback,"Invalid manifest path was not ignored.");

    var payload = Directory.CreateDirectory(Path.Combine(workspace,"payload")).FullName;
    string module = Path.Combine(payload,"iv-coop.asi");
    string loader = Path.Combine(payload,"dinput8.dll");
    File.WriteAllText(module,"test module");
    File.WriteAllText(loader,"test loader");
    File.WriteAllText(Path.Combine(payload,"SHA256SUMS.txt"),GameInstall.Hash(module)+"  iv-coop.asi\n");
    File.WriteAllText(Path.Combine(payload,"LOADER-SHA256.txt"),"invalid  dinput8.dll\n");
    string save = Path.Combine(game,"fixture-SGTA412");
    File.WriteAllText(save,"synthetic save, preserve exactly");
    string saveHash = GameInstall.Hash(save);
    string versionFile=Path.Combine(payload,"LibertyLink-Version.txt");
    string currentManifest="LibertyLink=0.5.0\nProtocol=LLN3\n";
    File.WriteAllText(Path.Combine(payload,"LOADER-SHA256.txt"),GameInstall.Hash(loader)+"  dinput8.dll\n");
    File.WriteAllText(versionFile,"LibertyLink=0.5.0\nProtocol=LLN2\n");
    ExpectFailure(()=>GameInstall.Install(game,payload),"Wrong protocol must refuse before any file change.");
    Require(!Directory.Exists(Path.Combine(game,"plugins"))&&!File.Exists(Path.Combine(game,"dinput8.dll")),"Wrong-protocol install mutated game.");
    File.WriteAllText(versionFile,currentManifest);
    File.WriteAllText(Path.Combine(payload,"LOADER-SHA256.txt"),"invalid  dinput8.dll\n");
    ExpectFailure(()=>GameInstall.Install(game,payload),"Corrupt loader should refuse install.");
    Require(!File.Exists(Path.Combine(game,"plugins","iv-coop.asi")) && GameInstall.Read(game) is null,
            "Failed install left a module or receipt behind.");
    File.WriteAllText(Path.Combine(payload,"LOADER-SHA256.txt"),GameInstall.Hash(loader)+"  dinput8.dll\n");
    GameInstall.Install(game,payload);
    Require(GameInstall.Current(game,payload),"Installed module is not current.");
    string installedAsi=Path.Combine(game,"plugins","iv-coop.asi");
    string oldHash=GameInstall.Hash(installedAsi),oldReceipt=GameInstall.Hash(Path.Combine(game,GameInstall.ReceiptPath));
    File.WriteAllText(module,"test module upgrade");
    File.WriteAllText(Path.Combine(payload,"SHA256SUMS.txt"),GameInstall.Hash(module)+"  iv-coop.asi\n");
    File.WriteAllText(versionFile,currentManifest+"Protocol=LLN2\n");
    ExpectFailure(()=>GameInstall.Install(game,payload),"Contradictory manifest must refuse upgrade.");
    Require(GameInstall.Hash(installedAsi)==oldHash&&GameInstall.Hash(Path.Combine(game,GameInstall.ReceiptPath))==oldReceipt,"Refused upgrade changed owned files.");
    File.WriteAllText(versionFile,currentManifest);
    GameInstall.Install(game,payload);
    Require(GameInstall.Current(game,payload),"Verified upgrade did not install the new module.");
    GameInstall.Remove(game);
    Require(!GameInstall.Installed(game) && !File.Exists(Path.Combine(game,"dinput8.dll")), "Mod removal failed.");
    Require(GameInstall.Hash(save)==saveHash,"Fixture save changed.");
    var docs=Directory.CreateDirectory(Path.Combine(workspace,"Documents")).FullName;
    var appData=Directory.CreateDirectory(Path.Combine(workspace,"LocalAppData")).FullName;
    var profiles=Path.Combine(docs,"Rockstar Games","GTA IV","Profiles");
    var profile=Directory.CreateDirectory(Path.Combine(profiles,"0123abcd")).FullName;
    var slot=Path.Combine(profile,"SGTA412");
    File.WriteAllText(slot,"synthetic profile save");
    var originalHash=GameInstall.Hash(slot);
    File.WriteAllText(Path.Combine(profile,"settings.dat"),"not a save");
    var backup=WindowsSaveBackup.Create(docs,appData);
    Require(backup.Count==1 && backup.Directory is not null,"Expected one save snapshot.");
    Require(GameInstall.Hash(Path.Combine(backup.Directory!,"0123abcd","SGTA412"))==originalHash,"Snapshot hash mismatch.");
    Require(!File.Exists(Path.Combine(backup.Directory!,"0123abcd","settings.dat")),"Non-save copied.");
    Require(GameInstall.Hash(slot)==originalHash,"Original profile save changed.");
    var second=WindowsSaveBackup.Create(docs,appData);
    Require(second.Directory!=backup.Directory && second.Count==1,"Backup collision.");
    if (!OperatingSystem.IsWindows()) {
        string linked=Path.Combine(profile,"SGTA413");
        File.CreateSymbolicLink(linked,slot);
        ExpectFailure(()=>WindowsSaveBackup.Create(docs,appData),"Linked save file was not rejected.");
        Require(GameInstall.Hash(slot)==originalHash,"Source save changed on backup rejection.");
    }
    Console.WriteLine("Steam discovery, install/rollback/upgrade/uninstall and verified Windows save snapshot passed.");
} finally {
    Directory.Delete(workspace, true);
}
