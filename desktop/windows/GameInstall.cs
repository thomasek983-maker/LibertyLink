// SPDX-License-Identifier: GPL-3.0-only
using System.Diagnostics;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;
using Microsoft.Win32;

namespace LibertyLink;

internal static class GameInstall
{
    internal record Entry(string RelativePath, string Hash);
    internal record Receipt(string GameSha, List<Entry> Files, string? ConfigHash = null);
    internal const string ReceiptPath = "plugins/libertylink-install.json";
    internal const string ConfigPath = "plugins/llmp-native-host.txt";
    internal static string Hash(string path) { using var f=File.OpenRead(path); return Convert.ToHexString(SHA256.HashData(f)).ToLowerInvariant(); }
    internal static string Normalize(string folder) {
        string p=Path.GetFullPath(folder);
        if (!File.Exists(Path.Combine(p,"GTAIV.exe")) && File.Exists(Path.Combine(p,"GTAIV","GTAIV.exe"))) p=Path.Combine(p,"GTAIV");
        return p;
    }
    internal static string Check(string folder) {
        string exe=Path.Combine(Normalize(folder),"GTAIV.exe");
        if (!File.Exists(exe)) throw new IOException("GTAIV.exe not found.");
        var v=FileVersionInfo.GetVersionInfo(exe);
        if (v.FileMajorPart!=1 || v.FileMinorPart!=2 || v.FileBuildPart!=0 || v.FilePrivatePart!=59)
            throw new InvalidOperationException($"Unsupported executable version {v.FileVersion}. Current Windows adapter targets 1.2.0.59 only.");
        return Hash(exe);
    }
    [System.Runtime.Versioning.SupportedOSPlatform("windows")]
    internal static string? Detect() {
        var roots=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (var (hive,key,value) in new[]{
            (Registry.LocalMachine,@"SOFTWARE\WOW6432Node\Valve\Steam","InstallPath"),
            (Registry.LocalMachine,@"SOFTWARE\Valve\Steam","InstallPath"),
            (Registry.CurrentUser,@"Software\Valve\Steam","SteamPath")}) {
            try { using var k=hive.OpenSubKey(key); if(k?.GetValue(value) is string s) roots.Add(s); } catch { }
        }
        foreach (var programFiles in new[]{Environment.SpecialFolder.ProgramFilesX86, Environment.SpecialFolder.ProgramFiles}) {
            var directory = Environment.GetFolderPath(programFiles);
            if (!string.IsNullOrEmpty(directory)) roots.Add(Path.Combine(directory, "Steam"));
        }
        var steamGame = DetectSteamGame(roots);
        if (steamGame is not null) return steamGame;
        foreach(var p in new[]{Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),"Rockstar Games","Grand Theft Auto IV"),
                Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86),"Rockstar Games","Grand Theft Auto IV")}) {
            var q=Normalize(p); if(File.Exists(Path.Combine(q,"GTAIV.exe"))) return q;
        }
        return null;
    }
    internal static string? DetectSteamGame(IEnumerable<string> steamRoots) {
        var libraries = new HashSet<string>(steamRoots, StringComparer.OrdinalIgnoreCase);
        foreach (string root in libraries.ToArray()) {
            var index = Path.Combine(root, "steamapps", "libraryfolders.vdf");
            if (!File.Exists(index)) continue;
            try {
                foreach (Match entry in Regex.Matches(File.ReadAllText(index), "\"path\"[ \\t]+\"([^\"\\r\\n]+)\""))
                    libraries.Add(entry.Groups[1].Value.Replace(@"\\", @"\"));
            } catch (IOException) { }
              catch (UnauthorizedAccessException) { }
        }

        foreach (string library in libraries) {
            string apps = Path.Combine(library, "steamapps");
            string manifest = Path.Combine(apps, "appmanifest_12210.acf");
            if (!File.Exists(manifest)) continue;
            try {
                var entry = Regex.Match(File.ReadAllText(manifest), "\"installdir\"[ \\t]+\"([^\"\\r\\n]+)\"");
                if (!entry.Success) continue;
                var folder = entry.Groups[1].Value;
                if (folder.Trim() != folder || folder is "." or ".." ||
                    folder.IndexOfAny(new[]{'/', '\\', ':', '*', '?', '<', '>', '|', '\0'}) >= 0)
                    continue;
                var game = Normalize(Path.Combine(apps, "common", folder));
                if (File.Exists(Path.Combine(game, "GTAIV.exe"))) return game;
            } catch (IOException) { }
              catch (UnauthorizedAccessException) { }
        }

        // Keep detection for older, imported Steam libraries without a manifest.
        foreach (string library in libraries) {
            var game = Normalize(Path.Combine(library, "steamapps", "common", "Grand Theft Auto IV"));
            if (File.Exists(Path.Combine(game, "GTAIV.exe"))) return game;
        }
        return null;
    }
    internal static void EnsureClosed() {
        foreach(var p in Process.GetProcessesByName("GTAIV")) {
            p.Dispose(); throw new InvalidOperationException("Close GTA IV before changing its files.");
        }
    }
    private static void AtomicWrite(string path, byte[] bytes, bool overwrite=false) {
        string tmp=path+"."+Guid.NewGuid().ToString("N")+".tmp";
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        try { File.WriteAllBytes(tmp,bytes); File.Move(tmp,path,overwrite); }
        finally { if(File.Exists(tmp)) File.Delete(tmp); }
    }
    internal static Receipt? Read(string folder) {
        string f=Path.Combine(folder,ReceiptPath);
        if(!File.Exists(f)) return null;
        var r=JsonSerializer.Deserialize<Receipt>(File.ReadAllText(f)) ?? throw new IOException("Invalid installation receipt.");
        var allowed=new HashSet<string>(StringComparer.OrdinalIgnoreCase) {"plugins/iv-coop.asi","dinput8.dll"};
        if(r.Files==null || r.Files.Count==0 || r.Files.Any(e=>!allowed.Contains(e.RelativePath)) ||
            r.Files.Select(e=>e.RelativePath).Distinct(StringComparer.OrdinalIgnoreCase).Count()!=r.Files.Count ||
            (r.ConfigHash is not null && (r.ConfigHash.Length!=64 || r.ConfigHash.Any(c=>!Uri.IsHexDigit(c)))))
            throw new IOException("Invalid installation receipt entries.");
        return r;
    }
    internal static bool Installed(string folder) {
        try {
            folder=Normalize(folder);
            var r=Read(folder);
            return r!=null && r.GameSha==Check(folder) && r.Files.Any(x=>x.RelativePath=="plugins/iv-coop.asi") &&
                r.Files.All(e=>File.Exists(Path.Combine(folder,e.RelativePath)) && Hash(Path.Combine(folder,e.RelativePath))==e.Hash)
                && File.Exists(Path.Combine(folder,"dinput8.dll"));
        } catch { return false; }
    }
    internal static void VerifyPayloadManifest(string payload) {
        string manifest=Path.Combine(payload,"LibertyLink-Version.txt");
        if(!File.Exists(manifest)||(File.GetAttributes(manifest)&FileAttributes.ReparsePoint)!=0||
           new FileInfo(manifest).Length>4096||!LauncherRelease.MatchesManifest(File.ReadAllText(manifest)))
            throw new IOException("Launcher payload is missing the exact current LibertyLink LLN3 protocol manifest. Update the launcher package.");
    }
    internal static bool Current(string folder,string payload) {
        try {
            VerifyPayloadManifest(payload);
            folder=Normalize(folder);
            return Installed(folder)&&Hash(Path.Combine(folder,"plugins/iv-coop.asi"))==VerifiedPayloadHash(payload);
        } catch { return false; }
    }
    internal static string VerifiedPayloadHash(string payload) {
        string source=Path.Combine(payload,"iv-coop.asi");
        string expected=File.ReadAllText(Path.Combine(payload,"SHA256SUMS.txt")).Split((char[]?)null,StringSplitOptions.RemoveEmptyEntries)[0];
        string actual=Hash(source);
        if(!actual.Equals(expected,StringComparison.OrdinalIgnoreCase)) throw new IOException("ASI checksum mismatch.");
        return actual;
    }
    internal static void Install(string folder, string payload) {
        VerifyPayloadManifest(payload);
        EnsureClosed();
        folder=Normalize(folder);
        string sha=Check(folder);
        string source=Path.Combine(payload,"iv-coop.asi");
        string expected=VerifiedPayloadHash(payload);
        var previous=Read(folder);
        if(previous!=null) {
            if(!Installed(folder)) throw new IOException("Existing installation is changed. Restore the original recorded module (including any .disabled rename) before upgrading. No files replaced.");
            string asi=Path.Combine(folder,"plugins/iv-coop.asi");
            if(Hash(asi)==expected)return;
            // Replace only our own receipt-verified module. Preserve the loader, config, saves and other mods.
            string receiptFile=Path.Combine(folder,ReceiptPath);
            byte[] oldAsi=File.ReadAllBytes(asi),oldReceipt=File.ReadAllBytes(receiptFile);
            byte[] replacement=File.ReadAllBytes(source);
            if(!Convert.ToHexString(SHA256.HashData(replacement)).Equals(expected,StringComparison.OrdinalIgnoreCase))throw new IOException("Payload changed during upgrade.");
            var next=new Receipt(sha,previous.Files.Select(e=>e.RelativePath=="plugins/iv-coop.asi"?new Entry(e.RelativePath,expected):e).ToList(),previous.ConfigHash);
            try {
                AtomicWrite(asi,replacement,true);
                AtomicWrite(receiptFile,JsonSerializer.SerializeToUtf8Bytes(next),true);
                if(!Current(folder,payload))throw new IOException("Post-upgrade verification failed.");
            } catch {
                AtomicWrite(asi,oldAsi,true);
                AtomicWrite(receiptFile,oldReceipt,true);
                throw;
            }
            return;
        }
        var pending=new List<(string Source,string Relative)>{(source,"plugins/iv-coop.asi")};
        if(!File.Exists(Path.Combine(folder,"dinput8.dll"))) pending.Add((Path.Combine(payload,"dinput8.dll"),"dinput8.dll"));
        if(pending.Any(e=>File.Exists(Path.Combine(folder,e.Relative)))) throw new IOException("Existing ASI belongs to another installation. No files replaced.");
        if(File.Exists(Path.Combine(folder,ConfigPath))) throw new IOException("Existing native configuration found. No files replaced.");
        var receipt=new Receipt(sha,new List<Entry>());
        try {
            foreach(var e in pending) {
                var bytes=File.ReadAllBytes(e.Source);
                var hash=Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();
                if(e.Relative=="plugins/iv-coop.asi" && !hash.Equals(expected,StringComparison.OrdinalIgnoreCase))
                    throw new IOException("ASI payload changed during installation.");
                if(e.Relative=="dinput8.dll") {
                    string loaderHash=File.ReadAllText(Path.Combine(payload,"LOADER-SHA256.txt")).Split((char[]?)null,StringSplitOptions.RemoveEmptyEntries)[0];
                    if(!hash.Equals(loaderHash,StringComparison.OrdinalIgnoreCase)) throw new IOException("Loader checksum mismatch.");
                }
                AtomicWrite(Path.Combine(folder,e.Relative),bytes);
                receipt.Files.Add(new Entry(e.Relative,hash));
            }
            AtomicWrite(Path.Combine(folder,ReceiptPath),JsonSerializer.SerializeToUtf8Bytes(receipt));
        } catch {
            foreach(var e in receipt.Files) {
                string p=Path.Combine(folder,e.RelativePath);
                if(File.Exists(p)&&Hash(p)==e.Hash) File.Delete(p);
            }
            throw;
        }
    }
    internal static void Remove(string folder) {
        EnsureClosed();
        folder=Normalize(folder);
        var r=Read(folder) ?? throw new IOException("No LibertyLink installation receipt.");
        foreach(var e in r.Files) {
            string p=Path.Combine(folder,e.RelativePath);
            if(File.Exists(p)&&Hash(p)!=e.Hash) throw new IOException($"Changed file {e.RelativePath}; refusing to remove it.");
        }
        // Leave the general ASI loader available to other mods, if any exist.
        bool others=Directory.Exists(Path.Combine(folder,"plugins")) &&
            Directory.EnumerateFiles(Path.Combine(folder,"plugins"),"*.asi").Any(f=>!Path.GetFileName(f).Equals("iv-coop.asi",StringComparison.OrdinalIgnoreCase));
        foreach(var e in r.Files) {
            string p=Path.Combine(folder,e.RelativePath);
            if(e.RelativePath=="dinput8.dll"&&others) continue;
            if(File.Exists(p)) File.Delete(p);
        }
        // Delete only the exact configuration version LibertyLink recorded.
        // Preserve legacy or user-edited config files rather than removing unknown data.
        string config=Path.Combine(folder,ConfigPath);
        if(File.Exists(config) && r.ConfigHash is not null &&
            Hash(config).Equals(r.ConfigHash,StringComparison.OrdinalIgnoreCase))
            File.Delete(config);
        SetSharedWorld(folder,false);
        File.Delete(Path.Combine(folder,ReceiptPath));
    }
    internal static bool ValidNickname(string value) => value.Length<=24 && (value.Length==0 || (value[0]!=' ' && value[^1]!=' ')) && value.All(ch=>(ch>='A'&&ch<='Z')||(ch>='a'&&ch<='z')||(ch>='0'&&ch<='9')||ch==' '||ch=='-'||ch=='_');
    // RC.1 predates receipt-side config hashes. Only adopt the exact LLMP
    // launcher grammar, and preserve the original bytes before replacing it.
    internal static bool IsLegacyNativeConfig(byte[] bytes) {
        if(bytes.Length==0||bytes.Length>512||bytes.Any(b=>b>127||b==0))return false;
        string[] lines=System.Text.Encoding.ASCII.GetString(bytes).Replace("\r\n","\n").Split('\n');
        if(lines.Length<2||lines.Length>3||lines[^1]!="")return false;
        string[] part=lines[0].Split(' ');
        if(part.Length!=5||part[2]!="1"||part[4].Length!=32||part[4].Any(c=>!Uri.IsHexDigit(c)))return false;
        if(!int.TryParse(part[1],out var n)||n<1024||n>65535)return false;
        bool Address(string value)=>System.Net.IPAddress.TryParse(value,out var a)&&a.AddressFamily==System.Net.Sockets.AddressFamily.InterNetwork;
        return Address(part[0])&&Address(part[3])&&(lines.Length==2||ValidNickname(lines[1]));
    }
    internal static string BackupLegacyNativeConfig(string configPath,byte[] before) {
        if(!IsLegacyNativeConfig(before))throw new IOException("Unknown existing native configuration; preserve it and review manually.");
        string backup=configPath+".backup-"+Guid.NewGuid().ToString("N");
        AtomicWrite(backup,before,false);
        if(!File.ReadAllBytes(backup).SequenceEqual(before))throw new IOException("Could not verify legacy configuration backup.");
        return backup;
    }
    // The shared-world test choice of the launcher. The game module accepts only
    // this fixed list; without the file the shared world stays off.
    internal const string SharedWorldPath = "plugins/llmp-qa.txt";
    internal const string SharedWorldSwitches = "LLMP_SYNC_ENVIRONMENT=1\r\nLLMP_SYNC_WEATHER_TEST=1\r\nLLMP_SYNC_HOST_WORLD=1\r\nLLMP_SYNC_AMBIENT_PEDS=1\r\nLLMP_SYNC_AMBIENT_VEHICLES=1\r\nLLMP_SYNC_MOVING_TRAFFIC=1\r\nLLMP_SYNC_MOVING_TRAFFIC_VISUAL_TEST=1\r\nLLMP_WINDOWS_REPLICA_MODE=full\r\n";
    // Written by build 01a64225. Ours too: migrate only its exact bytes;
    // the two now separate switches must no longer stay on by default.
    const string PreviousSharedWorldSwitches = "LLMP_SYNC_ENVIRONMENT=1\r\nLLMP_SYNC_WEATHER_TEST=1\r\nLLMP_SYNC_HOST_WORLD=1\r\nLLMP_SYNC_AMBIENT_PEDS=1\r\nLLMP_SYNC_AMBIENT_VEHICLES=1\r\nLLMP_SYNC_MOVING_TRAFFIC=1\r\nLLMP_SYNC_MOVING_TRAFFIC_VISUAL_TEST=1\r\nLLMP_SYNC_THIN_GUEST_POPULATION=1\r\nLLMP_SYNC_TAKE_HOST_CARS=1\r\nLLMP_WINDOWS_REPLICA_MODE=full\r\n";
    // Returns false if a hand-made file is there: it is left alone, and it decides.
    internal static bool SetSharedWorld(string folder,bool on) {
        folder=Normalize(folder);
        string path=Path.Combine(folder,SharedWorldPath);
        string parent=Path.GetDirectoryName(path)!;
        byte[] current=System.Text.Encoding.ASCII.GetBytes(SharedWorldSwitches);
        byte[] previous=System.Text.Encoding.ASCII.GetBytes(PreviousSharedWorldSwitches);
        // GetAttributes (unlike File.Exists) also detects dangling links.
        static FileAttributes? ExistingAttributes(string file) {
            try { return File.GetAttributes(file); }
            catch(FileNotFoundException) { return null; }
            catch(DirectoryNotFoundException) { return null; }
        }
        bool SafeParent() => ExistingAttributes(parent) is not FileAttributes flags ||
            (flags&(FileAttributes.Directory|FileAttributes.ReparsePoint))==FileAttributes.Directory;
        byte[]? ManagedBytes() {
            if(!SafeParent()||ExistingAttributes(path) is not FileAttributes flags||
               (flags&(FileAttributes.Directory|FileAttributes.ReparsePoint))!=0) return null;
            long length=new FileInfo(path).Length;
            if(length!=current.Length&&length!=previous.Length) return null;
            byte[] bytes=File.ReadAllBytes(path);
            return bytes.SequenceEqual(current)||bytes.SequenceEqual(previous)?bytes:null;
        }
        if(!SafeParent()) return false;
        if(ExistingAttributes(path) is not null) {
            byte[]? owned=ManagedBytes();
            if(owned is null) return false;
            if(!on) {
                if(ManagedBytes() is not byte[] confirmed||!confirmed.SequenceEqual(owned)) return false;
                File.Delete(path);
            } else if(owned.SequenceEqual(previous)) {
                if(!Installed(folder)) throw new IOException("Install a verified ASI payload first.");
                // Verify ownership again after the installation check; a
                // hand-edited, missing, or redirected file is never migrated.
                if(ManagedBytes() is not byte[] confirmed||!confirmed.SequenceEqual(previous)) return false;
                AtomicWrite(path,current,true);
            }
            return true;
        }
        if(on) {
            if(!Installed(folder)) throw new IOException("Install a verified ASI payload first.");
            if(!SafeParent()||ExistingAttributes(path) is not null) return false;
            AtomicWrite(path,current);
        }
        return true;
    }
    internal static void Configure(string folder,string ip,int port,string bind,string token,string nickname="") {
        if(!ValidNickname(nickname))throw new IOException("Invalid nickname.");
        folder=Normalize(folder);
        if(!Installed(folder)) throw new IOException("Install a verified ASI payload first.");
        string receiptPath=Path.Combine(folder,ReceiptPath);
        var receipt=Read(folder) ?? throw new IOException("No LibertyLink installation receipt.");
        string configPath=Path.Combine(folder,ConfigPath);
        byte[]? oldConfig=File.Exists(configPath)?File.ReadAllBytes(configPath):null;
        if(oldConfig is not null) {
            if(receipt.ConfigHash is null) BackupLegacyNativeConfig(configPath,oldConfig);
            else if(!Convert.ToHexString(SHA256.HashData(oldConfig)).Equals(receipt.ConfigHash,StringComparison.OrdinalIgnoreCase))
                throw new IOException("The native configuration was edited outside LibertyLink. Back it up before changing it.");
        }
        byte[] configBytes=System.Text.Encoding.ASCII.GetBytes($"{ip} {port} 1 {bind} {token}\n{nickname}\n");
        var next=receipt with { ConfigHash=Convert.ToHexString(SHA256.HashData(configBytes)).ToLowerInvariant() };
        byte[] oldReceipt=File.ReadAllBytes(receiptPath);
        try {
            AtomicWrite(configPath,configBytes,true);
            AtomicWrite(receiptPath,JsonSerializer.SerializeToUtf8Bytes(next),true);
        } catch {
            if(oldConfig is null) { if(File.Exists(configPath)) File.Delete(configPath); }
            else AtomicWrite(configPath,oldConfig,true);
            AtomicWrite(receiptPath,oldReceipt,true);
            throw;
        }
    }
}
