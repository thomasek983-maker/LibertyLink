// SPDX-License-Identifier: GPL-3.0-only
import Foundation
#if canImport(Darwin)
import Darwin
#else
import Glibc
#endif

@main struct CommunityProfileTest {
    // Foundation Process on macOS may add/normalize environment values.
    // Test the launcher's exact explicit envp with POSIX spawn. This helper
    // starts the compiled *no-game fixture*, not an installed GTA executable.
    static func spawnProbe(_ executable: String, environment: [String:String]) throws -> Int32 {
        var argv = [strdup(executable), strdup("--llmp-community-profile-probe"), nil]
        var envp = environment.sorted { $0.key < $1.key }.map { strdup("\($0.key)=\($0.value)") }
        envp.append(nil)
        defer { for p in argv { free(p) }; for p in envp { free(p) } }
        guard argv.dropLast().allSatisfy({ $0 != nil }),
              envp.dropLast().allSatisfy({ $0 != nil }) else {
            throw NSError(domain:NSPOSIXErrorDomain,code:Int(ENOMEM))
        }
        var pid: pid_t = 0
        let code = argv.withUnsafeMutableBufferPointer { args in
            envp.withUnsafeMutableBufferPointer { env in
                posix_spawn(&pid, executable, nil, nil, args.baseAddress!, env.baseAddress!)
            }
        }
        guard code == 0 else { throw NSError(domain:NSPOSIXErrorDomain,code:Int(code)) }
        var status: Int32 = 0
        var waited: pid_t
        repeat { waited = waitpid(pid, &status, 0) } while waited == -1 && errno == EINTR
        guard waited == pid, (status & 0x7f) == 0 else {
            throw NSError(domain:"LibertyLink.CommunityFixture",code:1)
        }
        return (status >> 8) & 0xff
    }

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
        let verifiedEnvironment = try first.validatedProbeEnvironment(currentAccountID:accountID)
        func reject(_ action: () throws -> Void) {
            do { try action(); preconditionFailure("Expected probe refusal") } catch { }
        }
        reject({_ = try first.validatedProbeEnvironment(currentAccountID:otherID)})
        precondition(verifiedEnvironment["GTAIV_SAVE_SYNC"]=="0" && verifiedEnvironment["GTAIV_TRAINER"]=="0")
        precondition(verifiedEnvironment["TOKEN"]==nil && verifiedEnvironment["LLMP_NATIVE_HOST"]==nil &&
                     verifiedEnvironment["LL_COMMUNITY_ORIGIN"]==nil)
        let tempData = first.root.appendingPathComponent("data")
        guard let dataPath = realpath(tempData.path,nil) else {
            throw NSError(domain:NSPOSIXErrorDomain,code:Int(errno))
        }
        let canonicalData = String(cString:dataPath)
        free(dataPath)
        precondition(verifiedEnvironment["XDG_DATA_HOME"]==canonicalData)
        let empty = try fm.contentsOfDirectory(atPath:tempData.path)
        precondition(empty.isEmpty)
        let original = try Data(contentsOf:canary)
        precondition(original==bytes)
        let isolated = tempData.appendingPathComponent("gtaiv/new-local-only")
        try fm.createDirectory(at: isolated.deletingLastPathComponent(), withIntermediateDirectories:true)
        try Data("fixture new progress".utf8).write(to:isolated)
        reject({_ = try first.validatedProbeEnvironment(currentAccountID:accountID)})
        let secondHome = second.root.appendingPathComponent("home"), moved = second.root.appendingPathComponent("moved-home")
        try fm.moveItem(at:secondHome,to:moved)
        try fm.createDirectory(at:secondHome,withIntermediateDirectories:false,attributes:[.posixPermissions:0o700])
        // Remove the extra entry so the identity check, not only layout, rejects replacement.
        try fm.moveItem(at:moved,to:root.appendingPathComponent("old-home"))
        reject({_ = try second.validatedProbeEnvironment(currentAccountID:otherID)})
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
            let status = try spawnProbe(CommandLine.arguments[1],environment:try clean.validatedProbeEnvironment(currentAccountID:accountID))
            precondition(status==0,"Native profile probe refused exact launcher environment")
            print("MAC COMMUNITY SWIFT->NATIVE PROFILE PROBE PASSED")
        }
    }
}
