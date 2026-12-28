// SPDX-License-Identifier: GPL-3.0-only
// Fixture-only HTTPS account session and macOS pinned TLS channel. No UI/game integration.
import Foundation

final class LLFixtureAccountSession: LLFixtureSession {
    private let accountID: String
    private var bearer: String?
    private let apiPort: UInt16
    private let connectAPI: (LLFixtureDeadline) throws -> LLFixtureChannel
    private let lock = NSLock()
    private var valid = true
    init(accountID: String, bearer: String, apiPort: UInt16, connectAPI: @escaping (LLFixtureDeadline) throws -> LLFixtureChannel) throws {
        guard llFixtureID(accountID,.ownership), llFixtureOpaque(bearer), apiPort >= 1024 else { throw LLFixtureFailure.invalid }
        self.accountID = accountID; self.bearer = bearer; self.apiPort = apiPort; self.connectAPI = connectAPI
    }
    var current: Bool { lock.lock(); defer { lock.unlock() }; return valid }
    func invalidate() { lock.lock(); valid = false; bearer = nil; lock.unlock() }
    private func activeBearer() throws -> String { lock.lock(); defer { lock.unlock() }; guard valid, let value = bearer else { throw LLFixtureFailure.refused }; return value }
    // Private fixed method/path only. Never accepts a caller-selected endpoint,
    // redirect, arbitrary header or account identity. Bounded HTTP/1.1 framing.
    private func request(entry: [UInt8]?, until: LLFixtureDeadline) throws -> [UInt8] {
        guard current else { throw LLFixtureFailure.refused }
        let s = try connectAPI(until); defer { s.close() }
        let method = entry == nil ? "GET /v1/me" : "POST /v1/entry"
        let bearer = try activeBearer()
        var header = "\(method) HTTP/1.1\r\nHost: 127.0.0.1:\(apiPort)\r\nAuthorization: Bearer \(bearer)\r\nAccept: application/json\r\nConnection: close\r\n"
        if let body = entry { header += "Content-Type: application/json\r\nContent-Length: \(body.count)\r\n" }
        let bytes = Array((header + "\r\n").utf8) + (entry ?? [])
        guard current else { throw LLFixtureFailure.refused }
        try s.write(bytes,until:until)
        var response = [UInt8]()
        while !response.suffix(4).elementsEqual([13,10,13,10]) {
            guard response.count < 8192 else { throw LLFixtureFailure.invalid }
            let byte = try s.readExactly(1,until:until)
            guard byte.count == 1 else { throw LLFixtureFailure.invalid }; response += byte
        }
        let lines = try llFixtureASCII(Array(response.dropLast(4))).components(separatedBy:"\r\n")
        guard let first = lines.first, first == "HTTP/1.1 200" || first.hasPrefix("HTTP/1.1 200 ") else { throw LLFixtureFailure.refused }
        var headers = [String:String]()
        for h in lines.dropFirst() {
            guard let colon = h.firstIndex(of:":"), colon != h.startIndex else { throw LLFixtureFailure.invalid }
            let name = String(h[..<colon]).lowercased(), value = String(h[h.index(after:colon)...]).trimmingCharacters(in:.whitespaces)
            guard name.utf8.allSatisfy({ (97...122).contains($0) || (48...57).contains($0) || $0 == 45 }),
                  value.utf8.allSatisfy({ (32...126).contains($0) }), headers[name] == nil else { throw LLFixtureFailure.invalid }
            headers[name] = value
        }
        guard headers["transfer-encoding"] == nil, headers["content-encoding"] == nil,
              let length = headers["content-length"], length.utf8.allSatisfy({(48...57).contains($0)}),
              let n = Int(length), (1...4096).contains(n),
              let type = headers["content-type"], type == "application/json" || type.lowercased().hasPrefix("application/json;") else { throw LLFixtureFailure.invalid }
        let data = try s.readExactly(n,until:until)
        guard current, data.count == n else { throw LLFixtureFailure.refused }; return data
    }
    func issue(challenge: String, previous: String?, until: LLFixtureDeadline) throws -> [UInt8] {
        guard llFixtureOpaque(challenge), previous.map(llFixtureOpaque) ?? true else { throw LLFixtureFailure.invalid }
        do {
            // Verify the account session belongs to the exact pinned account and
            // API origin before every fresh challenge, including explicit R.
            try llFixtureValidateAccount(request(entry:nil,until:until),expectedID:accountID)
            let body: [String:Any] = ["version":1,"server":"official-community","context":"Community","mode":"Freeroam",
                                     "challenge":challenge,"previous":previous.map { $0 as Any } ?? NSNull()]
            let response = try request(entry:Array(JSONSerialization.data(withJSONObject:body)),until:until)
            _ = try llFixtureEntryTicket(response,challenge:challenge,previous:previous)
            guard current else { throw LLFixtureFailure.refused }; return response
        } catch { invalidate(); throw LLFixtureFailure.refused }
    }
}

#if os(macOS)
import Network
import Security

private final class LLFixtureSignal<T>: @unchecked Sendable {
    private let lock = NSLock(), sem = DispatchSemaphore(value:0)
    private var result: Result<T,Error>?
    func finish(_ value: Result<T,Error>) {
        lock.lock(); defer { lock.unlock() }
        guard result == nil else { return }; result = value; sem.signal()
    }
    func get(_ until: LLFixtureDeadline) throws -> T {
        guard sem.wait(timeout:DispatchTime(uptimeNanoseconds:until)) == .success else { throw LLFixtureFailure.unavailable }
        lock.lock(); defer { lock.unlock() }
        guard let r = result else { throw LLFixtureFailure.unavailable }; return try r.get()
    }
}

// This class is deliberately limited to a disposable 127.0.0.1 endpoint,
// fixture TLS 1.3 and a supplied exact DER leaf certificate. It neither
// installs a trust root nor applies a permissive trust override to the Mac.
final class LLFixtureMacTLSChannel: LLFixtureChannel {
    private let connection: NWConnection
    private let queue: DispatchQueue
    private var buffered = [UInt8]()
    private var eof = false
    init(port: UInt16, certificateDER: Data?, until: LLFixtureDeadline, officialBeta: Bool = false) throws {
        let host=officialBeta ? "144.24.204.196" : "127.0.0.1"
        guard port >= 1024, let endpointPort = NWEndpoint.Port(rawValue:port),
              let address = IPv4Address(host),
              officialBeta ? (port == 9443 && certificateDER == nil) : (certificateDER != nil) else { throw LLFixtureFailure.invalid }
        let certificate=certificateDER.flatMap { SecCertificateCreateWithData(nil,$0 as CFData) }
        if !officialBeta && certificate == nil { throw LLFixtureFailure.invalid }
        let ioQueue = DispatchQueue(label:"libertylink.fixture.tls")
        let tls = NWProtocolTLS.Options(), opts = tls.securityProtocolOptions
        sec_protocol_options_set_min_tls_protocol_version(opts,.TLSv13)
        sec_protocol_options_set_max_tls_protocol_version(opts,.TLSv13)
        sec_protocol_options_set_tls_server_name(opts,host)
        sec_protocol_options_set_verify_block(opts,{ _,trust,done in
            let t = sec_trust_copy_ref(trust).takeRetainedValue()
            guard SecTrustSetPolicies(t,SecPolicyCreateSSL(true,host as CFString)) == errSecSuccess else { done(false); return }
            if officialBeta {
                // Default system trust and exact IP SAN. Never add a
                // user-supplied certificate or custom root in public mode.
                done(SecTrustEvaluateWithError(t,nil));return
            }
            guard let certificate,let certificateDER,
                  SecTrustSetAnchorCertificates(t,[certificate] as CFArray) == errSecSuccess,
                  SecTrustSetAnchorCertificatesOnly(t,true) == errSecSuccess,
                  SecTrustSetNetworkFetchAllowed(t,false) == errSecSuccess,
                  SecTrustEvaluateWithError(t,nil),
                  let chain = SecTrustCopyCertificateChain(t) as? [SecCertificate],
                  let leaf = chain.first, SecCertificateCopyData(leaf) as Data == certificateDER else { done(false); return }
            done(true)
        },ioQueue)
        let tcp = NWProtocolTCP.Options(); tcp.noDelay = true
        queue = ioQueue
        connection = NWConnection(host:.ipv4(address),port:endpointPort,using:NWParameters(tls:tls,tcp:tcp))
        let ready = LLFixtureSignal<Void>()
        connection.stateUpdateHandler = { state in
            switch state { case .ready: ready.finish(.success(())); case .failed, .cancelled, .waiting: ready.finish(.failure(LLFixtureFailure.unavailable)); default: break }
        }
        connection.start(queue:queue)
        do { try ready.get(until) } catch { connection.cancel(); throw LLFixtureFailure.unavailable }
    }
    deinit { close() }
    func close() { connection.cancel() }
    func write(_ bytes: [UInt8], until: LLFixtureDeadline) throws {
        let signal = LLFixtureSignal<Void>()
        connection.send(content:Data(bytes),completion:.contentProcessed { error in
            if error != nil { signal.finish(.failure(LLFixtureFailure.unavailable)) } else { signal.finish(.success(())) }
        })
        do { try signal.get(until) } catch { close(); throw LLFixtureFailure.unavailable }
    }
    func readExactly(_ count: Int, until: LLFixtureDeadline) throws -> [UInt8] {
        guard count >= 0, count <= 262_144 else { throw LLFixtureFailure.invalid }
        var result = [UInt8](); result.reserveCapacity(count)
        while result.count < count {
            if !buffered.isEmpty {
                let n = min(count-result.count,buffered.count)
                result += buffered.prefix(n); buffered.removeFirst(n); continue
            }
            guard !eof else { throw LLFixtureFailure.unavailable }
            let signal = LLFixtureSignal<([UInt8],Bool)>()
            connection.receive(minimumIncompleteLength:1,maximumLength:min(65_536,max(4096,count-result.count))) { data,_,complete,error in
                if error != nil { signal.finish(.failure(LLFixtureFailure.unavailable)) }
                else { signal.finish(.success((Array(data ?? Data()),complete))) }
            }
            do {
                let (bytes,end) = try signal.get(until); guard !bytes.isEmpty else { throw LLFixtureFailure.unavailable }
                buffered = bytes; eof = end
            } catch { close(); throw LLFixtureFailure.unavailable }
        }
        return result
    }
}

func llMacCommunityFixture(accountID: String, bearer: String, apiPort: UInt16, transportPort: UInt16, certificateDER: Data, sceneOnly: Bool = false) throws -> (LLFixtureAccountSession,LLFixtureTransport) {
    guard apiPort >= 1024, transportPort >= 1024, apiPort != transportPort else { throw LLFixtureFailure.invalid }
    let account = try LLFixtureAccountSession(accountID:accountID,bearer:bearer,apiPort:apiPort) { until in
        try LLFixtureMacTLSChannel(port:apiPort,certificateDER:certificateDER,until:until)
    }
    return (account,LLFixtureTransport(session:account,connect:{ until in
        try LLFixtureMacTLSChannel(port:transportPort,certificateDER:certificateDER,until:until)
    },sceneOnly:sceneOnly))
}
#endif
