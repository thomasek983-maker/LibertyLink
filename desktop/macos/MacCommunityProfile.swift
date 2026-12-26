// SPDX-License-Identifier: GPL-3.0-only
import Foundation
#if canImport(Darwin)
import Darwin
#else
import Glibc
#endif

/// A one-use, empty local workspace for a Community account. Account progress
/// belongs to the Community service; the launcher never copies campaign saves.
/// This only prepares the native profile probe, not a launch authorization.
struct MacCommunityProfile {
    let accountID: String // retained by the launcher, never placed in the child environment
    let root: URL
    private let environment: [String: String]
    private let directories: [URL:DirectoryIdentity]

    private struct DirectoryIdentity: Equatable {
        let device: UInt64
        let inode: UInt64
        static func read(_ url: URL) throws -> DirectoryIdentity {
            try MacCommunityProfile.privateDirectory(url)
            let attr = try FileManager.default.attributesOfItem(atPath: url.path)
            guard let disk = attr[.systemNumber] as? NSNumber, let file = attr[.systemFileNumber] as? NSNumber else { throw refused() }
            return DirectoryIdentity(device: disk.uint64Value, inode: file.uint64Value)
        }
    }
    private static let subfolders = ["data", "home", "tmp", "config", "cache"]
    private static func refused() -> NSError {
        NSError(domain: "LibertyLink.CommunityProfile", code: 1,
                userInfo: [NSLocalizedDescriptionKey: "Community profile isolation could not be established."])
    }

    private static func privateDirectory(_ url: URL) throws {
        let attr = try FileManager.default.attributesOfItem(atPath: url.path)
        guard attr[.type] as? FileAttributeType == .typeDirectory,
              (attr[.posixPermissions] as? NSNumber)?.intValue == 0o700,
              (attr[.ownerAccountID] as? NSNumber)?.uint32Value == getuid(),
              url.resolvingSymlinksInPath().standardizedFileURL.path == url.path else {
            throw refused()
        }
    }

    // Foundation directory URLs and POSIX paths have subtly different
    // normalization on macOS (e.g. trailing slashes). Emit exact realpath
    // spellings so the native guard never needs to accept ambiguous aliases.
    private static func posixCanonical(_ url: URL) throws -> String {
        guard let resolved = realpath(url.path, nil) else { throw refused() }
        defer { free(resolved) }
        return String(cString: resolved)
    }

    private static func overlaps(_ a: URL, _ b: URL) -> Bool {
        let lhs = a.path, rhs = b.path
        return lhs == rhs || lhs.hasPrefix(rhs + "/") || rhs.hasPrefix(lhs + "/")
    }

    static func prepare(accountID: String, sourceDataHome: URL, protectionRoot: URL,
                        baseEnvironment: [String: String]) throws -> MacCommunityProfile {
        // Only the ID returned by a successful authenticated account response
        // belongs here, never a request parameter, nickname or bearer.
        guard accountID.utf8.count == 32, accountID.utf8.allSatisfy({
            (48...57).contains($0) || (97...102).contains($0)
        }) else { throw refused() }
        let fm = FileManager.default
        let base = protectionRoot.resolvingSymlinksInPath().standardizedFileURL
        let story = sourceDataHome.resolvingSymlinksInPath().standardizedFileURL
            .appendingPathComponent("gtaiv", isDirectory: true).resolvingSymlinksInPath().standardizedFileURL
        let category = base.appendingPathComponent("community-sessions", isDirectory: true)
        guard !overlaps(story, category), base.path.hasPrefix("/"), base.path != "/" else {
            throw refused()
        }
        // Never follow a redirected protection hierarchy.
        guard protectionRoot.standardizedFileURL.path == base.path else { throw refused() }
        try fm.createDirectory(at: base, withIntermediateDirectories: true)
        do {
            try fm.createDirectory(at: category, withIntermediateDirectories: false,
                                   attributes: [.posixPermissions: 0o700])
        } catch {
            // Existing directory is acceptable only after owner/mode/no-link checks.
            try privateDirectory(category)
        }
        let categoryIdentity = try DirectoryIdentity.read(category)
        let root = category.appendingPathComponent(UUID().uuidString.lowercased(), isDirectory: true)
        try fm.createDirectory(at: root, withIntermediateDirectories: false,
                               attributes: [.posixPermissions: 0o700])
        do {
            var directories: [URL:DirectoryIdentity] = [category: categoryIdentity, root: try DirectoryIdentity.read(root)]
            let rootPath = try posixCanonical(root)
            var directoryPaths = [String:String]()
            for leaf in subfolders {
                let folder = root.appendingPathComponent(leaf, isDirectory: true)
                try fm.createDirectory(at: folder, withIntermediateDirectories: false,
                                       attributes: [.posixPermissions: 0o700])
                directories[folder] = try DirectoryIdentity.read(folder)
                guard try fm.contentsOfDirectory(atPath: folder.path).isEmpty else { throw refused() }
                let canonical = try posixCanonical(folder)
                guard canonical == rootPath + "/" + leaf else { throw refused() }
                directoryPaths[leaf] = canonical
            }
            // Restrict child environment to benign display/locale settings.
            // In particular HOME/XDG values, cloud flags, LLN3 and credentials
            // from the launcher or parent shell cannot bleed into this process.
            var env = [String: String]()
            for key in ["LANG", "LC_ALL", "LC_CTYPE", "TZ"] {
                if let value = baseEnvironment[key], value.utf8.count <= 256, !value.utf8.contains(0) { env[key] = value }
            }
            env["PATH"] = "/usr/bin:/bin"
            env["HOME"] = directoryPaths["home"]
            env["XDG_DATA_HOME"] = directoryPaths["data"]
            env["XDG_CONFIG_HOME"] = directoryPaths["config"]
            env["XDG_CACHE_HOME"] = directoryPaths["cache"]
            env["TMPDIR"] = directoryPaths["tmp"]
            env["LLMP_COMMUNITY_ISOLATED_ROOT"] = rootPath
            env["LLMP_COMMUNITY_PROFILE_PROBE"] = "1"
            for key in ["GTAIV_SAVE_SYNC", "GTAIV_ACHIEVEMENTS", "GTAIV_STEAM_ACHIEVEMENTS",
                        "GTAIV_TRAINER", "GTAIV_CONTINUE", "GTAIV_SKIP_INTRO", "GTAIV_MODS"] {
                env[key] = "0"
            }
            let prepared = MacCommunityProfile(accountID: accountID, root: root, environment: env, directories: directories)
            _ = try prepared.validatedProbeEnvironment(currentAccountID: accountID)
            return prepared
        } catch {
            // Nothing is removed automatically, even on failure. A private
            // one-use directory can be reviewed and cleaned by the operator.
            throw error
        }
    }

    /// Only for an explicitly authorized profile *probe*. Refresh the exact
    /// owner-only directory identities, layout and emptiness immediately before
    /// spawning that probe. This does not grant Community gameplay or authorize
    /// a stale session; a caller must independently verify current admission.
    func validatedProbeEnvironment(currentAccountID: String) throws -> [String:String] {
        guard belongs(to: currentAccountID) else { throw Self.refused() }
        for (dir, identity) in directories {
            guard try DirectoryIdentity.read(dir) == identity else { throw Self.refused() }
        }
        let fm = FileManager.default
        guard Set(try fm.contentsOfDirectory(atPath: root.path)) == Set(Self.subfolders) else { throw Self.refused() }
        for leaf in Self.subfolders {
            guard try fm.contentsOfDirectory(atPath: root.appendingPathComponent(leaf).path).isEmpty else { throw Self.refused() }
        }
        return environment
    }

    func belongs(to currentAccountID: String) -> Bool { currentAccountID == accountID }
}
