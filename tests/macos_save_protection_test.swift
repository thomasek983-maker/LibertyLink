// SPDX-License-Identifier: GPL-3.0-only
import Foundation

@main struct SaveProtectionTest {
    static func expect(_ cond: @autoclosure () -> Bool, _ why: String) {
        precondition(cond(), why)
    }
    static func main() throws {
        let fm = FileManager.default
        let root = fm.temporaryDirectory.appendingPathComponent("llmp-save-test-" + UUID().uuidString)
        try fm.createDirectory(at: root, withIntermediateDirectories: true)
        defer { try? fm.removeItem(at: root) }
        let source = root.appendingPathComponent("source")
        let protection = root.appendingPathComponent("protection")
        let profile = source.appendingPathComponent(MacSaveProtection.relativeProfile)
        let empty = try MacSaveProtection.prepare(role: .host, sourceDataHome: source, protectionRoot: protection)
        expect(empty.backup == nil && empty.slots == 0, "Empty host profile")
        let emptyGuest = try MacSaveProtection.prepare(role: .guest, sourceDataHome: source, protectionRoot: protection)
        expect(emptyGuest.dataHome != nil && emptyGuest.slots == 0, "Empty guest must be isolated")
        try fm.createDirectory(at: profile, withIntermediateDirectories: true)
        let original = profile.appendingPathComponent("SGTA412")
        let bytes = Data("fixture save only".utf8)
        try bytes.write(to: original)
        try Data("ignore unrelated".utf8).write(to: profile.appendingPathComponent("unexpected.txt"))
        let host = try MacSaveProtection.prepare(role: .host, sourceDataHome: source, protectionRoot: protection)
        expect(host.dataHome == nil && host.backup != nil && host.slots == 1, "Host uses original data")
        let saved = host.backup!.appendingPathComponent(MacSaveProtection.relativeProfile).appendingPathComponent("SGTA412")
        let backup = try Data(contentsOf: saved)
        expect(backup == bytes, "Byte-identical host backup")
        let guest = try MacSaveProtection.prepare(role: .guest, sourceDataHome: source, protectionRoot: protection)
        expect(guest.backup == nil && guest.dataHome != nil && guest.slots == 1, "Guest has isolated profile")
        let copied = guest.dataHome!.appendingPathComponent(MacSaveProtection.relativeProfile).appendingPathComponent("SGTA412")
        let guestData = try Data(contentsOf: copied)
        expect(guestData == bytes, "Guest starts at local position")
        try Data("modified guest only".utf8).write(to: copied)
        let originals = try Data(contentsOf: original)
        expect(originals == bytes, "Guest never modifies original save")
        let slotOther = profile.appendingPathComponent("SGTA413")
        try fm.createSymbolicLink(at: slotOther, withDestinationURL: original)
        var refused = false
        do { _ = try MacSaveProtection.prepare(role: .host, sourceDataHome: source, protectionRoot: protection) }
        catch { refused = true }
        expect(refused, "Reject symlink")
        try fm.removeItem(at: slotOther)
        let dataPath = try MacSaveProtection.dataHome(environment: ["XDG_DATA_HOME": source.path], home: root)
        expect(dataPath.path == source.path, "Explicit data home")
        print("Mac save protection fixtures passed")
    }
}
