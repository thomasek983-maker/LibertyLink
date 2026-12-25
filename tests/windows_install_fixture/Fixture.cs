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
var workspace = Directory.CreateTempSubdirectory("libertylink-install-").FullName;
try {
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
    ExpectFailure(()=>GameInstall.Install(game,payload),"Corrupt loader should refuse install.");
    Require(!File.Exists(Path.Combine(game,"plugins","iv-coop.asi")) && GameInstall.Read(game) is null,
            "Failed install left a module or receipt behind.");
    File.WriteAllText(Path.Combine(payload,"LOADER-SHA256.txt"),GameInstall.Hash(loader)+"  dinput8.dll\n");
    GameInstall.Install(game,payload);
    Require(GameInstall.Current(game,payload),"Installed module is not current.");
    File.WriteAllText(module,"test module upgrade");
    File.WriteAllText(Path.Combine(payload,"SHA256SUMS.txt"),GameInstall.Hash(module)+"  iv-coop.asi\n");
    GameInstall.Install(game,payload);
    Require(GameInstall.Current(game,payload),"Verified upgrade did not install the new module.");
    GameInstall.Remove(game);
    Require(!GameInstall.Installed(game) && !File.Exists(Path.Combine(game,"dinput8.dll")), "Mod removal failed.");
    Require(GameInstall.Hash(save)==saveHash,"Fixture save changed.");
    Console.WriteLine("Steam discovery, failed-install rollback, install, upgrade, uninstall and save isolation passed.");
} finally {
    Directory.Delete(workspace, true);
}
