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
    private const int MaxFiles = 128;
    private const long MaxFileBytes = 32 * 1024 * 1024;
    private const long MaxTotalBytes = 128 * 1024 * 1024;
    private static readonly Regex ProfileName = new("^[0-9A-Fa-f]{8,16}$", RegexOptions.CultureInvariant);
    private static readonly Regex SlotName = new("^SGTA4[0-9]{2}$", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);

    private static void PlainDirectory(string directory)
    {
        if ((File.GetAttributes(directory) & (FileAttributes.Directory | FileAttributes.ReparsePoint)) != FileAttributes.Directory)
            throw new IOException("Save backup requires a real directory, not a redirected link.");
    }
    private static string Digest(Stream input) => Convert.ToHexString(SHA256.HashData(input)).ToLowerInvariant();
    private static bool Nested(string child, string parent)
    {
        string p = Path.TrimEndingDirectorySeparator(Path.GetFullPath(parent));
        string c = Path.TrimEndingDirectorySeparator(Path.GetFullPath(child));
        return c.Equals(p, StringComparison.OrdinalIgnoreCase) || c.StartsWith(p + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase);
    }
    internal static Snapshot CreateForCurrentUser()
    {
        string docs = Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments);
        string appData = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
        if (string.IsNullOrEmpty(docs) || string.IsNullOrEmpty(appData))
            throw new IOException("Cannot locate the Windows Documents and local application data folders.");
        PlainDirectory(docs);
        PlainDirectory(appData);
        return Create(docs, appData);
    }
    internal static Snapshot Create(string documents, string localAppData)
    {
        PlainDirectory(documents);
        PlainDirectory(localAppData);
        string rockstar = Path.Combine(documents, "Rockstar Games");
        string game = Path.Combine(rockstar, "GTA IV");
        string profiles = Path.Combine(game, "Profiles");
        // Walk these exact known folders without following junctions/symlinks.
        foreach (string dir in new[]{rockstar, game, profiles}) {
            if (!Directory.Exists(dir)) return new Snapshot(null, 0);
            PlainDirectory(dir);
        }
        string liberty = Path.Combine(localAppData, "LibertyLink");
        string backups = Path.Combine(liberty, "save-backups");
        if (Nested(backups, game) || Nested(game, backups))
            throw new IOException("Save backup destination overlaps the original save folder.");
        var candidates = new List<(string Profile, string Slot, string Path)>();
        foreach (string profile in Directory.GetDirectories(profiles)) {
            string name = Path.GetFileName(profile);
            if (!ProfileName.IsMatch(name)) continue;
            PlainDirectory(profile);
            foreach (string file in Directory.GetFiles(profile)) {
                string slot = Path.GetFileName(file);
                if (!SlotName.IsMatch(slot)) continue;
                if ((File.GetAttributes(file) & (FileAttributes.Directory | FileAttributes.ReparsePoint)) != 0)
                    throw new IOException("Refusing to back up a linked save file.");
                candidates.Add((name, slot, file));
                if (candidates.Count > MaxFiles) throw new IOException("Too many save files to back up safely.");
            }
        }
        if (candidates.Count == 0) return new Snapshot(null, 0);
        // Never create a directory via an already-redirected location.
        Directory.CreateDirectory(liberty); PlainDirectory(liberty);
        Directory.CreateDirectory(backups); PlainDirectory(backups);
        string key = DateTime.UtcNow.ToString("yyyyMMdd-HHmmss") + "-" + Guid.NewGuid().ToString("N");
        string pending = Path.Combine(backups, ".pending-" + key);
        string finished = Path.Combine(backups, key);
        var entries = new List<SavedFile>();
        long total = 0;
        Directory.CreateDirectory(pending);
        try {
            foreach (var c in candidates.OrderBy(x => x.Profile).ThenBy(x => x.Slot)) {
                string outputDirectory = Path.Combine(pending, c.Profile);
                Directory.CreateDirectory(outputDirectory);
                string output = Path.Combine(outputDirectory, c.Slot);
                using var input = new FileStream(c.Path, FileMode.Open, FileAccess.Read, FileShare.Read);
                long length = input.Length;
                if (length <= 0 || length > MaxFileBytes || total + length > MaxTotalBytes)
                    throw new IOException("Save backup exceeds the supported size limit.");
                string digest = Digest(input);
                input.Position = 0;
                using (var copy = new FileStream(output, FileMode.CreateNew, FileAccess.Write, FileShare.None)) {
                    input.CopyTo(copy);
                    copy.Flush(true);
                }
                using (var verify = File.OpenRead(output)) {
                    if (verify.Length != length || Digest(verify) != digest)
                        throw new IOException("Save backup verification failed.");
                }
                input.Position = 0;
                if (input.Length != length || Digest(input) != digest)
                    throw new IOException("Source save changed during the snapshot; close GTA IV and retry.");
                entries.Add(new SavedFile(c.Profile, c.Slot, digest, length));
                total += length;
            }
            File.WriteAllText(Path.Combine(pending, "manifest.json"), JsonSerializer.Serialize(entries));
            Directory.Move(pending, finished);
            return new Snapshot(finished, entries.Count);
        } catch {
            // Only our new staging folder is removed; never touch source saves.
            if (Directory.Exists(pending)) Directory.Delete(pending, true);
            throw;
        }
    }
}
