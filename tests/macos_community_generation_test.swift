import Foundation
private func check(_ p:Bool){if !p{fatalError("generation fixture assertion")}}
private func mock(_ account:UInt8)->LCT1EntryCallback {
    { challenge,_ in var b=Data(base64Encoded:challenge.replacingOccurrences(of:"-",with:"+").replacingOccurrences(of:"_",with:"/")+"=")!;b[0]=account;return b.base64EncodedString().replacingOccurrences(of:"+",with:"-").replacingOccurrences(of:"/",with:"_").replacingOccurrences(of:"=",with:"") }
}
private func rejected(_ client:CommunityLCT1Test) async throws {
    check(await client.generationAdmission()==nil);check(await client.generationSnapshot().isEmpty)
    do{_ = try await client.admitGeneration(reconnect:true);fatalError("unexpected reconnect") }catch let e as LCT1Failure{check(e == .invalidState)}
    do{_ = try await client.admitGeneration();fatalError("unexpected fresh join") }catch let e as LCT1Failure{check(e == .invalidState)}
}
@main struct Fixture {
    static func main() async throws {
        let args=CommandLine.arguments,anchor=try Data(contentsOf:URL(fileURLWithPath:args[1])),port=UInt16(args[2])!,scenario=args[3]
        // Mailbox validation independent of TLS: no row-index key, complete replacement, expiry.
        var m=LCT1GenerationMailbox();let epoch=Data(repeating:1,count:16),own=LCT1PeerKey(epoch:epoch,generation:4),peer=LCT1PeerKey(epoch:epoch,generation:2)
        let row=LCT1GenerationSample(peer:peer,sequence:9,x:1,y:2,z:3)
        try m.publish([row],own:own,now:1);check(m.visible(now:2)==[peer:row]);check(m.visible(now:500_000_002).isEmpty)
        try m.publish([],own:own,now:3);check(m.visible(now:4).isEmpty)
        for invalid in [LCT1GenerationSample(peer:peer,sequence:8,x:1,y:2,z:3),LCT1GenerationSample(peer:peer,sequence:9,x:2,y:2,z:3),LCT1GenerationSample(peer:own,sequence:1,x:0,y:0,z:0),LCT1GenerationSample(peer:LCT1PeerKey(epoch:Data(repeating:2,count:16),generation:5),sequence:1,x:0,y:0,z:0)] {
            do{try m.publish([invalid],own:own,now:4);fatalError("invalid snapshot accepted")}catch let e as LCT1Failure{check(e == .malformed)}
        }
        do{try m.publish([row,row],own:own,now:4);fatalError("duplicate key accepted")}catch let e as LCT1Failure{check(e == .malformed)}
        let a=try CommunityLCT1Test(port:port,testAnchorDER:anchor,mode:.generation,entry:mock(1))
        if args.count>4 {
            let b=try CommunityLCT1Test(port:port,testAnchorDER:anchor,mode:.generation,entry:mock(2))
            _=try await a.admitGeneration();_=try await b.admitGeneration();check(try await a.sampleGeneration(x:1,y:2,z:3).isEmpty)
            try await CommunityNativePipeTest.run(client:b,executable:URL(fileURLWithPath:args[4]),mode:"generation",generationWire:true)
            try await a.quit();check(await b.generationSnapshot().isEmpty)
            print("actual Swift CIP2 ↔ native separate generation-key C++ child ↔ exact Go PASS");return
        }
        if scenario != "go" {
            if scenario.hasPrefix("ack-") {
                do{_ = try await a.admitGeneration();fatalError("invalid B accepted")}catch let e as LCT1Failure{check(e == .admissionUncertain)}
            } else if scenario.hasPrefix("reconnect-") {
                _=try await a.admitGeneration();try await a.disconnectForReconnect()
                do{_ = try await a.admitGeneration(reconnect:true);fatalError("invalid reconnect accepted")}catch let e as LCT1Failure{check(e == .admissionUncertain)}
            } else {
                _=try await a.admitGeneration()
                if scenario=="sample-regression" || scenario=="sample-conflict" { _=try await a.sampleGeneration(x:1,y:2,z:3) }
                do{_ = try await a.sampleGeneration(x:1,y:2,z:3);fatalError("invalid T accepted")}catch let e as LCT1Failure{check(e == .malformed)}
            }
            try await rejected(a);print("generation wire \(scenario) rejected");return
        }
        // Explicit mode cannot be accidentally used through old slot APIs.
        do{_ = try await a.admit();fatalError("legacy downgrade")}catch let e as LCT1Failure{check(e == .invalidState)}
        let b=try CommunityLCT1Test(port:port,testAnchorDER:anchor,mode:.generation,entry:mock(2))
        let aKey=try await a.admitGeneration(),bKey=try await b.admitGeneration()
        check(aKey.epoch==bKey.epoch&&aKey != bKey&&bKey.generation>aKey.generation)
        check(try await a.sampleGeneration(x:1,y:2,z:3).isEmpty)
        let fromA=LCT1GenerationSample(peer:aKey,sequence:1,x:1,y:2,z:3)
        check(try await b.sampleGeneration(x:4,y:5,z:6)==[fromA])
        check(try await a.sampleGeneration(x:1,y:2,z:3)==[LCT1GenerationSample(peer:bKey,sequence:1,x:4,y:5,z:6)])
        check(await a.generationSnapshot().keys.contains(bKey))
        try await b.disconnectForReconnect();check(await b.generationSnapshot().isEmpty)
        // A's snapshot must remove the disconnected generation, not retain slot identity.
        try await Task.sleep(nanoseconds:150_000_000);check(try await a.sampleGeneration(x:1,y:2,z:3).isEmpty);check(await a.generationSnapshot().isEmpty)
        let newB=try await b.admitGeneration(reconnect:true);check(newB.epoch==bKey.epoch&&newB.generation>bKey.generation)
        let received=try await b.sampleGeneration(x:4,y:5,z:6);check(received.count==1&&received[0].peer==aKey)
        let fresh=try await a.sampleGeneration(x:1,y:2,z:3);check(fresh==[LCT1GenerationSample(peer:newB,sequence:1,x:4,y:5,z:6)])
        try await b.quit();try await a.quit();check(await a.generationSnapshot().isEmpty)
        try await Task.sleep(nanoseconds:200_000_000)
        // Old syntax remains separately usable on the same server, never automatic fallback.
        let l=try CommunityLCT1Test(port:port,testAnchorDER:anchor,entry:mock(1)),r=try CommunityLCT1Test(port:port,testAnchorDER:anchor,entry:mock(2))
        _=try await l.admit();_=try await r.admit();check(try await l.sample(x:1,y:2,z:3).isEmpty);check(try await r.sample(x:4,y:5,z:6).count==1);try await l.quit();try await r.quit()
        print("actual Go generation + reciprocal peer keys + disconnect/reconnect rotation + explicit legacy compatibility PASS")
    }
}
