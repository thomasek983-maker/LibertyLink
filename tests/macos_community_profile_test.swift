// SPDX-License-Identifier: GPL-3.0-only
import Foundation

@main struct CommunityProfileTest {
    static func main() throws {
        let fm = FileManager.default
        let root = fm.temporaryDirectory.resolvingSymlinksInPath().appendingPathComponent("ll-mac-community-"+UUID().uuidString)
        try fm.createDirectory(at: root, withIntermediateDirectories: false)
        defer { try? fm.removeItem(at: root) }
        let story = root.appendingPathComponent("story")
        let campaign = story.appendingPathComponent("gtaiv/drive_c/Documents and Settings/Player/Local Settings/Application Data/Rockstar Games/GTA IV/savegames/user_ee000000deadc0de")
        try fm.createDirectory(at: campaign, withIntermediateDirectories: true)
        let canary = campaign.appendingPathComponent("SGTA400")
        let bytes = Data("campaign canary".utf8)
        try bytes.write(to: canary)
        let base = root.appendingPathComponent("libertylink")
        let accountID = String(repeating:"a",count:32)
        let otherID = String(repeating:"b",count:32)
        let fakeEnv = ["LLMP_NATIVE_HOST":"bad","LL_COMMUNITY_ORIGIN":"https://example.invalid",
                       "GTAIV_SAVE_SYNC":"1","HOME":story.path,"GTAIV_TRAINER":"1","TOKEN":"private"]
        let first = try MacCommunityProfile.prepare(accountID:accountID,sourceDataHome:story,
                                                    protectionRoot:base,baseEnvironment:fakeEnv)
        let second = try MacCommunityProfile.prepare(accountID:otherID,sourceDataHome:story,
                                                     protectionRoot:base,baseEnvironment:fakeEnv)
        precondition(first.root != second.root && first.belongs(to:accountID) && !first.belongs(to:otherID))
        precondition(first.environment["GTAIV_SAVE_SYNC"]=="0" && first.environment["GTAIV_TRAINER"]=="0")
        precondition(first.environment["TOKEN"]==nil && first.environment["LLMP_NATIVE_HOST"]==nil &&
                     first.environment["LL_COMMUNITY_ORIGIN"]==nil)
        let tempData = first.root.appendingPathComponent("data")
        precondition(first.environment["XDG_DATA_HOME"]==tempData.path)
        let empty = try fm.contentsOfDirectory(atPath:tempData.path)
        precondition(empty.isEmpty)
        let original = try Data(contentsOf:canary)
        precondition(original==bytes)
        let isolated = tempData.appendingPathComponent("gtaiv/new-local-only")
        try fm.createDirectory(at: isolated.deletingLastPathComponent(), withIntermediateDirectories:true)
        try Data("fixture new progress".utf8).write(to:isolated)
        let clean = try MacCommunityProfile.prepare(accountID:accountID,sourceDataHome:story,
                                                    protectionRoot:base,baseEnvironment:fakeEnv)
        let cleanContents = try fm.contentsOfDirectory(atPath:clean.root.appendingPathComponent("data").path)
        precondition(cleanContents.isEmpty)
        var refused = false
        do {
            _ = try MacCommunityProfile.prepare(accountID:accountID,sourceDataHome:story,
                        protectionRoot:campaign,baseEnvironment:fakeEnv)
        } catch { refused=true }
        precondition(refused,"Never place profile inside campaign data")
        let alias = root.appendingPathComponent("alias")
        try fm.createSymbolicLink(at:alias,withDestinationURL:base)
        refused=false
        do {
            _ = try MacCommunityProfile.prepare(accountID:accountID,sourceDataHome:story,
                        protectionRoot:alias,baseEnvironment:fakeEnv)
        } catch { refused=true }
        precondition(refused,"Reject redirected base")
        let final = try Data(contentsOf:canary)
        precondition(final==bytes)
        print("MAC COMMUNITY PROFILE LAUNCHER FIXTURE PASSED")
        if CommandLine.arguments.count == 2 {
            // Call the exact native guard against the real launcher-generated environment,
            // not GTA IV and not a player's existing profile.
            let p = Process()
            p.executableURL=URL(fileURLWithPath:CommandLine.arguments[1])
            p.arguments=["--llmp-community-profile-probe"]
            p.environment=clean.environment
            try p.run()
            p.waitUntilExit()
            precondition(p.terminationStatus==0)
            print("MAC COMMUNITY SWIFT->NATIVE PROFILE PROBE PASSED")
        }
    }
}
