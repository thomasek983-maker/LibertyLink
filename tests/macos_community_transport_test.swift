// SPDX-License-Identifier: GPL-3.0-only
import Foundation

private func require(_ b: Bool, _ reason: String = "check") { if !b { fatalError(reason) } }
private func fails(_ f: () throws -> Void) { do { try f() } catch { return }; fatalError("accepted malformed/stale input") }
private func opaque(_ n: UInt8) -> String {
    Data(repeating:n,count:32).base64EncodedString().replacingOccurrences(of:"+",with:"-").replacingOccurrences(of:"/",with:"_").replacingOccurrences(of:"=",with:"")
}
private let epoch = Array(repeating:UInt8(1),count:16)
private let owner = String(repeating:"a",count:32)
private let challenge = opaque(1)
private func json(_ s: String) -> [UInt8] { Array(s.utf8) }
private func reply(_ s: String) -> [UInt8] { let b = json(s); return [100,0,200]+llFixtureBE(UInt64(b.count),4)+b }
private let empty = #"{"revision":0,"apartment":null,"garage":null,"vehicles":[],"nativeEffects":false}"#
private let owned = #"{"revision":1,"apartment":{"id":"unit-a","label":"secret label","ownershipId":"\#(owner)"},"garage":null,"vehicles":[],"nativeEffects":false}"#
private let catalog = #"{"apartments":[{"id":"unit-a","label":"Hidden label","available":true}],"garages":[],"vehicleModels":[]}"#
private final class Clock {
    var now:UInt64 = 10_000_000_000
    func tick(_ ms:UInt64 = 300) { now += ms*1_000_000 }
}
private final class Session: LLFixtureSession {
    var current = true; var entries = 0
    func issue(challenge: String,previous: String?,until: LLFixtureDeadline) throws -> [UInt8] {
        entries += 1
        return Array(try JSONSerialization.data(withJSONObject:["version":1,"server":"official-community","context":"Community","mode":"Freeroam","challenge":challenge,
            "ticket":opaque(9),"previous":previous.map {$0 as Any} ?? NSNull(),"expiresInMs":30000]))
    }
}
private final class Channel: LLFixtureChannel {
    var read = [UInt8](), writes = [[UInt8]](), closed = false
    var onRead: (() -> Void)?
    init(generation:UInt64,binding:String) {
        read = Array("LCT1".utf8); read += Array(challenge.utf8); read += [66]; read += epoch; read += llFixtureBE(generation,8); read += Array(binding.utf8)
    }
    func readExactly(_ n:Int,until:LLFixtureDeadline)throws->[UInt8] {
        onRead?()
        guard !closed, n>=0, n<=read.count else { throw LLFixtureFailure.unavailable }
        let b=Array(read.prefix(n));read.removeFirst(n);return b
    }
    func write(_ bytes:[UInt8],until:LLFixtureDeadline)throws {
        guard !closed else {throw LLFixtureFailure.unavailable}; writes.append(bytes)
    }
    func close(){closed=true}
}
@main struct TestLLMacFixture {
    static func main() throws {
        let a = try LLFixturePeer(epoch:epoch,generation:1), b = try LLFixturePeer(epoch:epoch,generation:0x100000001)
        let p = try LLFixturePose(x:1,y:2,z:3)
        require(try llFixtureSnapshot([84,1]+b.wire+[0,0,0,1]+p.wire,selfPeer:a).first?.peer == b)
        fails { _ = try llFixtureSnapshot([83,0],selfPeer:a) }
        fails { _ = try llFixtureSnapshot([84,1]+a.wire+[0,0,0,1]+p.wire,selfPeer:a) }
        let row = b.wire + [UInt8(0),0,0,1] + p.wire
        fails { _ = try llFixtureSnapshot([84,2]+row+row,selfPeer:a) }
        fails { _ = try LLFixturePose(x:.nan,y:0,z:0) }
        fails { _ = try LLFixtureAdmission.parse([65,0]+Array(opaque(2).utf8),previous:nil) }
        let first = try LLFixtureAdmission.parse([66]+a.wire+Array(opaque(2).utf8),previous:nil)
        fails { _ = try LLFixtureAdmission.parse([66]+a.wire+Array(opaque(3).utf8),previous:first) }
        require(try LLFixtureAdmission.parse([66]+b.wire+Array(opaque(3).utf8),previous:first).peer == b)
        let c = try LLFixtureCommand(.claimApartment,revision:0,id:"unit-a")
        require(try LLFixtureCommand.parse(Array(c.frame.dropFirst(3))) == c)
        fails { _ = try LLFixtureCommand.parse([12]) }
        fails { _ = try LLFixtureCommand.parse([1,0]) }
        fails { _ = try LLFixtureCommand(.claimApartment,revision:0,id:"../unit") }
        fails { _ = try LLFixtureCommand(.releaseApartment,revision:llFixtureMaxRevision+1,id:owner) }
        let transfer = try LLFixtureCommand(.transferGarage,revision:1,id:"garage-b",ownershipID:owner)
        require(try LLFixtureCommand.parse(Array(transfer.frame.dropFirst(3))) == transfer)
        let maxTarget=String(repeating:"g",count:48)
        let maximum=try LLFixtureCommand(.transferGarage,revision:llFixtureMaxRevision,id:maxTarget,ownershipID:owner)
        require(maximum.frame.count==92 && maximum.frame[2]==89 && maximum.frame[3]==12)
        require(try LLFixtureCommand.parse(Array(maximum.frame.dropFirst(3)))==maximum)
        fails{_ = try LLFixtureCommand(.transferGarage,revision:1,id:"garage-b")}
        fails{_ = try LLFixtureCommand(.transferGarage,revision:1,id:"../garage",ownershipID:owner)}
        fails{_ = try LLFixtureCommand(.claimGarage,revision:1,id:"garage-b",ownershipID:owner)}
        fails{_ = try LLFixtureCommand.parse([13])}
        let retired = #"{"revision":2,"apartment":null,"garage":{"id":"garage-a","label":"A","ownershipId":"\#(owner)","capacity":2},"vehicles":[{"vehicleId":"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb","model":{"id":"model-a","label":"Unavailable catalog entry","available":false},"status":"virtual-entitlement"}],"nativeEffects":false}"#
        let retiredValue=try llFixtureDomainValue(.properties,json(retired))
        if case let .properties(p)=retiredValue {
            require(p.vehicles.count==1 && p.vehicles[0].modelAvailable==false && p.vehicles[0].modelID=="model-a")
        }else{fatalError("retired inventory lost")}
        for flag in ["true","null","0",#""false""#] {
            fails { _ = try llFixtureDomainValue(.properties,json(retired.replacingOccurrences(of:#""available":false"#,with:#""available":"#+flag))) }
        }
        fails { _ = try llFixtureDomainValue(.properties,json(retired.replacingOccurrences(of:#""available":false"#,with:#""available":false,"admin":true"#))) }
        fails { _ = try llFixtureDomainValue(.catalog,json(#"{"apartments":[],"garages":[],"vehicleModels":[{"id":"model-a","label":"Unavailable","available":false}]}"#)) }
        let result = try llFixtureDomainValue(.properties,json(owned))
        let cid = try LLFixtureDomainReply(status:.ok,value:result).cid2(.properties,peer:b)
        require(cid.prefix(6).elementsEqual([100,1,0,200,0,51]))
        require(cid[6..<30].elementsEqual(b.wire) && !String(decoding:cid,as:UTF8.self).contains("secret label"))
        fails { _ = try llFixtureDomainValue(.properties,json(empty.replacingOccurrences(of:#""revision":0"#,with:#""revision":0,"revision":1"#))) }
        fails { _ = try llFixtureDomainValue(.properties,json(empty.replacingOccurrences(of:#""revision":0"#,with:#""revision":0,"\u0072evision":1"#))) }
        fails { _ = try llFixtureDomainValue(.properties,json(empty.replacingOccurrences(of:"false",with:"true"))) }
        fails { _ = try llFixtureDomainValue(.properties,json(empty.replacingOccurrences(of:#""revision":0"#,with:#""revision":0,"accountId":"hidden""#))) }
        fails { _ = try llFixtureDomainValue(.properties,json(empty+"{}")) }
        fails { _ = try llFixtureDomainValue(.properties,json(empty.replacingOccurrences(of:#""revision":0"#,with:#""revision":1e1"#))) }
        fails { _ = try LLFixtureDomainReply.parse(.properties,header:[100,1,147,0,0,0,1],body:[123]) }
        let route = #"[{"id":"test-taxi","kind":"Taxi","radiusM":5,"timeLimitMs":30000,"points":25,"checkpoints":[[23.25,2,3],[4,5,6]]}]"#
        let typedRoute = try llFixtureDomainValue(.routes,json(route))
        let routeFrame = try LLFixtureDomainReply(status:.ok,value:typedRoute).cid2(.routes,peer:b)
        require(!String(decoding:routeFrame,as:UTF8.self).contains("23.25") && routeFrame.count == 30+2+1+9+1+4+4+1)
        fails { _ = try llFixtureDomainValue(.routes,json(route.replacingOccurrences(of:"23.25",with:"1e999"))) }
        fails { _ = try llFixtureDomainValue(.routes,json(route.replacingOccurrences(of:#""radiusM":5"#,with:#""radiusM":5,"admin":true"#))) }
        let profile = try llFixtureDomainValue(.profile,json(#"{"points":0,"completions":0,"best":[]}"#))
        require(profile == .profile(LLFixtureProfile(descriptivePoints:0,completions:0,bestCount:0)))
        let clock = Clock(), session = Session()
        let ch1 = Channel(generation:1,binding:opaque(2)), ch2 = Channel(generation:2,binding:opaque(3))
        var queue = [ch1,ch2]
        let t = LLFixtureTransport(session:session,connect:{_ in queue.removeFirst()},clock:{clock.now})
        require(try t.join() == a)
        require(ch1.writes.count == 1 && ch1.writes[0][0] == 106)
        ch1.read += [84,0]; require(try t.pose(p).isEmpty)
        let view = try LLFixtureCommand(.properties), cat = try LLFixtureCommand(.catalog)
        let refused = try t.domain(c); require(refused.status == .conflict && ch1.writes.count == 2)
        ch1.read += reply(empty); require(try t.domain(view).status == .ok)
        require(try t.domain(cat).status == .limited)
        clock.tick();ch1.read += [84,0];_ = try t.pose(p);ch1.read += reply(catalog);require(try t.domain(cat).status == .ok)
        clock.tick();ch1.read += [84,0];_ = try t.pose(p)
        // No d response: mutation may have committed. Must close, rotate and refresh.
        fails{_ = try t.domain(c)}
        require(ch1.closed)
        let new = try t.reconnect();require(new.generation == 2 && ch2.writes[0][0] == 114)
        clock.tick();ch2.read += [84,0];_ = try t.pose(p)
        require(try t.domain(c).status == .conflict && ch2.writes.count == 2)
        ch2.read += reply(owned);let restored = try t.domain(view)
        require(restored.value == result)
        // Native ownership and stale generation refusal; never give old worker a reply.
        let ownedKey = try t.claimNative();require(ownedKey == new)
        fails{_ = try t.nativePose(p,key:a)}
        fails{_ = try t.reconnect()}
        clock.tick();ch2.read += [84,0];_ = try t.nativePose(p,key:ownedKey)
        ch2.read += reply(owned)
        ch2.onRead = { session.current=false }
        fails{_ = try t.nativeReply(view,key:ownedKey)}
        require(ch2.closed)
        // Unknown B after sending J is irreversible, therefore no implicit fallback.
        let bad = Channel(generation:1,binding:opaque(2)); bad.read.removeLast(68)
        let noFallback = LLFixtureTransport(session:Session(),connect:{_ in bad})
        fails{_ = try noFallback.join()};fails{_ = try noFallback.reconnect()}; require(bad.writes.count == 1)
        // Concurrent/reentrant operations cannot steal a response or write another command.
        let replay = Channel(generation:1,binding:opaque(4)), replayClock=Clock()
        let replayTransport=LLFixtureTransport(session:Session(),connect:{_ in replay},clock:{replayClock.now})
        _ = try replayTransport.join()
        let row2=b.wire+llFixtureBE(2,4)+p.wire
        replay.read += [84,1]+row2; var checked=false
        replay.onRead = {
            do { _ = try replayTransport.domain(view); fatalError("concurrent operation allowed") }
            catch LLFixtureFailure.concurrent { checked=true }
            catch { fatalError("unexpected concurrent refusal") }
        }
        _ = try replayTransport.pose(p); require(checked); replay.onRead=nil
        replayClock.tick(); replay.read += [84,0]; _ = try replayTransport.pose(p)
        replayClock.tick(); replay.read += [84,1]+row2
        fails{_ = try replayTransport.pose(p)}; require(replay.closed)
        fails{_ = try LLFixtureDomainReply(status:.ok,value:result).cid2(.profile,peer:a)}
        // Exact garage relocation: old ownership and fresh suitable catalog,
        // lost receipt -> interrupted session, explicit R and refreshed ledger.
        let newOwner=String(repeating:"b",count:32), finalOwner=String(repeating:"d",count:32)
        let vehicleA=String(repeating:"c",count:32), vehicleB=String(repeating:"e",count:32)
        func garage(_ revision:UInt64,_ id:String,_ owner:String,_ vehicle:String=vehicleA)->String{
            #"{"revision":\#(revision),"apartment":null,"garage":{"id":"\#(id)","label":"G","ownershipId":"\#(owner)","capacity":2},"vehicles":[{"vehicleId":"\#(vehicle)","model":{"id":"m","label":"M"},"status":"virtual-entitlement"},{"vehicleId":"\#(vehicleB)","model":{"id":"m","label":"M"},"status":"virtual-entitlement"}],"nativeEffects":false}"#
        }
        func garages(_ current:String)->String{
            #"{"apartments":[],"garages":[{"id":"garage-a","label":"A","capacity":2,"available":\#(current != "garage-a")},{"id":"garage-b","label":"B","capacity":2,"available":\#(current != "garage-b")},{"id":"tiny","label":"T","capacity":1,"available":true}],"vehicleModels":[]}"#
        }
        let moveClock=Clock(), moveOld=Channel(generation:1,binding:opaque(5)), moveNew=Channel(generation:2,binding:opaque(6))
        var moveQueue=[moveOld,moveNew]
        let moving=LLFixtureTransport(session:Session(),connect:{_ in moveQueue.removeFirst()},clock:{moveClock.now})
        _ = try moving.join();moveOld.read += [84,0];_ = try moving.pose(p)
        moveOld.read += reply(garage(1,"garage-a",owner));require(try moving.domain(view).status == .ok)
        moveClock.tick();moveOld.read += [84,0];_ = try moving.pose(p)
        require(try moving.domain(transfer).status == .conflict)
        moveOld.read += reply(garages("garage-a"));require(try moving.domain(cat).status == .ok)
        moveClock.tick();moveOld.read += [84,0];_ = try moving.pose(p)
        let tiny=try LLFixtureCommand(.transferGarage,revision:1,id:"tiny",ownershipID:owner)
        require(try moving.domain(tiny).status == .conflict)
        let wrong=try LLFixtureCommand(.transferGarage,revision:1,id:"garage-b",ownershipID:newOwner)
        require(try moving.domain(wrong).status == .conflict)
        fails{_ = try moving.domain(transfer)};require(moveOld.closed)
        _ = try moving.reconnect();moveClock.tick();moveNew.read += [84,0];_ = try moving.pose(p)
        require(try moving.domain(transfer).status == .conflict)
        moveNew.read += reply(garage(2,"garage-b",newOwner))
        let resolved=try moving.domain(view);require(resolved.status == .ok)
        moveClock.tick();moveNew.read += [84,0];_ = try moving.pose(p)
        moveNew.read += reply(garages("garage-b"));require(try moving.domain(cat).status == .ok)
        moveClock.tick();moveNew.read += [84,0];_ = try moving.pose(p)
        let secondMove=try LLFixtureCommand(.transferGarage,revision:2,id:"garage-a",ownershipID:newOwner)
        moveNew.read += reply(garage(3,"garage-a",finalOwner))
        let secondReply=try moving.domain(secondMove);require(secondReply.status == .ok)
        let transferFrame=try secondReply.cid2(.transferGarage,peer:b)
        require(transferFrame[1]==12 && !String(decoding:transferFrame,as:UTF8.self).contains(vehicleA))

        // Same count with a different virtual vehicle ID is not a valid receipt.
        let receiptClock=Clock(),receiptChannel=Channel(generation:1,binding:opaque(7))
        let receiptTransport=LLFixtureTransport(session:Session(),connect:{_ in receiptChannel},clock:{receiptClock.now})
        _ = try receiptTransport.join();receiptChannel.read += [84,0];_ = try receiptTransport.pose(p)
        receiptChannel.read += reply(garage(1,"garage-a",owner));_ = try receiptTransport.domain(view)
        receiptClock.tick();receiptChannel.read += [84,0];_ = try receiptTransport.pose(p)
        receiptChannel.read += reply(garages("garage-a"));_ = try receiptTransport.domain(cat)
        receiptClock.tick();receiptChannel.read += [84,0];_ = try receiptTransport.pose(p)
        receiptChannel.read += reply(garage(2,"garage-b",newOwner,String(repeating:"f",count:32)))
        fails{_ = try receiptTransport.domain(transfer)};require(receiptChannel.closed)
        // A rendered confirmation can outlive the worker's strict 2s view
        // deadline because it reads five paced views. Keep that deadline;
        // prove read-only revalidation accepts only an unchanged exact intent.
        for change in 0...2 {
            let rc=Clock(), channel=Channel(generation:1,binding:opaque(8))
            let transport=LLFixtureTransport(session:Session(),connect:{_ in channel},clock:{rc.now})
            _ = try transport.join();let key=try transport.claimNative()
            channel.read += [84,0];_ = try transport.nativePose(p,key:key)
            channel.read += reply(empty);_ = try transport.nativeReply(view,key:key)
            rc.tick();channel.read += [84,0];_ = try transport.nativePose(p,key:key)
            channel.read += reply(catalog);_ = try transport.nativeReply(cat,key:key)
            rc.tick(1200);channel.read += [84,0];_ = try transport.nativePose(p,key:key)
            rc.tick(1100);channel.read += [84,0];_ = try transport.nativePose(p,key:key)
            let writesBefore=channel.writes.count
            channel.read += reply(change==1 ? owned : empty)
            let catalogUpdated=change==2 ? catalog.replacingOccurrences(of:#""available":true"#,with:#""available":false"#) : catalog
            channel.read += reply(catalogUpdated)
            if change==0 {channel.read += reply(owned)}
            let result=try transport.nativeRenderedReply(c,key:key,wait:{rc.tick()})
            let added=Array(channel.writes.dropFirst(writesBefore))
            require(added.count == (change==0 ? 3 : 2),"unexpected mutation/read count")
            require(added[0]==view.frame&&added[1]==cat.frame,"confirmation must first reread exact prerequisites")
            if change==0 {require(added[2]==c.frame&&Array(result.prefix(4))==[100,3,0,200],"unchanged confirmation should apply once")}
            else {require(Array(result.prefix(4))==[100,3,1,153],"changed revision or availability must conflict before write")}
        }
        print("PASS Swift strict B/T, CID2 schema/projection, garage transfer, mutation uncertainty, reconnect refresh, stale generation, replay, concurrency, logout and read-only rendered confirmation revalidation")
    }
}
