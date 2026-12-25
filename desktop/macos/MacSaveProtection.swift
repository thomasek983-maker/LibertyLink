// SPDX-License-Identifier: GPL-3.0-only
import Foundation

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

    /// The caller must launch the child with Prepared.dataHome for a guest.
    /// Hosts retain their real data home; all copied saves are local only.
    static func prepare(role: Role, sourceDataHome: URL, protectionRoot: URL) throws -> Prepared {
        let fm = FileManager.default
        let sourceRoot = sourceDataHome.resolvingSymlinksInPath().standardizedFileURL
        let profile = sourceRoot.appendingPathComponent(relativeProfile, isDirectory: true)
        // Reject redirected save trees instead of accidentally reading another location.
        guard profile.resolvingSymlinksInPath().standardizedFileURL.path == profile.standardizedFileURL.path else {
            throw invalid("Save profile is redirected; automatic save protection refused.")
        }
        var entries: [(String, Data)] = []
        var total = 0
        for slot in slots {
            let from = profile.appendingPathComponent(slot)
            let attributes: [FileAttributeKey: Any]
            do { attributes = try fm.attributesOfItem(atPath: from.path) }
            catch let e as NSError where e.domain == NSCocoaErrorDomain && (e.code == NSFileNoSuchFileError || e.code == NSFileReadNoSuchFileError) { continue }
            guard attributes[.type] as? FileAttributeType == .typeRegular,
                  from.resolvingSymlinksInPath().standardizedFileURL.path == from.standardizedFileURL.path,
                  let size = (attributes[.size] as? NSNumber)?.intValue,
                  size > 0, size <= maxSlotBytes, total + size <= maxSnapshotBytes else {
                throw invalid("Unexpected or oversized save slot; automatic save protection refused.")
            }
            let bytes = try Data(contentsOf: from)
            guard bytes.count == size, try Data(contentsOf: from) == bytes else {
                throw invalid("A save changed while being copied. Close the other game and retry.")
            }
            total += size
            entries.append((slot, bytes))
        }
        if role == .host && entries.isEmpty { return Prepared(dataHome: nil, backup: nil, slots: 0) }
        let category = protectionRoot.appendingPathComponent(role == .host ? "save-backups" : "guest-sessions", isDirectory: true)
        if fm.fileExists(atPath: category.path) {
            guard try category.resourceValues(forKeys: [.isDirectoryKey, .isSymbolicLinkKey]).isDirectory == true,
                  try category.resourceValues(forKeys: [.isSymbolicLinkKey]).isSymbolicLink != true else {
                throw invalid("Save protection directory is not a normal directory.")
            }
        }
        try fm.createDirectory(at: category, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
        let target = category.appendingPathComponent(UUID().uuidString.lowercased(), isDirectory: true)
        try fm.createDirectory(at: target, withIntermediateDirectories: false, attributes: [.posixPermissions: 0o700])
        do {
            let copiedProfile = target.appendingPathComponent(relativeProfile, isDirectory: true)
            try fm.createDirectory(at: copiedProfile, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
            for (slot, bytes) in entries {
                let to = copiedProfile.appendingPathComponent(slot)
                try bytes.write(to: to, options: [.atomic])
                try fm.setAttributes([.posixPermissions: 0o600], ofItemAtPath: to.path)
                guard try Data(contentsOf: to) == bytes else { throw invalid("Save copy failed verification.") }
                guard try Data(contentsOf: profile.appendingPathComponent(slot)) == bytes else {
                    throw invalid("A save changed before launch. Close the other game and retry.")
                }
            }
        } catch {
            // Only our newly created UUID directory is removed, never user data.
            try? fm.removeItem(at: target)
            throw error
        }
        return Prepared(dataHome: role == .guest ? target : nil,
                        backup: role == .host ? target : nil, slots: entries.count)
    }
}
