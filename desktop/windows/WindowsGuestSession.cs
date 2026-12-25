// SPDX-License-Identifier: GPL-3.0-only
using System.Diagnostics;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace LibertyLink;

internal static class WindowsGuestSession
{
    internal record Draft(string Directory, int SlotCount);
    private record Entry(string Profile, string Slot, long Bytes, string Sha256);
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
            : (cz ? "LAN host: hra používá vaše vlastní místní savy; hra i cloud je mohou změnit. Izolace ani synchronizace nejsou ověřeny. Doporučujeme vypnout cloudové savy ručně."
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

    private static string LocalDirectory(string path)
    {
        if (!Path.IsPathFullyQualified(path)) throw new IOException("Save directories must use absolute local paths.");
        string full = Path.GetFullPath(path);
        if (full.StartsWith(@"\\", StringComparison.Ordinal))
            throw new IOException("A network or shared Documents location cannot be used for a Windows guest draft.");
        var ancestors = new Stack<string>();
        for (DirectoryInfo? next = new(full); next != null; next = next.Parent)
            ancestors.Push(next.FullName);
        foreach (var ancestor in ancestors) RequireDirectory(ancestor);
        return full;
    }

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
        if (Directory.EnumerateFileSystemEntries(root, ".pending-*").Any())
            throw new IOException("An incomplete guest draft exists under LibertyLink/guest-sessions. Keep it for inspection and move it outside that folder before retrying. No save was restored.");

        var slots = new List<(string Profile, string Slot, FileStream Input)>();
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
                    slots.Add((name, slot, input));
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
            foreach (var slot in slots.OrderBy(s => s.Profile, StringComparer.Ordinal).ThenBy(s => s.Slot, StringComparer.Ordinal)) {
                string folder = Path.Combine(pending, "Profiles", slot.Profile);
                Directory.CreateDirectory(folder);
                RequireDirectory(folder);
                string output = Path.Combine(folder, slot.Slot);
                string digest = Convert.ToHexString(SHA256.HashData(slot.Input));
                slot.Input.Position = 0;
                using (var copy = new FileStream(output, FileMode.CreateNew, FileAccess.Write, FileShare.None)) {
                    slot.Input.CopyTo(copy);
                    copy.Flush(true);
                }
                entries.Add(new Entry(slot.Profile, slot.Slot, slot.Input.Length, digest));
            }

            string manifest = Path.Combine(pending, "manifest.json");
            using (var stream = new FileStream(manifest, FileMode.CreateNew, FileAccess.Write, FileShare.None)) {
                JsonSerializer.Serialize(stream, entries);
                stream.Flush(true);
            }
            ensureClosed();
            RequireDirectory(pending);
            RequireFile(manifest);
            using (var stream = File.OpenRead(manifest))
                if (!(JsonSerializer.Deserialize<Entry[]>(stream) ?? []).SequenceEqual(entries))
                    throw new IOException("The guest draft manifest could not be verified.");
            foreach (var entry in entries) {
                string profilesCopy = Path.Combine(pending,"Profiles");
                string profileCopy = Path.Combine(profilesCopy,entry.Profile);
                RequireDirectory(profilesCopy);
                RequireDirectory(profileCopy);
                string path = Path.Combine(profileCopy,entry.Slot);
                RequireFile(path);
                using var verified = File.OpenRead(path);
                if (verified.Length != entry.Bytes || Convert.ToHexString(SHA256.HashData(verified)) != entry.Sha256)
                    throw new IOException("The guest draft did not verify against the source save.");
            }
            // A crash or verification failure leaves the staging directory
            // intact. No recovery operation replaces or removes source files.
            Directory.Move(pending, ready);
            return new Draft(ready, entries.Count);
        } finally {
            foreach (var slot in slots) slot.Input.Dispose();
        }
    }
}
