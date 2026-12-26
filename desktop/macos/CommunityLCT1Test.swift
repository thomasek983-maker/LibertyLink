// Test-only adapter. Deliberately excluded from the shipped launcher build.
import Foundation
import Network
import Security

enum LCT1Failure: Error, Equatable { case timeout, transport, malformed, invalidState, admissionUncertain, denied }

private final class LCT1Gate<T>: @unchecked Sendable {
    private let lock = NSLock()
    private var continuation: CheckedContinuation<T, Error>?
    init(_ continuation: CheckedContinuation<T, Error>) { self.continuation = continuation }
    func resolve(_ result: Result<T, Error>) {
        lock.lock(); let c = continuation; continuation = nil; lock.unlock()
        c?.resume(with: result)
    }
}
private func lct1Timed<T>(_ seconds: TimeInterval, _ body: @escaping (LCT1Gate<T>) -> Void) async throws -> T {
    try await withCheckedThrowingContinuation { c in
        let gate = LCT1Gate(c)
        DispatchQueue.global().asyncAfter(deadline: .now() + seconds) { gate.resolve(.failure(LCT1Failure.timeout)) }
        body(gate)
    }
}

struct LCT1Sample: Equatable {
    let slot: UInt8
    let sequence: UInt32
    let x,y,z: Float
}

/// The exact CommunityAccount.requestCommunityEntry(challenge:previous:) signature.
/// Inject only a disposable authenticated Entry fixture. Never call this adapter from production UI.
typealias LCT1EntryCallback = (String, String?) async throws -> String

enum LCT1WireMode { case legacy, generation
#if COMMUNITY_DOMAIN_TEST
    case domain
#endif
}
struct LCT1PeerKey: Hashable {
    let epoch: Data
    let generation: UInt64
}
struct LCT1GenerationSample: Equatable {
    let peer: LCT1PeerKey
    let sequence: UInt32
    let x,y,z: Float
}
/// Complete validated visual snapshots only. No slot conversion or game entities.
struct LCT1GenerationMailbox {
    private var current = [LCT1PeerKey:LCT1GenerationSample]()
    private var history = [LCT1PeerKey:LCT1GenerationSample]()
    private var acceptedAt: UInt64 = 0
    mutating func clear() { current.removeAll(); acceptedAt=0 }
    mutating func publish(_ rows:[LCT1GenerationSample], own:LCT1PeerKey, now:UInt64) throws {
        guard rows.count<=3,own.epoch.count==16,own.epoch.contains(where:{$0 != 0}),own.generation>0 else { throw LCT1Failure.malformed }
        var next = [LCT1PeerKey:LCT1GenerationSample](), remembered=history
        for row in rows {
            guard row.peer.epoch==own.epoch,row.peer.generation>0,row.peer != own,row.sequence>0,
                  [row.x,row.y,row.z].allSatisfy({$0.isFinite && abs($0)<=100000}),next[row.peer]==nil else { throw LCT1Failure.malformed }
            // Same peer generation can repeat unchanged; conflicting equal sequence or regression is invalid.
            if let old=history[row.peer] {
                guard row.sequence>old.sequence || (row.sequence==old.sequence && row==old) else { throw LCT1Failure.malformed }
            }
            next[row.peer]=row; remembered[row.peer]=row
        }
        // Bounded history, fail closed instead of forgetting sequence provenance.
        guard remembered.count<=512 else { throw LCT1Failure.malformed }
        history=remembered; current=next; acceptedAt=now
    }
    func visible(now:UInt64)->[LCT1PeerKey:LCT1GenerationSample] {
        guard acceptedAt>0,now>=acceptedAt,now-acceptedAt<=500_000_000 else { return [:] }
        return current
    }
}

actor CommunityLCT1Test {
    private let mode: LCT1WireMode
    private var generationWire:Bool { mode != .legacy }
#if COMMUNITY_DOMAIN_TEST
    private var propertyRevision:UInt64?
    private var activityStatusRead=false
    private var lastDomainResponse:UInt64=0
    private func resetDomainViews(){propertyRevision=nil;activityStatusRead=false}
#endif
    private let port: NWEndpoint.Port
    private let testAnchor: SecCertificate
    private let entry: LCT1EntryCallback
    private var conn: NWConnection?
    private var binding: String?
    private var slot: UInt8?
    private var generationPeer: LCT1PeerKey?
    private var previousGenerationPeer: LCT1PeerKey?
    private var generationMailbox = LCT1GenerationMailbox()
    private var sequence: UInt32 = 0
    private var nextSample: UInt64 = 0
    private var busy = false
    private var terminal = false
    private var challenges = Set<String>()
    private var tickets = Set<String>()
    init(port: UInt16, testAnchorDER: Data, mode: LCT1WireMode = .legacy, entry: @escaping LCT1EntryCallback) throws {
        guard port > 0, let p = NWEndpoint.Port(rawValue: port),
              let cert = SecCertificateCreateWithData(nil, testAnchorDER as CFData) else { throw LCT1Failure.malformed }
        self.mode=mode; self.port = p; self.testAnchor = cert; self.entry = entry
    }
    private static func opaque(_ value: Data) throws -> String {
        guard value.count == 43, let s = String(data: value, encoding: .ascii),
              s.utf8.allSatisfy({ (65...90).contains($0) || (97...122).contains($0) || (48...57).contains($0) || $0 == 45 || $0 == 95 }),
              let bytes = Data(base64Encoded: s.replacingOccurrences(of: "-", with: "+").replacingOccurrences(of: "_", with: "/") + "="), bytes.count == 32,
              bytes.base64EncodedString().replacingOccurrences(of: "+", with: "-").replacingOccurrences(of: "/", with: "_").replacingOccurrences(of: "=", with: "") == s
        else { throw LCT1Failure.malformed }
        return s
    }
    private static func remaining(_ deadline: UInt64, cap: Double) throws -> Double {
        let now = DispatchTime.now().uptimeNanoseconds
        guard deadline > now else { throw LCT1Failure.timeout }
        return min(cap, Double(deadline - now) / 1e9)
    }
    private func closeSocket() { let old=conn; conn=nil; old?.stateUpdateHandler=nil; old?.cancel(); slot=nil; generationPeer=nil; generationMailbox.clear()
#if COMMUNITY_DOMAIN_TEST
        resetDomainViews()
#endif
    }
    private func generationTransportLost(_ c:NWConnection) {
        if generationWire, conn === c { closeSocket() }
    }
    private func connectTLS() async throws -> NWConnection {
        let tls = NWProtocolTLS.Options(), anchor = testAnchor
        sec_protocol_options_set_min_tls_protocol_version(tls.securityProtocolOptions, .TLSv13)
        sec_protocol_options_set_max_tls_protocol_version(tls.securityProtocolOptions, .TLSv13)
        sec_protocol_options_set_verify_block(tls.securityProtocolOptions, { _, wrapped, finish in
            let trust = sec_trust_copy_ref(wrapped).takeRetainedValue()
            let policy = SecPolicyCreateSSL(true, "127.0.0.1" as CFString)
            guard SecTrustSetPolicies(trust, policy) == errSecSuccess,
                  SecTrustSetAnchorCertificates(trust, [anchor] as CFArray) == errSecSuccess,
                  SecTrustSetAnchorCertificatesOnly(trust, true) == errSecSuccess,
                  SecTrustSetNetworkFetchAllowed(trust, false) == errSecSuccess else { finish(false); return }
            finish(SecTrustEvaluateWithError(trust, nil))
        }, DispatchQueue(label: "lct1.test.trust"))
        let c = NWConnection(host: .ipv4(IPv4Address("127.0.0.1")!), port: port,
                             using: NWParameters(tls: tls, tcp: NWProtocolTCP.Options()))
        conn = c
        try await lct1Timed(5) { (gate: LCT1Gate<Void>) in
            c.stateUpdateHandler = { state in
                switch state { case .ready: gate.resolve(.success(())); case .failed, .cancelled: gate.resolve(.failure(LCT1Failure.transport)); Task { await self.generationTransportLost(c) }; default: break }
            }
            c.start(queue: DispatchQueue(label: "lct1.test.socket"))
        }
        return c
    }
    private static func read(_ c: NWConnection, count: Int, deadline: UInt64, maxCount:Int=120) async throws -> Data {
        guard count > 0, count <= maxCount, maxCount<=262144 else { throw LCT1Failure.malformed }
        var out = Data()
        while out.count < count {
            let length = min(16384,count - out.count)
            let data: Data = try await lct1Timed(try remaining(deadline, cap: 20)) { gate in
                c.receive(minimumIncompleteLength: 1, maximumLength: length) { data, _, _, error in
                    guard error == nil, let data, !data.isEmpty, data.count <= length else { gate.resolve(.failure(LCT1Failure.transport)); return }
                    gate.resolve(.success(data))
                }
            }
            out.append(data)
        }
        return out
    }
    private static func send(_ c: NWConnection, _ data: Data, deadline: UInt64) async throws {
        try await lct1Timed(try remaining(deadline, cap: 2)) { (gate: LCT1Gate<Void>) in
            c.send(content: data, completion: .contentProcessed { error in
                gate.resolve(error == nil ? .success(()) : .failure(LCT1Failure.transport))
            })
        }
    }
    /// A failed admission that may have consumed a ticket is terminal. Do not retry R as J.
    func admit(reconnect: Bool = false) async throws -> UInt8 {
        guard mode == .legacy else { throw LCT1Failure.invalidState }
        try await admitWire(reconnect: reconnect)
        guard let slot else { throw LCT1Failure.invalidState };return slot
    }
    func admitGeneration(reconnect:Bool=false) async throws -> LCT1PeerKey {
        guard mode == .generation else { throw LCT1Failure.invalidState }
        try await admitWire(reconnect:reconnect)
        guard let generationPeer else { throw LCT1Failure.invalidState };return generationPeer
    }
    private func admitWire(reconnect: Bool) async throws {
        guard !busy, !terminal, reconnect == (binding != nil), conn == nil else { throw LCT1Failure.invalidState }
        busy = true; defer { busy = false }
        let prior = binding
        var sent = false
        do {
            let c = try await connectTLS()
            let deadline = DispatchTime.now().uptimeNanoseconds + 29_000_000_000
            let hello = try await Self.read(c, count: 47, deadline: deadline)
            guard hello.prefix(4) == Data("LCT1".utf8) else { throw LCT1Failure.malformed }
            let challenge = try Self.opaque(Data(hello.dropFirst(4)))
            guard challenges.count < 64, challenges.insert(challenge).inserted else { throw LCT1Failure.malformed }
            let callback = entry
            let ticket: String = try await lct1Timed(try Self.remaining(deadline, cap: 8)) { gate in
                Task {
                    do { gate.resolve(.success(try await callback(challenge, prior))) }
                    catch { gate.resolve(.failure(LCT1Failure.denied)) }
                }
            }
            _ = try Self.opaque(Data(ticket.utf8))
            guard tickets.insert(ticket).inserted else { throw LCT1Failure.malformed }
            var request = Data((generationWire ? (reconnect ? "r" : "j") : (reconnect ? "R" : "J")).utf8)
            if let prior { request.append(contentsOf: prior.utf8) }
            request.append(contentsOf: ticket.utf8)
            sent = true
            try await Self.send(c, request, deadline: deadline)
            let tag = [UInt8](try await Self.read(c,count:1,deadline:deadline))[0]
            if generationWire {
                guard tag == 66 else { throw LCT1Failure.malformed }
                let b=[UInt8](try await Self.read(c,count:67,deadline:deadline))
                let peer=try Self.peerKey(b,0), replacement=try Self.opaque(Data(b.dropFirst(24)))
                if let old=previousGenerationPeer {
                    guard reconnect,peer.epoch==old.epoch,peer.generation>old.generation else { throw LCT1Failure.malformed }
                } else { guard !reconnect else { throw LCT1Failure.malformed } }
                guard replacement != prior,conn === c,!terminal else { throw LCT1Failure.malformed }
                binding=replacement;generationPeer=peer;previousGenerationPeer=peer;generationMailbox.clear()
            } else {
                guard tag == 65 else { throw LCT1Failure.malformed }
                let b=[UInt8](try await Self.read(c,count:44,deadline:deadline))
                guard b[0]<4 else { throw LCT1Failure.malformed }
                let replacement=try Self.opaque(Data(b.dropFirst(1)))
                guard replacement != prior else { throw LCT1Failure.malformed }
                binding=replacement;slot=b[0]
            }
            sequence=0; nextSample=0
        } catch { closeSocket(); if sent { terminal = true; binding = nil; throw LCT1Failure.admissionUncertain }; throw error }
    }
    private static func position(_ x: Float) -> Bool { x.isFinite && abs(x) <= 100000 }
    private static func put(_ v: UInt32, _ data: inout Data) { data.append(contentsOf: [UInt8(truncatingIfNeeded: v >> 24), UInt8(truncatingIfNeeded: v >> 16), UInt8(truncatingIfNeeded: v >> 8), UInt8(truncatingIfNeeded: v)]) }
    private static func word(_ bytes: [UInt8], _ i: Int) -> UInt32 { (0..<4).reduce(0) { ($0 << 8) | UInt32(bytes[i+$1]) } }
    func sample(x: Float, y: Float, z: Float) async throws -> [LCT1Sample] {
        guard mode == .legacy,!busy, !terminal, let c = conn, let own = slot, sequence < UInt32.max,
              [x,y,z].allSatisfy(Self.position) else { throw LCT1Failure.invalidState }
        busy = true; defer { busy = false }
        let now = DispatchTime.now().uptimeNanoseconds
        if now < nextSample { try await Task.sleep(nanoseconds: nextSample - now) }
        do {
            let next = sequence + 1
            var p = Data([80]); Self.put(next, &p); for v in [x,y,z] { Self.put(v.bitPattern, &p) }
            let deadline = DispatchTime.now().uptimeNanoseconds + 20_000_000_000
            try await Self.send(c,p,deadline:deadline)
            let h = [UInt8](try await Self.read(c,count:2,deadline:deadline))
            guard h[0] == 83, h[1] <= 3 else { throw LCT1Failure.malformed }
            let bytes = h[1] == 0 ? [] : [UInt8](try await Self.read(c,count:Int(h[1])*17,deadline:deadline))
            var slots = Set<UInt8>(), result = [LCT1Sample]()
            for i in stride(from:0,to:bytes.count,by:17) {
                let peer = bytes[i], seq = Self.word(bytes,i+1)
                let x = Float(bitPattern:Self.word(bytes,i+5)), y = Float(bitPattern:Self.word(bytes,i+9)), z = Float(bitPattern:Self.word(bytes,i+13))
                guard peer < 4, peer != own, slots.insert(peer).inserted, seq > 0, [x,y,z].allSatisfy(Self.position) else { throw LCT1Failure.malformed }
                result.append(LCT1Sample(slot:peer,sequence:seq,x:x,y:y,z:z))
            }
            sequence = next; nextSample = DispatchTime.now().uptimeNanoseconds + 100_000_000
            return result
        } catch { closeSocket(); throw error }
    }
    private static func peerKey(_ b:[UInt8],_ i:Int) throws -> LCT1PeerKey {
        guard i>=0,b.count-i>=24 else { throw LCT1Failure.malformed }
        let epoch=Data(b[i..<i+16]),generation=(0..<8).reduce(UInt64(0)){($0<<8)|UInt64(b[i+16+$1])}
        guard epoch.contains(where:{$0 != 0}),generation>0 else { throw LCT1Failure.malformed }
        return LCT1PeerKey(epoch:epoch,generation:generation)
    }
    func generationAdmission()->LCT1PeerKey? { mode == .generation ? generationPeer : nil }
    func generationSnapshot()->[LCT1PeerKey:LCT1GenerationSample] { generationMailbox.visible(now:DispatchTime.now().uptimeNanoseconds) }
    func sampleGeneration(x:Float,y:Float,z:Float) async throws -> [LCT1GenerationSample] {
        guard mode == .generation,!busy,!terminal,let c=conn,let own=generationPeer,sequence<UInt32.max,[x,y,z].allSatisfy(Self.position) else { throw LCT1Failure.invalidState }
        busy=true;defer{busy=false}
        do {
            let now=DispatchTime.now().uptimeNanoseconds
            if now<nextSample {try await Task.sleep(nanoseconds:nextSample-now)}
            guard conn === c,!terminal,generationPeer==own else {throw LCT1Failure.transport}
            let next=sequence+1;var p=Data([80]);Self.put(next,&p);for v in [x,y,z]{Self.put(v.bitPattern,&p)}
            let deadline=DispatchTime.now().uptimeNanoseconds+20_000_000_000
            try await Self.send(c,p,deadline:deadline)
            let h=[UInt8](try await Self.read(c,count:2,deadline:deadline))
            guard h[0]==84,h[1]<=3 else {throw LCT1Failure.malformed}
            let bytes=h[1]==0 ? [] : [UInt8](try await Self.read(c,count:Int(h[1])*40,deadline:deadline))
            var rows=[LCT1GenerationSample]()
            for i in stride(from:0,to:bytes.count,by:40) {
                rows.append(LCT1GenerationSample(peer:try Self.peerKey(bytes,i),sequence:Self.word(bytes,i+24),x:Float(bitPattern:Self.word(bytes,i+28)),y:Float(bitPattern:Self.word(bytes,i+32)),z:Float(bitPattern:Self.word(bytes,i+36))))
            }
            guard conn === c,!terminal,generationPeer==own else {throw LCT1Failure.transport}
            try generationMailbox.publish(rows,own:own,now:DispatchTime.now().uptimeNanoseconds)
            sequence=next;nextSample=DispatchTime.now().uptimeNanoseconds+100_000_000
            return rows
        } catch {
            closeSocket()
            if error as? LCT1Failure == .malformed { terminal=true;binding=nil }
            throw error
        }
    }
#if COMMUNITY_DOMAIN_TEST
    /// Separate immutable domain-only admission. No public generation key/native IPC/P/T access.
    func admitDomain(reconnect:Bool=false) async throws {
        guard mode == .domain else{throw LCT1Failure.invalidState}
        try await admitWire(reconnect:reconnect);resetDomainViews()
        guard generationPeer != nil else{throw LCT1Failure.invalidState}
    }
    func domain(_ command:DomainCommand) async throws -> DomainResult {
        guard mode == .domain,!busy,!terminal,let c=conn,let own=generationPeer else{throw LCT1Failure.invalidState}
        let body=try command.request()
        if let (expected,_)=command.propertyMutation,propertyRevision != expected {throw DomainFailure.refreshRequired}
        if command.activityMutation && !activityStatusRead {throw DomainFailure.refreshRequired}
        busy=true;defer{busy=false}
        var attempted=false
        do {
            let now=DispatchTime.now().uptimeNanoseconds
            if lastDomainResponse>0,now<lastDomainResponse+275_000_000 {try await Task.sleep(nanoseconds:lastDomainResponse+275_000_000-now)}
            guard conn === c,!terminal,generationPeer==own else{throw LCT1Failure.transport}
            if command.opcode==1||command.propertyMutation != nil{propertyRevision=nil}
            if command.opcode==8||command.activityMutation{activityStatusRead=false}
            var frame=Data([68,UInt8(body.count>>8),UInt8(body.count&255)]);frame.append(body)
            let deadline=DispatchTime.now().uptimeNanoseconds+8_000_000_000
            attempted=true;try await Self.send(c,frame,deadline:deadline)
            let h=[UInt8](try await Self.read(c,count:7,deadline:deadline))
            guard h[0]==100,let status=DomainStatus(rawValue:(UInt16(h[1])<<8)|UInt16(h[2])) else{throw DomainFailure.malformed}
            let length=Int(Self.word(h,3))
            guard length<=DomainCodec.maxResponse,(status == .ok ? length>0:length==0) else{throw DomainFailure.malformed}
            let value:DomainValue?
            if length>0{let raw=try await Self.read(c,count:length,deadline:deadline,maxCount:DomainCodec.maxResponse);value=try DomainCodec.parse(raw,command:command)}else{value=nil}
            guard conn === c,!terminal,generationPeer==own else{throw LCT1Failure.transport}
            lastDomainResponse=DispatchTime.now().uptimeNanoseconds
            if case let .properties(p)?=value{propertyRevision=p.revision}
            if case .activityStatus?=value{activityStatusRead=true}
            return DomainResult(status:status,value:value)
        }catch{
            lastDomainResponse=DispatchTime.now().uptimeNanoseconds;resetDomainViews();closeSocket()
            // After a possibly committed mutation return uncertainty and require explicit reconnect + fresh read.
            // No replay or automatic retry; malformed read-only frames terminate this actor.
            if attempted && command.mutates {throw DomainFailure.uncertainMutation}
            if error as? DomainFailure == .malformed {terminal=true;binding=nil}
            throw error
        }
    }
#endif
    /// Test-only network interruption; retain last verified binding in memory for explicit R.
    func disconnectForReconnect() throws { guard !busy, !terminal, binding != nil else { throw LCT1Failure.invalidState }; closeSocket() }
    /// Terminal IPC loss, including already broken LCT1. No reconnect after child failure.
    func terminateForPipeFailure() async {
        guard !busy else { closeSocket(); terminal = true; binding = nil; return }
        if conn != nil { try? await quit() }
        terminal = true; binding = nil; closeSocket()
    }
    func quit() async throws {
        guard !busy, let c = conn, !terminal else { throw LCT1Failure.invalidState }
        busy = true; terminal = true; binding = nil; defer { closeSocket(); busy = false }
        try await Self.send(c,Data([81]),deadline:DispatchTime.now().uptimeNanoseconds + 2_000_000_000)
    }
}
