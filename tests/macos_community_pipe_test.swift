import Foundation
private func check(_ condition:Bool){if !condition {fatalError("CIP1 assertion")}}
@main struct Fixture {
    static func main() async throws {
        let args=CommandLine.arguments
        let anchor=try Data(contentsOf:URL(fileURLWithPath:args[1])),port=UInt16(args[2])!,exe=URL(fileURLWithPath:args[4])
        func mock(_ account:UInt8)->LCT1EntryCallback {
            { challenge,_ in
                var b=Data(base64Encoded:challenge.replacingOccurrences(of:"-",with:"+").replacingOccurrences(of:"_",with:"/")+"=")!
                b[0]=account
                return b.base64EncodedString().replacingOccurrences(of:"+",with:"-").replacingOccurrences(of:"/",with:"_").replacingOccurrences(of:"=",with:"")
            }
        }
        let a=try CommunityLCT1Test(port:port,testAnchorDER:anchor,entry:mock(1)),b=try CommunityLCT1Test(port:port,testAnchorDER:anchor,entry:mock(2))
        check(try await a.admit()==0);check(try await b.admit()==1)
        check(try await a.sample(x:1,y:2,z:3).isEmpty)
        try await CommunityNativePipeTest.run(client:b,executable:exe)
        try await a.quit()
        for (mode, expected) in [("wrong-peer",CIP1Failure.identity),("wrong-launcher",.io),("malformed",.malformed),("timeout",.timeout)] {
            try await Task.sleep(nanoseconds:200_000_000)
            let c=try CommunityLCT1Test(port:port,testAnchorDER:anchor,entry:mock(2))
            _=try await c.admit()
            do { try await CommunityNativePipeTest.run(client:c,executable:exe,mode:mode);fatalError("unexpected pipe accepted") }
            catch let e as CIP1Failure { check(e==expected) }
            do { _=try await c.admit(reconnect:true);fatalError("IPC loss allowed reconnect") } catch let e as LCT1Failure {check(e == .invalidState)}
            do { _=try await c.admit();fatalError("IPC loss allowed automatic join") } catch let e as LCT1Failure {check(e == .invalidState)}
            print("CIP1 \(mode) rejected, LCT1 terminal")
        }
        print("CIP1 Swift launcher ↔ native C++ child ↔ exact Go LCT1 PASS")
    }
}
