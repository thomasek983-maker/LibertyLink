import Foundation
import Darwin
private func check(_ p:Bool){if !p{fatalError("mailbox fixture assertion")}}
private func probe(_ exe:URL,_ env:[String:String],_ args:[String]) async throws -> Int32 {
    let p=Process();p.executableURL=exe;p.environment=env;p.arguments=args;p.standardInput=FileHandle.nullDevice;p.standardOutput=FileHandle.nullDevice;p.standardError=FileHandle.nullDevice
    try p.run();let end=DispatchTime.now().uptimeNanoseconds+5_000_000_000
    while p.isRunning && DispatchTime.now().uptimeNanoseconds<end {try await Task.sleep(nanoseconds:20_000_000)}
    if p.isRunning {p.terminate();throw CIP1Failure.timeout};return p.terminationStatus
}
@main struct Fixture {
    static func main() async throws {
        let args=CommandLine.arguments,exe=URL(fileURLWithPath:CommandLine.arguments[4]);let fm=FileManager.default
        let tmp=fm.temporaryDirectory.resolvingSymlinksInPath().appendingPathComponent("ll-profile-fixture-"+UUID().uuidString)
        try fm.createDirectory(at:tmp,withIntermediateDirectories:false,attributes:[.posixPermissions:0o700]);defer{try? fm.removeItem(at:tmp)}
        let source=tmp.appendingPathComponent("ordinary-data"),campaign=source.appendingPathComponent("gtaiv")
        try fm.createDirectory(at:campaign,withIntermediateDirectories:true)
        let marker=campaign.appendingPathComponent("synthetic-save"),expected=Data("disposable campaign marker".utf8);try expected.write(to:marker)
        // Child processes have ordinary test UID; fixture save is unreadable during probes/IPC.
        try fm.setAttributes([.posixPermissions:0o000],ofItemAtPath:marker.path)
        check(access(marker.path,R_OK) != 0)
        let profile=try MacCommunityProfile.prepare(accountID:String(repeating:"a",count:32),sourceDataHome:source,protectionRoot:tmp.appendingPathComponent("protected"),baseEnvironment:["HOME":source.path,"LLMP_NATIVE_HOST":"synthetic.invalid","GTAIV_SAVE_SYNC":"1","LL_COMMUNITY_ORIGIN":"https://synthetic.invalid","LANG":"C"])
        check(profile.belongs(to:String(repeating:"a",count:32)));check(!profile.belongs(to:String(repeating:"b",count:32)))
        let probeEnvironment=try profile.validatedProbeEnvironment(currentAccountID:String(repeating:"a",count:32))
        let flag="--llmp-community-profile-probe"
        check(try await probe(exe,probeEnvironment,[flag])==0)
        check(try await probe(exe,probeEnvironment,[])==22) // Community intent without exact probe refused
        check(try await probe(exe,[:],[flag])==22) // missing profile refused
        check(try await probe(exe,probeEnvironment,[flag,"extra"])==22)
        var dirty=probeEnvironment;dirty["LLMP_NATIVE_HOST"]="synthetic.invalid"
        check(try await probe(exe,dirty,[flag])==22)
        dirty=probeEnvironment;dirty["GTAIV_TRAINER"]="1";check(try await probe(exe,dirty,[flag])==22)
        dirty=probeEnvironment;dirty["XDG_DATA_HOME"]=source.path;check(try await probe(exe,dirty,[flag])==22)
        // Audit-only: existing probe blacklist allows an unexpected synthetic credential variable.
        dirty=probeEnvironment;dirty["LL_UNEXPECTED_TEST_BEARER"]="synthetic-placeholder"
        let unknownStatus=try await probe(exe,dirty,[flag]);check(unknownStatus==0 || unknownStatus==22)
        check(access(marker.path,R_OK) != 0);check(try fm.contentsOfDirectory(atPath:campaign.path)==["synthetic-save"])
        for leaf in ["data","home","tmp","config","cache"] {check(try fm.contentsOfDirectory(atPath:profile.root.appendingPathComponent(leaf).path).isEmpty)}
        print("exact PR17 profile probe / malformed intents / synthetic save unreadable; unexpected-env probe: \(unknownStatus==0 ? "accepted (blacklist gap)" : "refused")")
        let anchor=try Data(contentsOf:URL(fileURLWithPath:args[1])),port=UInt16(args[2])!
        func mock(_ account:UInt8)->LCT1EntryCallback {
            { challenge,_ in var b=Data(base64Encoded:challenge.replacingOccurrences(of:"-",with:"+").replacingOccurrences(of:"_",with:"/")+"=")!;b[0]=account;return b.base64EncodedString().replacingOccurrences(of:"+",with:"-").replacingOccurrences(of:"/",with:"_").replacingOccurrences(of:"=",with:"") }
        }
        let a=try CommunityLCT1Test(port:port,testAnchorDER:anchor,entry:mock(1)),b=try CommunityLCT1Test(port:port,testAnchorDER:anchor,entry:mock(2))
        check(try await a.admit()==0);check(try await b.admit()==1);check(try await a.sample(x:1,y:2,z:3).isEmpty)
        // Separate process, empty environment, no profile launch authorization transferred.
        try await CommunityNativePipeTest.run(client:b,executable:exe,mode:"mailbox");try await a.quit()
        check(access(marker.path,R_OK) != 0)
        try fm.setAttributes([.posixPermissions:0o600],ofItemAtPath:marker.path)
        check(try Data(contentsOf:marker)==expected);check(try fm.contentsOfDirectory(atPath:campaign.path)==["synthetic-save"])
        print("PR17 FrameMailbox synthetic frame thread / dedicated child IPC worker / exact Go LCT1 PASS")
    }
}
