import Foundation

private func check(_ condition: Bool) { if !condition { fatalError("fixture assertion") } }
private func opaque(_ value: UInt8) -> String {
    Data(repeating: value, count:32).base64EncodedString().replacingOccurrences(of:"+",with:"-").replacingOccurrences(of:"/",with:"_").replacingOccurrences(of:"=",with:"")
}
private final class MockEntryProtocol: URLProtocol {
    override class func canInit(with request: URLRequest) -> Bool { true }
    override class func canonicalRequest(for request: URLRequest) -> URLRequest { request }
    override func startLoading() {
        do {
            check(request.url?.absoluteString == "https://entry-fixture.invalid/v1/entry")
            check(request.value(forHTTPHeaderField:"Authorization") == "Bearer " + opaque(42))
            var raw = request.httpBody ?? Data()
            if raw.isEmpty, let stream = request.httpBodyStream {
                stream.open(); defer { stream.close() }; var b = [UInt8](repeating: 0, count: 1024)
                while stream.hasBytesAvailable { let n = stream.read(&b, maxLength: b.count); if n <= 0 { break }; raw.append(contentsOf:b.prefix(n)) }
            }
            var json = try JSONSerialization.jsonObject(with:raw) as! [String:Any]
            check(json["server"] as? String == "official-community" && json["context"] as? String == "Community" && json["mode"] as? String == "Freeroam")
            let challenge = json["challenge"] as! String
            let index = (1...3).first { challenge == opaque(UInt8($0)) }!
            check(index == 1 || index == 3 ? json["previous"] is NSNull : json["previous"] as? String == opaque(11))
            json["ticket"] = opaque(UInt8(index + 20)); json["expiresInMs"] = 30000
            let data = try JSONSerialization.data(withJSONObject:json)
            client?.urlProtocol(self,didReceive:HTTPURLResponse(url:request.url!,statusCode:200,httpVersion:"HTTP/1.1",headerFields:nil)!,cacheStoragePolicy:.notAllowed)
            client?.urlProtocol(self,didLoad:data); client?.urlProtocolDidFinishLoading(self)
        } catch { client?.urlProtocol(self,didFailWithError:error) }
    }
    override func stopLoading() {}
}
@main struct Fixture {
    static func main() async throws {
        let args = CommandLine.arguments
        let anchor = try Data(contentsOf:URL(fileURLWithPath:args[1]))
        let port = UInt16(args[2])!
        let cfg = URLSessionConfiguration.ephemeral; cfg.protocolClasses = [MockEntryProtocol.self]
        let session = URLSession(configuration:cfg)
        let cb: LCT1EntryCallback = { challenge, previous in
            try await CommunityEntryV1.issue(client:session,origin:URL(string:"https://entry-fixture.invalid")!,session:opaque(42),challenge:challenge,previous:previous)
        }
        if args[3] == "go" {
            func mock(_ account: UInt8) -> LCT1EntryCallback {
                { challenge, _ in
                    // Deliberately fake ticket encoding understood only by the synthetic verifier.
                    let decoded = Data(base64Encoded: challenge.replacingOccurrences(of:"-",with:"+").replacingOccurrences(of:"_",with:"/")+"=")!
                    var token = decoded; token[0] = account
                    return token.base64EncodedString().replacingOccurrences(of:"+",with:"-").replacingOccurrences(of:"/",with:"_").replacingOccurrences(of:"=",with:"")
                }
            }
            let a = try CommunityLCT1Test(port:port,testAnchorDER:anchor,entry:mock(1))
            let b = try CommunityLCT1Test(port:port,testAnchorDER:anchor,entry:mock(2))
            check(try await a.admit() == 0); check(try await b.admit() == 1)
            check(try await a.sample(x:1,y:2,z:3).isEmpty)
            check(try await b.sample(x:4,y:5,z:6) == [LCT1Sample(slot:0,sequence:1,x:1,y:2,z:3)])
            check(try await a.sample(x:2,y:3,z:4) == [LCT1Sample(slot:1,sequence:1,x:4,y:5,z:6)])
            try await a.disconnectForReconnect(); check(try await a.admit(reconnect:true) == 0)
            check(try await a.sample(x:8,y:9,z:10) == [LCT1Sample(slot:1,sequence:1,x:4,y:5,z:6)])
            try await a.quit(); try await b.quit(); print("actual Go LCT1 transport + Swift two peers/reconnect PASS (synthetic issuer)"); return
        }
        let client = try CommunityLCT1Test(port:port,testAnchorDER:anchor,entry:cb)
        if args[3] == "untrusted" {
            do { _ = try await client.admit(); fatalError("wrong certificate accepted") } catch { print("wrong trust/identity rejected") }
            return
        }
        check(try await client.admit() == 0)
        if args[3] == "malformed" {
            do { _ = try await client.sample(x: .nan, y: 0, z: 0); fatalError("sent invalid position") }
            catch let e as LCT1Failure { check(e == .invalidState) }
            do { _ = try await client.sample(x:1,y:2,z:3); fatalError("accepted malformed S") }
            catch let e as LCT1Failure { check(e == .malformed) }
            do { _ = try await client.sample(x:1,y:2,z:3); fatalError("used closed transport") }
            catch let e as LCT1Failure { check(e == .invalidState) }
            print("inbound malformed sample and outbound nonfinite rejected")
            return
        }
        let peers = try await client.sample(x:1,y:2,z:3)
        check(peers == [LCT1Sample(slot:1,sequence:9,x:4,y:5,z:6)])
        check(try await client.sample(x:2,y:3,z:4).isEmpty)
        try await client.disconnectForReconnect()
        check(try await client.admit(reconnect:true) == 1)
        check(try await client.sample(x:1,y:2,z:3).isEmpty)
        try await client.quit()
        let lost = try CommunityLCT1Test(port:port,testAnchorDER:anchor,entry:cb)
        do { _ = try await lost.admit(); fatalError("lost A accepted") } catch let e as LCT1Failure { check(e == .admissionUncertain) }
        do { _ = try await lost.admit(); fatalError("retried ambiguous join") } catch let e as LCT1Failure { check(e == .invalidState) }
        print("LCT1 loopback TLS / mocked authenticated Entry / reconnect / lost A PASS")
    }
}
