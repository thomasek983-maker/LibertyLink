// SPDX-License-Identifier: GPL-3.0-only
import Foundation

@main struct SaveProtectionTest {
    static func expect(_ cond: @autoclosure () -> Bool, _ why: String) {
        precondition(cond(), why)
    }
    static func reject(_ action: () throws -> Void, _ label: String) {
        do { try action(); preconditionFailure("Expected refusal: \(label)") } catch { }
    }
    static func main() throws {
        let fm = FileManager.default
        let root = fm.temporaryDirectory.resolvingSymlinksInPath().appendingPathComponent("llmp-save-test-" + UUID().uuidString)
        try fm.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? fm.removeItem(at: root) }
        let source = root.appendingPathComponent("source")
        let protection = root.appendingPathComponent("protection")
        let profile = source.appendingPathComponent(MacSaveProtection.relativeProfile)
        let empty = try MacSaveProtection.prepare(role: .host, sourceDataHome: source, protectionRoot: protection)
        expect(empty.backup == nil && empty.slots == 0, "Empty host profile")
        let sourceEnv = ["XDG_DATA_HOME": source.path]
        try MacSaveProtection.validateLaunch(empty, role:.host, environment:sourceEnv, home:root)
        let emptyGuest = try MacSaveProtection.prepare(role: .guest, sourceDataHome: source, protectionRoot: protection)
        expect(emptyGuest.dataHome != nil && emptyGuest.slots == 0, "Empty guest must be isolated")
        try MacSaveProtection.validateLaunch(emptyGuest, role:.guest, environment:["XDG_DATA_HOME": emptyGuest.dataHome!.path], home:root)
        reject({try MacSaveProtection.validateLaunch(emptyGuest,role:.guest,environment:sourceEnv,home:root)}, "Guest cannot fall back to source")
        try fm.createDirectory(at: profile, withIntermediateDirectories: true)
        let original = profile.appendingPathComponent("SGTA412")
        let bytes = Data("fixture save only".utf8)
        try bytes.write(to: original)
        reject({try MacSaveProtection.validateLaunch(empty,role:.host,environment:sourceEnv,home:root)}, "New host save needs a fresh backup")
        try Data("ignore unrelated".utf8).write(to: profile.appendingPathComponent("unexpected.txt"))
        let host = try MacSaveProtection.prepare(role: .host, sourceDataHome: source, protectionRoot: protection)
        expect(host.dataHome == nil && host.backup != nil && host.slots == 1, "Host uses original data")
        let saved = host.backup!.appendingPathComponent(MacSaveProtection.relativeProfile).appendingPathComponent("SGTA412")
        let backup = try Data(contentsOf: saved)
        expect(backup == bytes, "Byte-identical host backup")
        try MacSaveProtection.validateLaunch(host,role:.host,environment:sourceEnv,home:root)
        try Data("changed original".utf8).write(to:original)
        reject({try MacSaveProtection.validateLaunch(host,role:.host,environment:sourceEnv,home:root)}, "Host source changed during preflight")
        try bytes.write(to:original)
        let guest = try MacSaveProtection.prepare(role: .guest, sourceDataHome: source, protectionRoot: protection)
        expect(guest.backup == nil && guest.dataHome != nil && guest.slots == 1, "Guest has isolated profile")
        let copied = guest.dataHome!.appendingPathComponent(MacSaveProtection.relativeProfile).appendingPathComponent("SGTA412")
        let guestData = try Data(contentsOf: copied)
        expect(guestData == bytes, "Guest starts at local position")
        let guestEnv = ["XDG_DATA_HOME": guest.dataHome!.path]
        try MacSaveProtection.validateLaunch(guest,role:.guest,environment:guestEnv,home:root)
        reject({try MacSaveProtection.validateLaunch(guest,role:.host,environment:sourceEnv,home:root)}, "Guest cannot be promoted to host")
        let extra = copied.deletingLastPathComponent().appendingPathComponent("unexpected.txt")
        try Data("foreign".utf8).write(to:extra)
        reject({try MacSaveProtection.validateLaunch(guest,role:.guest,environment:guestEnv,home:root)}, "Guest profile unexpected entry")
        try fm.removeItem(at:extra)
        try Data("modified guest only".utf8).write(to: copied)
        reject({try MacSaveProtection.validateLaunch(guest,role:.guest,environment:guestEnv,home:root)}, "Guest copy changed before spawn")
        let originals = try Data(contentsOf: original)
        expect(originals == bytes, "Guest never modifies original save")
        let slotOther = profile.appendingPathComponent("SGTA413")
        try fm.createSymbolicLink(at: slotOther, withDestinationURL: original)
        var refused = false
        do { _ = try MacSaveProtection.prepare(role: .host, sourceDataHome: source, protectionRoot: protection) }
        catch { refused = true }
        expect(refused, "Reject symlink")
        try fm.removeItem(at: slotOther)
        try fm.linkItem(at:original,to:slotOther)
        reject({_ = try MacSaveProtection.prepare(role:.guest,sourceDataHome:source,protectionRoot:protection)}, "Hardlinked source save refused")
        try fm.removeItem(at:slotOther)
        reject({_ = try MacSaveProtection.prepare(role:.guest,sourceDataHome:source,protectionRoot:profile)}, "Protection cannot overlap story")
        let redirect = root.appendingPathComponent("redirect")
        try fm.createSymbolicLink(at:redirect,withDestinationURL:protection)
        reject({_ = try MacSaveProtection.prepare(role:.guest,sourceDataHome:source,protectionRoot:redirect)}, "Redirected protection root refused")
        let replaced = try MacSaveProtection.prepare(role:.guest,sourceDataHome:source,protectionRoot:protection)
        let target = replaced.dataHome!, renamed = target.deletingLastPathComponent().appendingPathComponent("old-"+target.lastPathComponent)
        let replacedEnv = ["XDG_DATA_HOME":target.path]
        try fm.moveItem(at:target,to:renamed)
        try fm.createSymbolicLink(at:target,withDestinationURL:renamed)
        reject({try MacSaveProtection.validateLaunch(replaced,role:.guest,environment:replacedEnv,home:root)}, "Replaced/linked guest root refused")
        try fm.removeItem(at:target)
        try fm.copyItem(at:renamed,to:target)
        reject({try MacSaveProtection.validateLaunch(replaced,role:.guest,environment:replacedEnv,home:root)}, "Same-name copied guest root refused by inode")
        reject({_ = try MacSaveProtection.ordinaryGameEnvironment(["HOME":source.path,"LLMP_COMMUNITY_PROFILE_PROBE":"1"])}, "No silent Community-probe downgrade")
        let community = root.appendingPathComponent("community-sessions/fixture/data")
        try fm.createDirectory(at:community,withIntermediateDirectories:true)
        let communityAlias = root.appendingPathComponent("alias-community")
        try fm.createSymbolicLink(at:communityAlias,withDestinationURL:community)
        reject({_ = try MacSaveProtection.ordinaryGameEnvironment(["XDG_DATA_HOME":community.path])}, "No ordinary launch using Community data")
        reject({_ = try MacSaveProtection.prepare(role:.host,sourceDataHome:community,protectionRoot:protection)}, "No story snapshot of Community data")
        reject({_ = try MacSaveProtection.ordinaryGameEnvironment(["XDG_DATA_HOME":communityAlias.path])}, "No ordinary launch using aliased Community data")
        let ordinary = try MacSaveProtection.ordinaryGameEnvironment(["HOME":source.path,"XDG_DATA_HOME":source.path,"GTAIV_GFX":"metal","LLMP_COMMUNITY_OTHER":"wrong","LL_COMMUNITY_ORIGIN":"https://fixture.invalid","ll_community_token":"fake"])
        expect(ordinary == ["HOME":source.path,"XDG_DATA_HOME":source.path,"GTAIV_GFX":"metal"], "Ordinary game inherits no Community environment")
        // Ordinary app launch must apply its saved preference, never stale
        // inherited QA flags. Direct native launches do not call this helper.
        let managedWorld = ["LLMP_SYNC_ENVIRONMENT","LLMP_SYNC_WEATHER_TEST","LLMP_SYNC_HOST_WORLD",
                            "LLMP_SYNC_AMBIENT_PEDS","LLMP_SYNC_AMBIENT_VEHICLES","LLMP_SYNC_MOVING_TRAFFIC",
                            "LLMP_SYNC_MOVING_TRAFFIC_VISUAL_TEST"]
        let separateWorld = ["LLMP_SYNC_THIN_GUEST_POPULATION","LLMP_SYNC_TAKE_HOST_CARS",
                             "LLMP_SYNC_LAW","LLMP_SYNC_WANTED_HUD"]
        let controlledWorld = managedWorld + separateWorld
        var oldEnvironment = ["HOME":source.path,"XDG_DATA_HOME":source.path,
                              "GTAIV_GFX":"metal","LLMP_UNRELATED_QA":"preserve"]
        for flag in controlledWorld {
            oldEnvironment[flag] = "1"
            oldEnvironment[flag.lowercased()] = "1"
        }
        let directEnvironment = try MacSaveProtection.ordinaryGameEnvironment(oldEnvironment)
        expect(directEnvironment == oldEnvironment, "The existing environment helper does not alter explicit direct QA flags")
        for (offline,enabled) in [(false,false),(true,false),(true,true),(false,true)] {
            let launch = MacSaveProtection.launcherSharedWorldEnvironment(directEnvironment,offline:offline,enabled:enabled)
            var expected = ["HOME":source.path,"XDG_DATA_HOME":source.path,
                            "GTAIV_GFX":"metal","LLMP_UNRELATED_QA":"preserve"]
            if !offline && enabled {
                for flag in managedWorld { expected[flag] = "1" }
            }
            expect(launch == expected, "Ordinary offline/off and LAN/on shared-world environment must match preference exactly")
            // Exercise the same Foundation Process.environment mechanism used
            // by the launcher, without running GTA IV or inheriting live secrets.
            let child = Process(), output = Pipe()
            child.executableURL = URL(fileURLWithPath: "/usr/bin/env")
            child.environment = launch
            child.standardOutput = output
            try child.run()
            let bytes = output.fileHandleForReading.readDataToEndOfFile()
            child.waitUntilExit()
            expect(child.terminationStatus == 0, "Synthetic environment child exited")
            let lines = String(decoding: bytes, as: UTF8.self).split(separator: "\n").map(String.init)
            let keys = Set(lines.compactMap { $0.split(separator: "=", maxSplits: 1).first?.uppercased() })
            expect(separateWorld.allSatisfy { !keys.contains($0) }, "Unsupported experiment switches absent in ordinary child")
            expect(managedWorld.allSatisfy { keys.contains($0) == (!offline && enabled) }, "Ordinary child carries only selected managed world switches")
            expect(lines.contains("LLMP_UNRELATED_QA=preserve"), "Unrelated child environment remains intact")
        }
        let dataPath = try MacSaveProtection.dataHome(environment: ["XDG_DATA_HOME": source.path], home: root)
        expect(dataPath.path == source.path, "Explicit data home")
        print("Mac save protection fixtures passed")
    }
}
