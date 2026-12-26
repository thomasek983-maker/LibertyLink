// SPDX-License-Identifier: GPL-3.0-only
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace LibertyLink;

// Snapshot only Complete Edition story saves before a co-op session.
// No game save is moved, edited, restored or sent over the network.
internal static class WindowsSaveBackup
{
    internal record SavedFile(string Profile, string Slot, string Sha256, long Bytes);
    internal record Snapshot(string? Directory, int Count);
    private record Source(string Profile,string Slot,string Path,FileStream Input,WindowsSaveFileEvidence.Identity Identity);
    private const int MaxFiles = 128;
    private const long MaxFileBytes = 32 * 1024 * 1024;
    private const long MaxTotalBytes = 128 * 1024 * 1024;
    private static readonly Regex ProfileName = new(@"^[0-9A-Fa-f]{8,16}\z", RegexOptions.CultureInvariant);
    private static readonly Regex SlotName = new(@"^SGTA4[0-9]{2}\z", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);

    private static void PlainDirectory(string directory) => WindowsSaveFileEvidence.RequireDirectoryTree(directory);
    private static void PlainFile(string file){
        if((File.GetAttributes(file)&(FileAttributes.Directory|FileAttributes.ReparsePoint))!=0)
            throw new IOException("Refusing to back up a linked save file.");
    }
    private static string Digest(Stream input) => Convert.ToHexString(SHA256.HashData(input)).ToLowerInvariant();
    private static bool Nested(string child, string parent)
    {
        string p=Path.TrimEndingDirectorySeparator(Path.GetFullPath(parent));
        string c=Path.TrimEndingDirectorySeparator(Path.GetFullPath(child));
        return c.Equals(p,StringComparison.OrdinalIgnoreCase)||c.StartsWith(Path.EndsInDirectorySeparator(p)?p:p+Path.DirectorySeparatorChar,StringComparison.OrdinalIgnoreCase);
    }
    private static List<(string Profile,string Slot,string Path)> Candidates(string profiles){
        var candidates=new List<(string Profile,string Slot,string Path)>();
        PlainDirectory(profiles);
        foreach(string profile in Directory.GetDirectories(profiles)){
            string name=Path.GetFileName(profile);if(!ProfileName.IsMatch(name))continue;
            PlainDirectory(profile);
            foreach(string file in Directory.GetFiles(profile)){
                string slot=Path.GetFileName(file);if(!SlotName.IsMatch(slot))continue;
                PlainFile(file);candidates.Add((name,slot,file));if(candidates.Count>MaxFiles)throw new IOException("Too many save files to back up safely.");
            }
        }
        return candidates.OrderBy(x=>x.Profile,StringComparer.Ordinal).ThenBy(x=>x.Slot,StringComparer.Ordinal).ToList();
    }
    internal static Snapshot CreateForCurrentUser()
    {
        string docs=Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments);
        string appData=Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
        if(string.IsNullOrEmpty(docs)||string.IsNullOrEmpty(appData))throw new IOException("Cannot locate the Windows Documents and local application data folders.");
        return Create(docs,appData);
    }
    internal static Snapshot Create(string documents,string localAppData)
    {
        string docs=WindowsSaveFileEvidence.RequireDirectoryTree(documents),local=WindowsSaveFileEvidence.RequireDirectoryTree(localAppData);
        string rockstar=Path.Combine(docs,"Rockstar Games"),game=Path.Combine(rockstar,"GTA IV"),profiles=Path.Combine(game,"Profiles");
        foreach(string dir in new[]{rockstar,game,profiles}){
            try{PlainDirectory(dir);}catch(FileNotFoundException){return new Snapshot(null,0);}catch(DirectoryNotFoundException){return new Snapshot(null,0);}
        }
        string liberty=Path.Combine(local,"LibertyLink"),backups=Path.Combine(liberty,"save-backups");
        if(Nested(backups,game)||Nested(game,backups))throw new IOException("Save backup destination overlaps the original save folder.");
        var candidates=Candidates(profiles);if(candidates.Count==0)return new Snapshot(null,0);
        var sources=new List<Source>();long total=0;
        try{
            // Hold every supported source read-only with write/delete denied for
            // the entire snapshot, not one slot at a time.
            foreach(var c in candidates){
                var input=new FileStream(c.Path,FileMode.Open,FileAccess.Read,FileShare.Read);
                try{
                    var id=WindowsSaveFileEvidence.RequireOpenedFile(input,c.Path);
                    long length=input.Length;if(length<=0||length>MaxFileBytes||total+length>MaxTotalBytes)throw new IOException("Save backup exceeds the supported size limit.");
                    total+=length;sources.Add(new Source(c.Profile,c.Slot,c.Path,input,id));
                }catch{input.Dispose();throw;}
            }
            Directory.CreateDirectory(liberty);PlainDirectory(liberty);Directory.CreateDirectory(backups);PlainDirectory(backups);
            string key=DateTime.UtcNow.ToString("yyyyMMdd-HHmmss")+"-"+Guid.NewGuid().ToString("N");
            string pending=Path.Combine(backups,".pending-"+key),finished=Path.Combine(backups,key);
            Directory.CreateDirectory(pending);PlainDirectory(pending);
            var entries=new List<SavedFile>();var copied=new Dictionary<(string,string),WindowsSaveFileEvidence.Identity>();
            foreach(var c in sources){
                string folder=Path.Combine(pending,c.Profile);Directory.CreateDirectory(folder);PlainDirectory(folder);
                string output=Path.Combine(folder,c.Slot);long length=c.Input.Length;string digest=Digest(c.Input);c.Input.Position=0;
                using(var copy=new FileStream(output,FileMode.CreateNew,FileAccess.ReadWrite,FileShare.None)){
                    var id=WindowsSaveFileEvidence.RequireOpenedFile(copy,output);copied.Add((c.Profile,c.Slot),id);
                    c.Input.CopyTo(copy);copy.Flush(true);copy.Position=0;
                    if(copy.Length!=length||Digest(copy)!=digest||WindowsSaveFileEvidence.RequireOpenedFile(copy,output)!=id)throw new IOException("Save backup verification failed.");
                }
                using(var verify=File.OpenRead(output)){
                    var id=WindowsSaveFileEvidence.RequireOpenedFile(verify,output);
                    if(id!=copied[(c.Profile,c.Slot)]||verify.Length!=length||Digest(verify)!=digest)throw new IOException("Save backup path or contents changed.");
                    WindowsSaveFileEvidence.VerifyStillSame(verify,output,id);
                }
                entries.Add(new SavedFile(c.Profile,c.Slot,digest,length));
            }
            string manifest=Path.Combine(pending,"manifest.json");var bytes=JsonSerializer.SerializeToUtf8Bytes(entries);
            WindowsSaveFileEvidence.Identity manifestId;
            using(var output=new FileStream(manifest,FileMode.CreateNew,FileAccess.ReadWrite,FileShare.None)){
                manifestId=WindowsSaveFileEvidence.RequireOpenedFile(output,manifest);output.Write(bytes);output.Flush(true);output.Position=0;
                if(output.Length!=bytes.Length||!SHA256.HashData(output).AsSpan().SequenceEqual(SHA256.HashData(bytes))||WindowsSaveFileEvidence.RequireOpenedFile(output,manifest)!=manifestId)throw new IOException("Save backup manifest changed.");
            }
            // Check the complete source set and every still-open source before
            // publishing. A later cloud/launcher change is not certified.
            if(!Candidates(profiles).SequenceEqual(candidates))throw new IOException("Source save list changed during the snapshot; close GTA IV and retry.");
            for(int i=0;i<sources.Count;i++){
                var c=sources[i];var entry=entries[i];c.Input.Position=0;
                if(c.Input.Length!=entry.Bytes||Digest(c.Input)!=entry.Sha256)throw new IOException("Source save changed during the snapshot; close GTA IV and retry.");
                WindowsSaveFileEvidence.VerifyStillSame(c.Input,c.Path,c.Identity);
            }
            Directory.Move(pending,finished);PlainDirectory(finished);
            string finalManifest=Path.Combine(finished,"manifest.json");
            using(var check=File.OpenRead(finalManifest))if(WindowsSaveFileEvidence.RequireOpenedFile(check,finalManifest)!=manifestId||!SHA256.HashData(check).AsSpan().SequenceEqual(SHA256.HashData(bytes)))throw new IOException("Published save backup manifest changed.");
            foreach(var e in entries){
                string path=Path.Combine(finished,e.Profile,e.Slot);using var check=File.OpenRead(path);
                if(WindowsSaveFileEvidence.RequireOpenedFile(check,path)!=copied[(e.Profile,e.Slot)]||check.Length!=e.Bytes||Digest(check)!=e.Sha256)throw new IOException("Published save backup slot changed.");
            }
            return new Snapshot(finished,entries.Count);
        }finally{
            // Partial independently owned backup directories are retained for
            // inspection. No automatic recursive delete/restore/overwrite.
            foreach(var c in sources)c.Input.Dispose();
        }
    }
}
