// SPDX-License-Identifier: GPL-3.0-only
// Dedicated launcher worker fixture. Not called by SwiftUI or native game startup.
import Foundation

typealias LLFixtureDeadline = UInt64
func llFixtureNow() -> UInt64 { DispatchTime.now().uptimeNanoseconds }
private func llDeadline(_ ms: UInt64) -> UInt64 { llFixtureNow() + ms * 1_000_000 }
protocol LLFixtureChannel: AnyObject {
    func readExactly(_ count: Int, until: LLFixtureDeadline) throws -> [UInt8]
    func write(_ bytes: [UInt8], until: LLFixtureDeadline) throws
    func close()
}
// The sole native account session owns the credential, pin and API endpoint.
// The transport receives a ticket response only, never a bearer.
protocol LLFixtureSession: AnyObject {
    var current: Bool { get }
    func issue(challenge: String, previous: String?, until: LLFixtureDeadline) throws -> [UInt8]
}
private struct LLTimed<T> { let value: T; let at: UInt64
    func fresh(_ now: UInt64) -> Bool { now >= at && now-at <= 2_000_000_000 }
}
enum LLFixtureState { case new, connected, interrupted, closed }

final class LLFixtureTransport {
    private let session: LLFixtureSession
    private let connect: (LLFixtureDeadline) throws -> LLFixtureChannel
    private let clock: () -> UInt64
    private let gate = NSLock()
    private let socketLock = NSLock()
    private var socket: LLFixtureChannel?
    private var admission: LLFixtureAdmission?
    private var state: LLFixtureState = .new
    private var cancelled = false  // guarded by socketLock; permanent for this object
    private var sequence: UInt32 = 0
    private var lastPose: UInt64?
    private var lastDomain: UInt64? // deliberately retained across R
    let sceneOnly: Bool
    private var sceneWatermark: LLFixtureScene?
    private var lastScene: UInt64?
    private var peerSamples = [LLFixturePeer: LLFixtureSample]()
    private var peerHighWater = [LLFixturePeer: LLFixtureSample]()
    private var nativeClaimed = false
    private var properties: LLTimed<LLFixtureProperties>?
    private var catalog: LLTimed<LLFixtureCatalog>?
    private var routes: LLTimed<[LLFixtureRoute]>?
    private var activity: LLTimed<LLFixtureActivity>?

    init(session: LLFixtureSession, connect: @escaping (LLFixtureDeadline) throws -> LLFixtureChannel, clock: @escaping () -> UInt64 = llFixtureNow, sceneOnly: Bool = false) {
        self.session = session; self.connect = connect; self.clock = clock; self.sceneOnly = sceneOnly
    }
    deinit { cancel() }
    private func exclusive<T>(_ action: () throws -> T) throws -> T {
        guard gate.try() else { throw LLFixtureFailure.concurrent }; defer { gate.unlock() }
        return try action()
    }
    private var live: Bool { socketLock.lock(); defer { socketLock.unlock() }; return !cancelled }
    private func channel() -> LLFixtureChannel? { socketLock.lock(); defer { socketLock.unlock() }; return socket }
    private func install(_ new: LLFixtureChannel) throws {
        socketLock.lock(); defer { socketLock.unlock() }
        guard !cancelled else { new.close(); throw LLFixtureFailure.refused }; socket = new
    }
    private func dropSocket() {
        socketLock.lock(); let s = socket; socket = nil; socketLock.unlock(); s?.close()
    }
    // Called from account/logout coordinator even while worker I/O is outstanding.
    // Close the exact socket immediately; the worker then rejects its reply.
    func cancel() {
        socketLock.lock(); cancelled = true; let old = socket; socket = nil; socketLock.unlock(); old?.close()
        // Clear memory immediately if no operation is in flight; otherwise the
        // worker's validation/error path observes the cancellation.
        if gate.try() { terminal(); gate.unlock() }
    }
    private func clearViews() { properties = nil; catalog = nil; routes = nil; activity = nil }
    private func resetVisuals() { sequence = 0; lastPose = nil; peerSamples.removeAll(); peerHighWater.removeAll(); clearViews(); nativeClaimed = false }
    private func terminal() { dropSocket(); admission = nil; resetVisuals(); sceneWatermark = nil; lastScene = nil; state = .closed }
    private func interrupted() {
        dropSocket(); resetVisuals()
        if !live || !session.current { terminal() } else { state = admission == nil ? .closed : .interrupted }
    }
    private func requireIdentity() throws {
        guard live, session.current else { terminal(); throw LLFixtureFailure.refused }
    }
    private func requireConnected(_ key: LLFixturePeer? = nil) throws -> (LLFixtureChannel,LLFixtureAdmission) {
        try requireIdentity()
        guard state == .connected, let s = channel(), let a = admission else { throw LLFixtureFailure.unavailable }
        if let expected = key, expected != a.peer { throw LLFixtureFailure.stale }
        return (s,a)
    }
    func join() throws -> LLFixturePeer {
        try exclusive { try requireIdentity(); guard state == .new else { throw LLFixtureFailure.refused }; return try open(previous:nil) }
    }
    func reconnect() throws -> LLFixturePeer {
        try exclusive {
            try requireIdentity()
            guard (state == .connected || state == .interrupted), !nativeClaimed, let prior = admission else { throw LLFixtureFailure.unavailable }
            dropSocket(); resetVisuals(); return try open(previous:prior)
        }
    }
    private func open(previous: LLFixtureAdmission?) throws -> LLFixturePeer {
        let until = llDeadline(25_000)
        var admissionSent = false
        do {
            try requireIdentity()
            let s = try connect(until); try install(s)
            let greeting = try s.readExactly(47,until:until)
            guard greeting.count == 47, Array(greeting.prefix(4)) == Array("LCT1".utf8) else { throw LLFixtureFailure.invalid }
            let challenge = try llFixtureASCII(Array(greeting.dropFirst(4)))
            guard llFixtureOpaque(challenge) else { throw LLFixtureFailure.invalid }
            try requireIdentity()
            let bytes = try session.issue(challenge:challenge,previous:previous?.binding,until:until)
            let ticket = try llFixtureEntryTicket(bytes,challenge:challenge,previous:previous?.binding)
            try requireIdentity()
            let request = Array((previous == nil ? "j" : "r").utf8) + Array((previous?.binding ?? "").utf8) + Array(ticket.utf8)
            admissionSent = true // partial write or lost B is uncertain; never retry stale binding
            try s.write(request,until:until)
            let admit = try LLFixtureAdmission.parse(s.readExactly(68,until:until),previous:previous)
            try requireIdentity()
            guard channel() === s else { throw LLFixtureFailure.refused }
            admission = admit; resetVisuals(); lastScene = nil; state = .connected; return admit.peer
        } catch {
            if admissionSent || previous == nil { terminal() } else { interrupted() }
            throw LLFixtureFailure.uncertain
        }
    }
    func claimNative() throws -> LLFixturePeer {
        try exclusive {
            let (_,a) = try requireConnected()
            guard !nativeClaimed else { throw LLFixtureFailure.concurrent }; nativeClaimed = true; return a.peer
        }
    }
    // Ending a child channel interrupts this exact admission. No handing a live
    // channel to a different native process, no implicit new join.
    func releaseNative(_ key: LLFixturePeer) throws {
        try exclusive { guard admission?.peer == key, nativeClaimed else { throw LLFixtureFailure.stale }; interrupted() }
    }
    func quit() throws {
        try exclusive {
            defer { terminal() }
            let (s,_) = try requireConnected(); let until = llDeadline(2_000)
            try s.write([81],until:until)
            // Await the peer close (bounded). Do not cancel the channel before
            // the deliberate departure has a chance to reach the issuer.
            guard (try? s.readExactly(1,until:until)) == nil else { throw LLFixtureFailure.invalid }
        }
    }
    func pose(_ p: LLFixturePose, native key: LLFixturePeer? = nil) throws -> [LLFixtureSample] {
        try exclusive {
            let (s,a) = try requireConnected(key)
            guard nativeClaimed == (key != nil), sequence < UInt32.max else { throw LLFixtureFailure.refused }
            let now = clock()
            if let last = lastPose {
                guard now >= last, now-last <= 2_000_000_000 else { interrupted(); throw LLFixtureFailure.stale }
                guard now-last >= 110_000_000 else { throw LLFixtureFailure.concurrent }
            }
            let next = sequence + 1, until = llDeadline(5_000)
            do {
                try s.write([80] + llFixtureBE(UInt64(next),4) + p.wire,until:until)
                let header = try s.readExactly(2,until:until)
                guard header.count == 2, header[0] == 84, header[1] <= 3 else { throw LLFixtureFailure.invalid }
                let states = try llFixtureSnapshot(header + s.readExactly(Int(header[1])*40,until:until),selfPeer:a.peer)
                for sample in states {
                    if let old = peerHighWater[sample.peer] {
                        guard sample.sequence > old.sequence || (sample == old && peerSamples[sample.peer] != nil) else { throw LLFixtureFailure.stale }
                    } else { guard peerHighWater.count < 4096 else { throw LLFixtureFailure.invalid } }
                    peerHighWater[sample.peer] = sample
                }
                _ = try requireConnected(a.peer)
                // Accept exact repeated position+sequence (a remote peer may not
                // have sent another sample); reject rollback or changed replay.
                peerSamples = Dictionary(uniqueKeysWithValues:states.map { ($0.peer,$0) })
                sequence = next; lastPose = now; return states
            } catch { interrupted(); throw LLFixtureFailure.uncertain }
        }
    }
    private func allowed(_ c: LLFixtureCommand, now: UInt64) -> Bool {
        if c.op.propertyMutation {
            guard let p = properties, p.fresh(now), c.revision == p.value.revision, let id = c.id else { return false }
            switch c.op {
            case .claimApartment: return p.value.apartment == nil && catalog?.fresh(now) == true && catalog?.value.apartments.contains(where:{$0.id == id && $0.available}) == true
            case .claimGarage: return p.value.garage == nil && catalog?.fresh(now) == true && catalog?.value.garages.contains(where:{$0.id == id && $0.available}) == true
            case .releaseApartment: return p.value.apartment?.ownership == id
            case .releaseGarage: return p.value.garage?.ownership == id && p.value.vehicleCount == 0
            case .transferGarage:
                guard let garage = p.value.garage, garage.ownership == c.ownershipID, garage.id != id,
                      let catalog = catalog, catalog.fresh(now) else { return false }
                return catalog.value.garages.contains(where:{$0.id == id && $0.available && $0.capacity >= p.value.vehicleCount})
            default: return false
            }
        }
        if c.op == .start {
            guard let a = activity, a.fresh(now), let r = routes, r.fresh(now), let id = c.id, r.value.contains(where:{$0.id == id}) else { return false }
            if case .active = a.value { return false }; return true
        }
        if c.op == .abort {
            guard let a = activity, a.fresh(now) else { return false }
            if case .active = a.value { return true }; return false
        }
        return true
    }
    private func mutationMatches(_ c: LLFixtureCommand, _ old: LLFixtureProperties?, _ new: LLFixtureProperties) -> Bool {
        guard let p = old, let revision = c.revision, revision < llFixtureMaxRevision, new.revision == revision+1, p.vehicles == new.vehicles else { return false }
        switch c.op {
        case .claimApartment: return p.apartment == nil && new.apartment?.id == c.id && p.garage == new.garage
        case .claimGarage: return p.garage == nil && new.garage?.id == c.id && (new.garage?.capacity ?? 0) > 0 && p.apartment == new.apartment
        case .releaseApartment: return p.apartment?.ownership == c.id && new.apartment == nil && p.garage == new.garage
        case .releaseGarage: return p.garage?.ownership == c.id && new.garage == nil && p.apartment == new.apartment
        case .transferGarage:
            guard let prior = p.garage, let replacement = new.garage,
                  prior.ownership == c.ownershipID, prior.id != c.id,
                  replacement.id == c.id, replacement.ownership != prior.ownership,
                  replacement.available != false, replacement.capacity > 0, replacement.capacity >= p.vehicleCount else { return false }
            return p.apartment == new.apartment
        default: return false
        }
    }
    func domain(_ c: LLFixtureCommand, native key: LLFixturePeer? = nil) throws -> LLFixtureDomainReply {
        try exclusive {
            guard !sceneOnly else { throw LLFixtureFailure.refused }
            let (s,a) = try requireConnected(key)
            guard nativeClaimed == (key != nil) else { throw LLFixtureFailure.refused }
            let now = clock()
            guard let p = lastPose, now >= p, now-p <= 1_500_000_000 else { throw LLFixtureFailure.stale }
            if let d = lastDomain {
                guard now >= d, now-d >= 275_000_000 else { return LLFixtureDomainReply(status:.limited,value:nil) }
            }
            guard allowed(c,now:now) else { return LLFixtureDomainReply(status:.conflict,value:nil) }
            let old = properties?.value
            // On any mutation attempt, discard prerequisites before network I/O.
            // A lost reply might have committed; never retry, require fresh reads.
            if c.op.propertyMutation { properties = nil; catalog = nil }
            if c.op == .start || c.op == .abort { activity = nil; routes = nil }
            lastDomain = now
            let until = llDeadline(5_000)
            do {
                try s.write(c.frame,until:until)
                let header = try s.readExactly(7,until:until)
                var r = LLFixtureReader(header)
                guard try r.u8() == 100, let status = LLFixtureDomainStatus(rawValue:try r.u16()) else { throw LLFixtureFailure.invalid }
                let length = try Int(r.u32())
                guard r.done, length <= 262_144, (status == .ok) == (length > 0) else { throw LLFixtureFailure.invalid }
                let response = try LLFixtureDomainReply.parse(c.op,header:header,body:s.readExactly(length,until:until))
                _ = try requireConnected(a.peer)
                // A 503 can be an invalid/lost receipt after a committed move.
                // Do not treat it as permission to retry the old ownership.
                if c.op == .transferGarage && response.status == .disabled { throw LLFixtureFailure.uncertain }
                lastDomain = clock()
                if let v = response.value {
                    switch v {
                    case .properties(let p):
                        if c.op.propertyMutation { guard mutationMatches(c,old,p) else { throw LLFixtureFailure.invalid } }
                        if c.op == .properties, let prior = old { guard p.revision >= prior.revision else { throw LLFixtureFailure.stale } }
                        properties = LLTimed(value:p,at:now)
                    case .catalog(let c): catalog = LLTimed(value:c,at:now)
                    case .routes(let r): routes = LLTimed(value:r,at:now)
                    case .activity(let v):
                        if c.op == .start { guard case .active(let id,_,_,_,_) = v, id == c.id else { throw LLFixtureFailure.invalid } }
                        if c.op == .abort { if case .active = v { throw LLFixtureFailure.invalid } }
                        activity = LLTimed(value:v,at:now)
                    case .profile: break
                    }
                }
                return response
            } catch { interrupted(); throw LLFixtureFailure.uncertain }
        }
    }
    // The rendered fixture reads five views before showing a confirm screen.
    // Its display snapshot can outlive the strict 2s transport mutation gate,
    // especially on an Apple worker with paced exchanges. Re-read only the
    // prerequisites of that exact typed confirmation, compare with the view
    // that was originally delivered, then apply the unchanged strict gate.
    // No mutation retry, invented pose, broader authority, or resumed key.
    // Abort stays on the original gate (there is no immutable attempt ID in
    // this fixture wire to establish a later active-attempt confirmation).
    private enum RenderedWitness: Equatable {
        case property(LLFixtureProperties, LLFixtureCatalog?)
        case start(LLFixtureActivity, [LLFixtureRoute])
    }
    private func renderedWitness(_ command: LLFixtureCommand, key: LLFixturePeer) throws -> RenderedWitness? {
        try exclusive {
            _ = try requireConnected(key); guard nativeClaimed else { throw LLFixtureFailure.refused }
            if command.op.propertyMutation {
                guard let p = properties?.value, p.revision == command.revision else { return nil }
                switch command.op {
                case .claimApartment, .claimGarage, .transferGarage:
                    guard let c = catalog?.value else { return nil }
                    return .property(p,c)
                case .releaseApartment, .releaseGarage: return .property(p,nil)
                default: return nil
                }
            }
            if command.op == .start {
                guard let a = activity?.value, let r = routes?.value else { return nil }
                return .start(a,r)
            }
            return nil
        }
    }
    private func renderedConflict(_ command: LLFixtureCommand, key: LLFixturePeer) throws -> [UInt8] {
        try exclusive {
            _ = try requireConnected(key);guard nativeClaimed else { throw LLFixtureFailure.refused }
            return try LLFixtureDomainReply(status:.conflict,value:nil).cid2(command.op,peer:key)
        }
    }
    // Only the serial, explicitly disposable rendered child owner calls this.
    // The child's preceding P/T sample still must be fresh at every step;
    // never synthesize an update to extend the existing pose/lease guard.
    func nativeRenderedReply(_ command: LLFixtureCommand, key: LLFixturePeer,
                             wait: () -> Void = { Thread.sleep(forTimeInterval:0.30) }) throws -> [UInt8] {
        guard command.op.propertyMutation || command.op == .start else { return try nativeReply(command,key:key) }
        guard let old = try renderedWitness(command,key:key) else { return try renderedConflict(command,key:key) }
        let reads: [LLFixtureOpcode]
        switch old {
        case .property(_, let c): reads = c == nil ? [.properties] : [.properties,.catalog]
        case .start: reads = [.routes,.status]
        }
        for op in reads {
            wait() // dedicated fixture worker, not game/render thread
            let reply = try domain(LLFixtureCommand(op),native:key)
            guard reply.status == .ok else { return try renderedConflict(command,key:key) }
        }
        guard try renderedWitness(command,key:key) == old else { return try renderedConflict(command,key:key) }
        wait()
        return try nativeReply(command,key:key)
    }
    // Exact native generation check immediately before delivering typed response.
    // Called by dedicated worker, not a game frame.
    func nativeReply(_ command: LLFixtureCommand, key: LLFixturePeer) throws -> [UInt8] {
        let reply = try domain(command,native:key)
        return try exclusive { _ = try requireConnected(key); guard nativeClaimed else { throw LLFixtureFailure.refused }; return try reply.cid2(command.op,peer:key) }
    }
    func nativePose(_ pose: LLFixturePose, key: LLFixturePeer) throws -> [UInt8] {
        let samples = try self.pose(pose,native:key)
        return try exclusive {
            _ = try requireConnected(key); guard nativeClaimed else { throw LLFixtureFailure.refused }
            var out: [UInt8] = [84,UInt8(samples.count)]
            for row in samples { out += row.peer.wire + llFixtureBE(UInt64(row.sequence),4) + row.pose.wire }
            return out
        }
    }
    // Explicit isolated scene worker; caller paces W. Never wait for cadence
    // under the gate or accept a stale generation. No native effects.
    func nativeScene(key: LLFixturePeer) throws -> [UInt8] {
        try exclusive {
            let (s,a) = try requireConnected(key)
            guard sceneOnly, nativeClaimed, a.peer == key else { throw LLFixtureFailure.refused }
            let now = clock()
            if let last = lastScene {
                guard now >= last else { interrupted(); throw LLFixtureFailure.stale }
                guard now-last >= 1_000_000_000 else { throw LLFixtureFailure.concurrent }
            }
            do {
                let until = llDeadline(500)
                try s.write([87],until:until)
                let next = try LLFixtureScene.parse(s.readExactly(36,until:until),peer:key,previous:sceneWatermark)
                _ = try requireConnected(key)
                guard nativeClaimed else { throw LLFixtureFailure.refused }
                sceneWatermark = next; lastScene = clock()
                return next.wire(key)
            } catch { interrupted(); throw LLFixtureFailure.uncertain }
        }
    }
    func requireNative(_ key: LLFixturePeer) throws {
        try exclusive { _ = try requireConnected(key); guard nativeClaimed else { throw LLFixtureFailure.refused } }
    }
}

// A dedicated, already authenticated inherited fixture channel (not a pipe
// listener or actual game identity). The caller must establish parent/child
// identity. The native worker never sees a bearer, ticket, binding or JSON.
func llFixtureServeNative(transport: LLFixtureTransport, child: LLFixtureChannel, rendered: Bool = false) throws {
    guard !(rendered && transport.sceneOnly) else { throw LLFixtureFailure.refused }
    let key = try transport.claimNative()
    defer { child.close(); try? transport.releaseNative(key) }
    try child.write(Array((transport.sceneOnly ? "CWS2" : "CID2").utf8)+key.wire,until:llDeadline(2_000))
    while true {
        try transport.requireNative(key)
        let until = llDeadline(8_000), code = try child.readExactly(1,until:until)
        guard let op = code.first, code.count == 1 else { throw LLFixtureFailure.invalid }
        if op == 81 { try transport.quit(); return }
        let reply: [UInt8]
        if op == 80 {
            var r = LLFixtureReader(try child.readExactly(12,until:until))
            let pose = try LLFixturePose.read(&r); guard r.done else { throw LLFixtureFailure.invalid }
            reply = try transport.nativePose(pose,key:key)
        } else if op == 87 && transport.sceneOnly {
            reply = try transport.nativeScene(key:key)
        } else if op == 68 && !transport.sceneOnly {
            var r = LLFixtureReader(try child.readExactly(2,until:until))
            let size = try Int(r.u16()); guard (1...89).contains(size) else { throw LLFixtureFailure.invalid }
            let command = try LLFixtureCommand.parse(child.readExactly(size,until:until))
            reply = try rendered ? transport.nativeRenderedReply(command,key:key) : transport.nativeReply(command,key:key)
        } else { throw LLFixtureFailure.invalid }
        try transport.requireNative(key)
        try child.write(reply,until:llDeadline(2_000))
    }
}
