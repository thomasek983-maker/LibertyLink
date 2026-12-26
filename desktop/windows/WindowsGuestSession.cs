// SPDX-License-Identifier: GPL-3.0-only
using System.Diagnostics;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace LibertyLink;

internal static class WindowsGuestSession
{
    internal sealed record Draft(string Directory, int SlotCount) {
        internal string DocumentsDirectory => Path.Combine(Directory,"Documents");
        internal string ProfilesDirectory => Path.Combine(DocumentsDirectory,"Rockstar Games","GTA IV","Profiles");
    }
    private record Entry(string Profile, string Slot, long Bytes, string Sha256);
    private record Manifest(int Schema, Entry[] Slots);
    private const int ManifestSchema = 2;
    private const long MaxManifestBytes = 64 * 1024;
    private static readonly Regex SessionName = new(@"^[0-9a-f]{32}\z", RegexOptions.CultureInvariant);
    private const int MaxSlots = 128;
    private const long MaxSlotBytes = 32 * 1024 * 1024;
    private const long MaxTotalBytes = 128 * 1024 * 1024;
    private static readonly Regex ProfileName = new(@"^[0-9A-Fa-f]{8,16}\z", RegexOptions.CultureInvariant);
    private static readonly Regex SlotName = new(@"^SGTA4[0-9]{2}\z", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);

    // LAN guest play deliberately uses the player's existing local save profile.
    // The verified snapshot is a backup, not live isolation or synchronization.
    // This notice is informational: remote endpoints no longer block PLAY.
    internal static string DescribeSaveMode(bool ownLocalRelay, bool cz) =>
        ownLocalRelay
            ? (cz ? "Hostitel: hra používá vaše místní savy. Před spuštěním se vytvoří záloha."
                  : "Host: the game uses your local saves. A snapshot is created before launch.")
            : (cz ? "LAN host (připojený hráč): hra používá vaše vlastní místní savy; hra i cloud je mohou změnit. Izolace ani synchronizace nejsou ověřeny. Doporučujeme vypnout cloudové savy ručně."
                  : "LAN guest: the game uses your own local saves; the game and cloud may change them. Isolation and synchronization are not verified. Disable cloud saves manually if desired.");


    internal static Draft PrepareForCurrentUser(bool confirmedCloudOff) =>
        Prepare(Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments),
                Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                confirmedCloudOff, EnsureGameClosed);

    private static void EnsureGameClosed()
    {
        foreach (string name in new[] { "GTAIV", "PlayGTAIV" }) {
            var processes = Process.GetProcessesByName(name);
            foreach (var process in processes) process.Dispose();
            if (processes.Length != 0) throw new IOException("Close GTA IV and its game launcher before preparing guest saves.");
        }
    }

    private static FileAttributes? GetAttributesIfPresent(string path)
    {
        try { return File.GetAttributes(path); }
        catch (FileNotFoundException) { return null; }
        catch (DirectoryNotFoundException) { return null; }
    }

    private static void RequireDirectory(string path)
    {
        var attrs = File.GetAttributes(path);
        if ((attrs & (FileAttributes.Directory | FileAttributes.ReparsePoint)) != FileAttributes.Directory)
            throw new IOException("Guest save preparation requires real directories without redirection or links.");
    }

    private static void RequireFile(string path)
    {
        var attrs = File.GetAttributes(path);
        if ((attrs & (FileAttributes.Directory | FileAttributes.ReparsePoint)) != 0)
            throw new IOException("Refusing a linked or non-file save entry.");
    }

    private static string LocalDirectory(string path) => WindowsSaveFileEvidence.RequireDirectoryTree(path);

    private static void EnsureChildDirectory(string path)
    {
        if (GetAttributesIfPresent(path) is null) Directory.CreateDirectory(path);
        RequireDirectory(path);
    }

    private static bool ContainsPath(string parent, string candidate)
    {
        string p = Path.TrimEndingDirectorySeparator(parent);
        string c = Path.TrimEndingDirectorySeparator(candidate);
        string prefix = Path.EndsInDirectorySeparator(p) ? p : p + Path.DirectorySeparatorChar;
        return c.Equals(p, StringComparison.OrdinalIgnoreCase) || c.StartsWith(prefix, StringComparison.OrdinalIgnoreCase);
    }

    internal static Draft Prepare(string documents, string localAppData, bool confirmedCloudOff, Action ensureClosed)
    {
        if (!confirmedCloudOff)
            throw new IOException("Confirm that both Steam and Rockstar cloud saves are disabled before preparing a guest copy.");
        ensureClosed();
        string docs = LocalDirectory(documents);
        string local = LocalDirectory(localAppData);
        string rockstar = Path.Combine(docs, "Rockstar Games");
        string game = Path.Combine(rockstar, "GTA IV");
        string profiles = Path.Combine(game, "Profiles");
        foreach (string path in new[] { rockstar, game, profiles }) RequireDirectory(path);

        string liberty = Path.Combine(local, "LibertyLink");
        string root = Path.Combine(liberty, "guest-sessions");
        if (ContainsPath(game, root) || ContainsPath(root, game))
            throw new IOException("The draft location overlaps the game save tree.");
        EnsureChildDirectory(liberty);
        EnsureChildDirectory(root);
        string lockPath = Path.Combine(root, ".prepare.lock");
        if (GetAttributesIfPresent(lockPath) is not null) RequireFile(lockPath);
        using var sessionLock = new FileStream(lockPath, FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None);
        WindowsSaveFileEvidence.RequireOpenedFile(sessionLock,lockPath);
        if (Directory.EnumerateFileSystemEntries(root, ".pending-*").Any())
            throw new IOException("An incomplete guest draft exists under LibertyLink/guest-sessions. Keep it for inspection and move it outside that folder before retrying. No save was restored.");

        var slots = new List<(string Profile, string Slot, string Path, FileStream Input, WindowsSaveFileEvidence.Identity Identity)>();
        long bytes = 0;
        try {
            foreach (string profile in Directory.EnumerateDirectories(profiles)) {
                RequireDirectory(profile);
                string name = Path.GetFileName(profile);
                if (!ProfileName.IsMatch(name)) continue;
                foreach (string path in Directory.EnumerateFiles(profile)) {
                    string slot = Path.GetFileName(path);
                    if (!SlotName.IsMatch(slot)) continue;
                    RequireFile(path);
                    var input = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read);
                    try { slots.Add((name, slot, path, input, WindowsSaveFileEvidence.RequireOpenedFile(input,path))); }
                    catch { input.Dispose(); throw; }
                    if (slots.Count > MaxSlots || input.Length <= 0 || input.Length > MaxSlotBytes ||
                        (bytes += input.Length) > MaxTotalBytes)
                        throw new IOException("Guest save slots exceed the supported size or count.");
                }
            }
            if (slots.Count == 0) throw new IOException("No supported story save slots were found for the guest draft.");

            string id = Guid.NewGuid().ToString("N");
            string pending = Path.Combine(root, ".pending-" + id);
            string ready = Path.Combine(root, id);
            Directory.CreateDirectory(pending);
            RequireDirectory(pending);
            var entries = new List<Entry>();
            var copiedIdentities=new Dictionary<(string Profile,string Slot),WindowsSaveFileEvidence.Identity>();
            var pendingDraft=new Draft(pending,slots.Count);
            // Mirror the game's known Documents layout under a new session.
            // No registry/environment redirection or game launch is performed.
            string draftDocuments=pendingDraft.DocumentsDirectory;
            string draftRockstar=Path.Combine(draftDocuments,"Rockstar Games");
            string draftGame=Path.Combine(draftRockstar,"GTA IV");
            foreach(string path in new[]{draftDocuments,draftRockstar,draftGame,pendingDraft.ProfilesDirectory})
                EnsureChildDirectory(path);
            foreach (var slot in slots.OrderBy(s => s.Profile, StringComparer.Ordinal).ThenBy(s => s.Slot, StringComparer.Ordinal)) {
                string folder = Path.Combine(pendingDraft.ProfilesDirectory, slot.Profile);
                Directory.CreateDirectory(folder);
                RequireDirectory(folder);
                string output = Path.Combine(folder, slot.Slot);
                string digest = Convert.ToHexString(SHA256.HashData(slot.Input));
                slot.Input.Position = 0;
                using (var copy = new FileStream(output, FileMode.CreateNew, FileAccess.ReadWrite, FileShare.None)) {
                    var identity=WindowsSaveFileEvidence.RequireOpenedFile(copy,output);
                    copiedIdentities.Add((slot.Profile,slot.Slot),identity);
                    slot.Input.CopyTo(copy);copy.Flush(true);
                    if(WindowsSaveFileEvidence.RequireOpenedFile(copy,output)!=identity)throw new IOException("Guest copy handle changed during preparation.");
                }
                entries.Add(new Entry(slot.Profile, slot.Slot, slot.Input.Length, digest));
            }

            string manifest = Path.Combine(pending, "manifest.json");
            WindowsSaveFileEvidence.Identity manifestCreated;
            using (var stream = new FileStream(manifest, FileMode.CreateNew, FileAccess.ReadWrite, FileShare.None)) {
                manifestCreated=WindowsSaveFileEvidence.RequireOpenedFile(stream,manifest);
                JsonSerializer.Serialize(stream, new Manifest(ManifestSchema,entries.ToArray()));stream.Flush(true);
                if(WindowsSaveFileEvidence.RequireOpenedFile(stream,manifest)!=manifestCreated)throw new IOException("Guest manifest handle changed during preparation.");
            }
            ensureClosed();
            RequireDirectory(pending);
            RequireFile(manifest);
            using (var stream = File.OpenRead(manifest)) {
                var identity=WindowsSaveFileEvidence.RequireOpenedFile(stream,manifest);
                if(identity!=manifestCreated)throw new IOException("Guest manifest identity changed during preparation.");
                var reread=JsonSerializer.Deserialize<Manifest>(stream);
                if (reread?.Schema!=ManifestSchema || reread.Slots is null || !reread.Slots.SequenceEqual(entries))
                    throw new IOException("The guest draft manifest could not be verified.");
                WindowsSaveFileEvidence.VerifyStillSame(stream,manifest,identity);
            }
            foreach (var entry in entries) {
                string profilesCopy = pendingDraft.ProfilesDirectory;
                string profileCopy = Path.Combine(profilesCopy,entry.Profile);
                RequireDirectory(profilesCopy);
                RequireDirectory(profileCopy);
                string path = Path.Combine(profileCopy,entry.Slot);
                RequireFile(path);
                using var verified = File.OpenRead(path);
                var identity=WindowsSaveFileEvidence.RequireOpenedFile(verified,path);
                if(identity!=copiedIdentities[(entry.Profile,entry.Slot)])throw new IOException("Guest copy identity changed during preparation.");
                if (verified.Length != entry.Bytes || Convert.ToHexString(SHA256.HashData(verified)) != entry.Sha256)
                    throw new IOException("The guest draft did not verify against the source save.");
                WindowsSaveFileEvidence.VerifyStillSame(verified,path,identity);
            }
            foreach (var slot in slots) {
                var entry=entries.Single(e=>e.Profile==slot.Profile&&e.Slot==slot.Slot);
                slot.Input.Position=0;
                if(slot.Input.Length!=entry.Bytes || Convert.ToHexString(SHA256.HashData(slot.Input))!=entry.Sha256)
                    throw new IOException("A source save changed during guest draft preparation.");
                WindowsSaveFileEvidence.VerifyStillSame(slot.Input,slot.Path,slot.Identity);
            }
            // Detect newly created or removed supported slots, not just
            // changes to the still-open original objects.
            var currentPaths=new List<string>();
            foreach(string profile in Directory.EnumerateDirectories(profiles)){
                RequireDirectory(profile);if(!ProfileName.IsMatch(Path.GetFileName(profile)))continue;
                foreach(string path in Directory.EnumerateFiles(profile))if(SlotName.IsMatch(Path.GetFileName(path))){RequireFile(path);currentPaths.Add(path);}
            }
            if(!currentPaths.OrderBy(path=>path,StringComparer.Ordinal).SequenceEqual(slots.Select(slot=>slot.Path).OrderBy(path=>path,StringComparer.Ordinal)))
                throw new IOException("The source save list changed during guest draft preparation.");
            // A crash or verification failure leaves the staging directory
            // intact. No recovery operation replaces or removes source files.
            Directory.Move(pending, ready);
            var result=VerifyReadyDraft(ready,docs,local);
            string readyManifest=Path.Combine(ready,"manifest.json");
            using(var file=File.OpenRead(readyManifest))if(WindowsSaveFileEvidence.RequireOpenedFile(file,readyManifest)!=manifestCreated)throw new IOException("Published guest manifest identity changed.");
            foreach(var entry in entries){
                string final=Path.Combine(result.ProfilesDirectory,entry.Profile,entry.Slot);
                using var file=File.OpenRead(final);
                if(WindowsSaveFileEvidence.RequireOpenedFile(file,final)!=copiedIdentities[(entry.Profile,entry.Slot)])throw new IOException("Published guest slot identity changed.");
            }
            return result;
        } finally {
            foreach (var slot in slots) slot.Input.Dispose();
        }
    }

    // Revalidate a NEW, untouched draft immediately before a future native
    // isolated launch. Do not repair, overwrite, guess or accept old drafts.
    internal static Draft VerifyReadyDraft(string directory,string documents,string localAppData)
    {
        string docs=LocalDirectory(documents), local=LocalDirectory(localAppData);
        string root=Path.Combine(local,"LibertyLink","guest-sessions");
        string sourceRockstar=Path.Combine(docs,"Rockstar Games");
        string sourceGame=Path.Combine(sourceRockstar,"GTA IV");
        string source=Path.Combine(sourceGame,"Profiles");
        foreach(string path in new[]{sourceRockstar,sourceGame,source})RequireDirectory(path);
        string candidate=LocalDirectory(directory);
        if(!SessionName.IsMatch(Path.GetFileName(candidate)) ||
           !string.Equals(Path.GetDirectoryName(candidate),root,StringComparison.OrdinalIgnoreCase) ||
           ContainsPath(sourceGame,candidate) || ContainsPath(candidate,sourceGame))
            throw new IOException("Not an isolated LibertyLink ready guest session.");
        string[] rootEntries=Directory.EnumerateFileSystemEntries(candidate).Take(3).Select(path=>Path.GetFileName(path)??"").ToArray();
        if(rootEntries.Length!=2||!rootEntries.Contains("manifest.json",StringComparer.OrdinalIgnoreCase)||!rootEntries.Contains("Documents",StringComparer.OrdinalIgnoreCase))
            throw new IOException("Unexpected file or directory in the ready guest draft root.");
        string manifestPath=Path.Combine(candidate,"manifest.json");
        RequireFile(manifestPath);
        using var manifestFile=File.OpenRead(manifestPath);
        var manifestIdentity=WindowsSaveFileEvidence.RequireOpenedFile(manifestFile,manifestPath);
        if(manifestFile.Length<=0||manifestFile.Length>MaxManifestBytes)throw new IOException("Invalid guest manifest size.");
        Manifest? manifest;
        try{manifest=JsonSerializer.Deserialize<Manifest>(manifestFile);}
        catch(JsonException error){throw new IOException("Invalid guest draft manifest.",error);}
        if(manifest?.Schema!=ManifestSchema||manifest.Slots is null||manifest.Slots.Length==0||manifest.Slots.Length>MaxSlots)
            throw new IOException("Guest draft schema unsupported; prepare a new session.");
        var draft=new Draft(candidate,manifest.Slots.Length);
        foreach (var path in new[]{draft.DocumentsDirectory,Path.Combine(draft.DocumentsDirectory,"Rockstar Games"),
                Path.Combine(draft.DocumentsDirectory,"Rockstar Games","GTA IV"),draft.ProfilesDirectory})RequireDirectory(path);
        foreach(var pair in new[]{
            (draft.DocumentsDirectory,"Rockstar Games"),
            (Path.Combine(draft.DocumentsDirectory,"Rockstar Games"),"GTA IV"),
            (Path.Combine(draft.DocumentsDirectory,"Rockstar Games","GTA IV"),"Profiles")}){
            string[] children=Directory.EnumerateFileSystemEntries(pair.Item1).Take(2).ToArray();
            if(children.Length!=1||!Path.GetFileName(children[0]).Equals(pair.Item2,StringComparison.OrdinalIgnoreCase))
                throw new IOException("Unexpected file or directory in the isolated Documents tree.");
        }
        var seen=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var held=new List<(string Path,FileStream Input,WindowsSaveFileEvidence.Identity Identity,Entry Entry)>();
        long total=0;
        try{
            foreach(var entry in manifest.Slots){
                if(entry is null||entry.Profile is null||entry.Slot is null||entry.Sha256 is null||
                    !ProfileName.IsMatch(entry.Profile)||!SlotName.IsMatch(entry.Slot)||
                    entry.Bytes<=0||entry.Bytes>MaxSlotBytes||(total+=entry.Bytes)>MaxTotalBytes||
                    entry.Sha256.Length!=64||entry.Sha256.Any(c=>!Uri.IsHexDigit(c))||
                    !seen.Add(entry.Profile+"/"+entry.Slot))throw new IOException("Invalid guest slot manifest entry.");
                string folder=Path.Combine(draft.ProfilesDirectory,entry.Profile);RequireDirectory(folder);
                string file=Path.Combine(folder,entry.Slot);RequireFile(file);
                var input=File.OpenRead(file);
                try{
                    var identity=WindowsSaveFileEvidence.RequireOpenedFile(input,file);
                    if(input.Length!=entry.Bytes||!Convert.ToHexString(SHA256.HashData(input)).Equals(entry.Sha256,StringComparison.OrdinalIgnoreCase))
                        throw new IOException("Guest draft slot failed verification; prepare a fresh session.");
                    held.Add((file,input,identity,entry));
                }catch{input.Dispose();throw;}
            }
            // Every draft slot remains read-locked while the exact directory
            // set and every opened object are checked again.
            var found=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach(string profile in Directory.EnumerateFileSystemEntries(draft.ProfilesDirectory)){
                RequireDirectory(profile);string name=Path.GetFileName(profile);
                if(!ProfileName.IsMatch(name)||!manifest.Slots.Any(e=>e.Profile.Equals(name,StringComparison.OrdinalIgnoreCase)))
                    throw new IOException("Guest draft has an unrecorded profile.");
                foreach(string entry in Directory.EnumerateFileSystemEntries(profile)){
                    RequireFile(entry);string key=name+"/"+Path.GetFileName(entry);
                    if(!seen.Contains(key)||!found.Add(key))throw new IOException("Guest draft has an unrecorded or duplicate file.");
                }
            }
            if(found.Count!=seen.Count)throw new IOException("Guest draft slot list changed during verification.");
            foreach(var slot in held){
                slot.Input.Position=0;
                if(slot.Input.Length!=slot.Entry.Bytes||!Convert.ToHexString(SHA256.HashData(slot.Input)).Equals(slot.Entry.Sha256,StringComparison.OrdinalIgnoreCase))
                    throw new IOException("Guest draft slot changed during verification.");
                WindowsSaveFileEvidence.VerifyStillSame(slot.Input,slot.Path,slot.Identity);
            }
            string[] finalRoot=Directory.EnumerateFileSystemEntries(candidate).Take(3).Select(path=>Path.GetFileName(path)??"").ToArray();
            if(finalRoot.Length!=2||!finalRoot.Contains("manifest.json",StringComparer.OrdinalIgnoreCase)||!finalRoot.Contains("Documents",StringComparer.OrdinalIgnoreCase))
                throw new IOException("Unexpected file or directory in the ready guest draft root.");
        }finally{foreach(var slot in held)slot.Input.Dispose();}
        WindowsSaveFileEvidence.VerifyStillSame(manifestFile,manifestPath,manifestIdentity);
        return draft;
    }
}
