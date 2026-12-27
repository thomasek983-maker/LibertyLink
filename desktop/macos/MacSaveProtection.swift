// SPDX-License-Identifier: GPL-3.0-only
import Foundation
#if canImport(Darwin)
import Darwin
#else
import Glibc
#endif

/// Uses the pinned Liberty Pro Max data directory/profile convention. Copies
/// only the game's 15 save slots; never reads or writes the game installation.
enum MacSaveProtection {
    static let relativeProfile = "gtaiv/drive_c/Documents and Settings/Player/Local Settings/Application Data/Rockstar Games/GTA IV/savegames/user_ee000000deadc0de"
    static let slots = (0...14).map { String(format: "SGTA4%02d", $0) }
    static let maxSlotBytes = 16 * 1024 * 1024
    static let maxSnapshotBytes = 128 * 1024 * 1024

    enum Role { case host, guest }
    struct Prepared {
        let dataHome: URL?
        let backup: URL?
        let slots: Int
        fileprivate let sourceProfile: URL
        fileprivate let copies: [String:Data]
        fileprivate let privateDirectories: [URL:DirectoryIdentity]
    }
    fileprivate struct DirectoryIdentity: Equatable {
        let device: UInt64
        let inode: UInt64
        static func read(_ url: URL) throws -> DirectoryIdentity {
            let attr = try FileManager.default.attributesOfItem(atPath: url.path)
            guard attr[.type] as? FileAttributeType == .typeDirectory,
                  (attr[.posixPermissions] as? NSNumber)?.intValue == 0o700,
                  (attr[.ownerAccountID] as? NSNumber)?.uint32Value == getuid(),
                  url.resolvingSymlinksInPath().standardizedFileURL.path == url.standardizedFileURL.path,
                  let device = attr[.systemNumber] as? NSNumber,
                  let inode = attr[.systemFileNumber] as? NSNumber else {
                throw invalid("Private save directory changed or is redirected.")
            }
            return DirectoryIdentity(device: device.uint64Value, inode: inode.uint64Value)
        }
    }
    private static func invalid(_ reason: String) -> NSError {
        NSError(domain: "LibertyLink.SaveProtection", code: 1,
                userInfo: [NSLocalizedDescriptionKey: reason])
    }

    static func dataHome(environment: [String: String], home: URL) throws -> URL {
        if let xdg = environment["XDG_DATA_HOME"], !xdg.isEmpty {
            guard xdg.hasPrefix("/") else { throw invalid("XDG_DATA_HOME must be absolute.") }
            return URL(fileURLWithPath: xdg, isDirectory: true).standardizedFileURL
        }
        let root: URL
        if let h = environment["HOME"], !h.isEmpty {
            guard h.hasPrefix("/") else { throw invalid("HOME must be absolute.") }
            root = URL(fileURLWithPath: h, isDirectory: true)
        } else { root = home }
        return root.appendingPathComponent("Library/Application Support", isDirectory: true).standardizedFileURL
    }

    /// Story/offline launches never inherit Community account/profile/transport
    /// markers. Preserve normal system and intentional graphics/save-location
    /// settings, but remove every Community namespace before constructing LAN.
    static func ordinaryGameEnvironment(_ inherited: [String:String]) throws -> [String:String] {
        // A Community-profile request is never downgraded into story or LAN.
        guard !inherited.keys.contains(where: {
            ["LLMP_COMMUNITY_ISOLATED_ROOT", "LLMP_COMMUNITY_PROFILE_PROBE"].contains($0.uppercased())
        }) else { throw invalid("A Community profile is reserved for its own probe; ordinary game launch refused.") }
        for name in ["HOME", "XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME", "TMPDIR"] {
            guard let raw = inherited[name], !raw.isEmpty else { continue }
            let path = URL(fileURLWithPath: raw).standardizedFileURL
            guard !path.pathComponents.contains("community-sessions"),
                  !path.resolvingSymlinksInPath().pathComponents.contains("community-sessions") else {
                throw invalid("Community profile paths cannot be used for ordinary game launch.")
            }
        }
        return inherited.filter { key, _ in
            let upper = key.uppercased()
            return !upper.hasPrefix("LLMP_COMMUNITY_") && !upper.hasPrefix("LL_COMMUNITY_")
        }
    }

    // Only the ordinary LibertyLink launcher owns these managed choices.
    // An explicit direct native QA launch still controls its own environment.
    private static let launcherSharedWorldSwitches = [
        "LLMP_SYNC_ENVIRONMENT","LLMP_SYNC_WEATHER_TEST","LLMP_SYNC_HOST_WORLD",
        "LLMP_SYNC_AMBIENT_PEDS","LLMP_SYNC_AMBIENT_VEHICLES","LLMP_SYNC_MOVING_TRAFFIC",
        "LLMP_SYNC_MOVING_TRAFFIC_VISUAL_TEST"
    ]
    static func launcherSharedWorldEnvironment(_ inherited: [String:String], offline: Bool, enabled: Bool) -> [String:String] {
        let controlled = Set(launcherSharedWorldSwitches + ["LLMP_SYNC_THIN_GUEST_POPULATION","LLMP_SYNC_TAKE_HOST_CARS",
                                                            "LLMP_SYNC_LAW","LLMP_SYNC_WANTED_HUD"])
        // Never inherit an old launcher/QA environment into this choice. The
        // separate thinning, take-car, law and wanted-HUD experiments are not
        // enabled here; explicit direct native QA launches bypass this helper.
        var result = inherited.filter { !controlled.contains($0.key.uppercased()) }
        if !offline && enabled {
            for name in launcherSharedWorldSwitches { result[name] = "1" }
        }
        return result
    }

    private static func overlaps(_ a: URL, _ b: URL) -> Bool {
        let lhs = a.path, rhs = b.path
        return lhs == rhs || lhs.hasPrefix(rhs + "/") || rhs.hasPrefix(lhs + "/")
    }

    private static func boundedSlot(_ from: URL, attributes: [FileAttributeKey: Any], size: Int) throws -> Data {
        // Open the file itself, not a redirected final component; use only the
        // same descriptor for both bounded reads. Do not follow a replaced link
        // or allocate based on a later untrusted file size.
        let fd = open(from.path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC)
        guard fd >= 0 else { throw invalid("Save slot could not be opened safely.") }
        let handle = FileHandle(fileDescriptor: fd, closeOnDealloc: true)
        defer { try? handle.close() }
        func evidence() throws -> (UInt64, UInt64) {
            var st = stat()
            guard fstat(fd, &st) == 0, (st.st_mode & S_IFMT) == S_IFREG,
                  st.st_nlink == 1, st.st_size == size else {
                throw invalid("Save slot changed or is redirected.")
            }
            let device = UInt64(truncatingIfNeeded: st.st_dev), inode = UInt64(truncatingIfNeeded: st.st_ino)
            guard (attributes[.systemNumber] as? NSNumber)?.uint64Value == device,
                  (attributes[.systemFileNumber] as? NSNumber)?.uint64Value == inode else {
                throw invalid("Save slot changed or is redirected.")
            }
            return (device, inode)
        }
        func bytes() throws -> Data {
            var result = Data()
            while result.count <= size {
                let requested = min(65536, size + 1 - result.count)
                guard let part = try handle.read(upToCount: requested), !part.isEmpty else { break }
                result.append(part)
            }
            guard result.count == size else { throw invalid("Save slot size changed while being copied.") }
            return result
        }
        let before = try evidence(), first = try bytes()
        try handle.seek(toOffset: 0)
        let second = try bytes(), after = try evidence()
        let path = try FileManager.default.attributesOfItem(atPath: from.path)
        guard first == second, before == after,
              path[.type] as? FileAttributeType == .typeRegular,
              (path[.referenceCount] as? NSNumber)?.intValue == 1,
              (path[.systemNumber] as? NSNumber)?.uint64Value == after.0,
              (path[.systemFileNumber] as? NSNumber)?.uint64Value == after.1 else {
            throw invalid("A save changed while being copied. Close the other game and retry.")
        }
        return first
    }

    private static func existingSourceSlots(_ profile: URL) throws -> [String:Data] {
        let fm = FileManager.default
        guard profile.resolvingSymlinksInPath().standardizedFileURL.path == profile.standardizedFileURL.path else {
            throw invalid("Save profile is redirected; automatic save protection refused.")
        }
        var entries: [String:Data] = [:]
        var total = 0
        for slot in slots {
            let from = profile.appendingPathComponent(slot)
            let attr: [FileAttributeKey: Any]
            do { attr = try fm.attributesOfItem(atPath: from.path) }
            catch let e as NSError where e.domain == NSCocoaErrorDomain && (e.code == NSFileNoSuchFileError || e.code == NSFileReadNoSuchFileError) { continue }
            guard attr[.type] as? FileAttributeType == .typeRegular,
                  from.resolvingSymlinksInPath().standardizedFileURL.path == from.standardizedFileURL.path,
                  (attr[.referenceCount] as? NSNumber)?.intValue == 1,
                  let size = (attr[.size] as? NSNumber)?.intValue,
                  size > 0, size <= maxSlotBytes, total + size <= maxSnapshotBytes else {
                throw invalid("Unexpected, linked or oversized save slot; automatic save protection refused.")
            }
            let bytes = try boundedSlot(from, attributes: attr, size: size)
            total += size; entries[slot] = bytes
        }
        return entries
    }

    /// Recheck the exact selected profile immediately before Process.run.
    /// A guest cannot fall back to ordinary saves if its private copy disappears,
    /// changes ownership or is replaced. This is a local witness, not an OS sandbox.
    static func validateLaunch(_ prepared: Prepared, role: Role, environment: [String:String], home: URL) throws {
        for (directory, witness) in prepared.privateDirectories {
            guard try DirectoryIdentity.read(directory) == witness else { throw invalid("Private save directory was replaced. Retry join.") }
        }
        let selected = try dataHome(environment: environment, home: home).standardizedFileURL
        if role == .guest {
            guard let target = prepared.dataHome, prepared.backup == nil,
                  selected.path == target.standardizedFileURL.path,
                  selected.resolvingSymlinksInPath().standardizedFileURL.path == selected.path else {
                throw invalid("Guest save isolation is unavailable; launch refused.")
            }
            let copy = target.appendingPathComponent(relativeProfile, isDirectory: true)
            guard try existingSourceSlots(copy) == prepared.copies,
                  Set(try FileManager.default.contentsOfDirectory(atPath: copy.path)) == Set(prepared.copies.keys) else {
                throw invalid("Guest save copy changed; launch refused.")
            }
        } else {
            guard prepared.dataHome == nil,
                  selected.resolvingSymlinksInPath().standardizedFileURL.appendingPathComponent(relativeProfile, isDirectory: true).path == prepared.sourceProfile.path,
                  try existingSourceSlots(prepared.sourceProfile) == prepared.copies else {
                throw invalid("Host save profile changed after backup; launch refused.")
            }
            if let backup = prepared.backup {
                let copy = backup.appendingPathComponent(relativeProfile, isDirectory: true)
                guard try existingSourceSlots(copy) == prepared.copies,
                      Set(try FileManager.default.contentsOfDirectory(atPath: copy.path)) == Set(prepared.copies.keys) else {
                    throw invalid("Host save backup changed; launch refused.")
                }
            } else if !prepared.copies.isEmpty { throw invalid("Host save backup missing; launch refused.") }
        }
    }

    /// The caller must launch the child with Prepared.dataHome for a guest.
    /// Hosts retain their real data home; all copied saves are local only.
    static func prepare(role: Role, sourceDataHome: URL, protectionRoot: URL) throws -> Prepared {
        let fm = FileManager.default
        let sourceRoot = sourceDataHome.resolvingSymlinksInPath().standardizedFileURL
        guard !sourceRoot.pathComponents.contains("community-sessions") else { throw invalid("Community saves are not ordinary story input.") }
        let profile = sourceRoot.appendingPathComponent(relativeProfile, isDirectory: true)
        let entries = try existingSourceSlots(profile)
        if role == .host && entries.isEmpty { return Prepared(dataHome: nil, backup: nil, slots: 0, sourceProfile: profile, copies: entries, privateDirectories: [:]) }
        let base = protectionRoot.standardizedFileURL
        let category = base.appendingPathComponent(role == .host ? "save-backups" : "guest-sessions", isDirectory: true)
        let story = sourceRoot.appendingPathComponent("gtaiv", isDirectory: true).resolvingSymlinksInPath().standardizedFileURL
        guard base.resolvingSymlinksInPath().standardizedFileURL.path == base.path,
              !overlaps(story, category), !base.pathComponents.contains("community-sessions") else { throw invalid("Save protection directory overlaps or redirects into story data.") }
        try fm.createDirectory(at: base, withIntermediateDirectories: true)
        do { try fm.createDirectory(at: category, withIntermediateDirectories: false, attributes: [.posixPermissions: 0o700]) }
        catch { _ = try DirectoryIdentity.read(category) }
        let categoryIdentity = try DirectoryIdentity.read(category)
        let target = category.appendingPathComponent(UUID().uuidString.lowercased(), isDirectory: true)
        try fm.createDirectory(at: target, withIntermediateDirectories: false, attributes: [.posixPermissions: 0o700])
        do {
            let copiedProfile = target.appendingPathComponent(relativeProfile, isDirectory: true)
            var directories: [URL:DirectoryIdentity] = [category: categoryIdentity, target: try DirectoryIdentity.read(target)]
            var parent = target
            for component in relativeProfile.split(separator: "/") {
                parent = parent.appendingPathComponent(String(component), isDirectory: true)
                try fm.createDirectory(at: parent, withIntermediateDirectories: false, attributes: [.posixPermissions: 0o700])
                directories[parent] = try DirectoryIdentity.read(parent)
            }
            for (slot, bytes) in entries {
                let to = copiedProfile.appendingPathComponent(slot)
                try bytes.write(to: to, options: [.atomic])
                try fm.setAttributes([.posixPermissions: 0o600], ofItemAtPath: to.path)
            }
            guard try DirectoryIdentity.read(category) == categoryIdentity,
                  try existingSourceSlots(copiedProfile) == entries,
                  try existingSourceSlots(profile) == entries else { throw invalid("Save protection changed during preparation.") }
            return Prepared(dataHome: role == .guest ? target : nil,
                            backup: role == .host ? target : nil, slots: entries.count,
                            sourceProfile: profile, copies: entries, privateDirectories: directories)
        } catch {
            // Leave failed UUID directories for explicit inspection. Never follow
            // a renamed/replaced path to remove data automatically.
            throw error
        }
    }
}
