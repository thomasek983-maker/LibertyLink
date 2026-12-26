// SPDX-License-Identifier: GPL-3.0-only
// In-memory URL loading fixture. Only synthetic tokens appear here.
private final class EntryFixture: URLProtocol, @unchecked Sendable {
    override class func canInit(with request: URLRequest) -> Bool { true }
    override class func canonicalRequest(for request: URLRequest) -> URLRequest { request }
    override func stopLoading() {}
    override func startLoading() {
        let session = String(repeating:"A",count:43)
        guard request.url?.absoluteString == "https://entry.invalid/v1/entry",
              request.httpMethod == "POST",
              request.value(forHTTPHeaderField:"Authorization") == "Bearer " + session,
              let data = request.httpBody,
              var fields = try? JSONSerialization.jsonObject(with:data) as? [String:Any],
              fields.count == 6, fields["context"] as? String == "Community",
              fields["server"] as? String == "official-community",
              fields["mode"] as? String == "Freeroam", fields["version"] as? Int == 1
        else { client?.urlProtocol(self,didFailWithError:URLError(.badURL)); return }
        if fields["challenge"] as? String == String(repeating:"C",count:43) { fields["mode"]="Story" }
        fields["ticket"]=String(repeating:"T",count:43)
        fields["expiresInMs"]=30000
        let response = HTTPURLResponse(url:request.url!,statusCode:200,httpVersion:nil,headerFields:nil)!
        client?.urlProtocol(self,didReceive:response,cacheStoragePolicy:.notAllowed)
        client?.urlProtocol(self,didLoad:try! JSONSerialization.data(withJSONObject:fields))
        client?.urlProtocolDidFinishLoading(self)
    }
}
@main struct EntryProbe {
    static func main() async throws {
        let config = URLSessionConfiguration.ephemeral
        config.protocolClasses = [EntryFixture.self]
        let client = URLSession(configuration:config,delegate:NoCommunityRedirect(),delegateQueue:nil)
        defer { client.invalidateAndCancel() }
        func issue(_ challenge: String, _ previous: String?) async throws -> String {
            try await CommunityEntryV1.issue(client:client,origin:URL(string:"https://entry.invalid")!,
                session:String(repeating:"A",count:43),challenge:String(repeating:challenge,count:43),previous:previous)
        }
        for previous in [nil,String(repeating:"B",count:43)] {
            let ticket = try await issue("D",previous)
            guard ticket.count == 43 else { throw URLError(.badServerResponse) }
        }
        do {
            _ = try await issue("C",nil)
            fatalError("Accepted a mismatched mode")
        } catch let error as URLError where error.code == .badServerResponse {}
        print("Swift entry request, reconnect and rejection fixture passed")
    }
}
