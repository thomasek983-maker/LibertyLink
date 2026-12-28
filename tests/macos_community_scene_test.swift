// SPDX-License-Identifier: GPL-3.0-only
import Foundation
private func opaque(_ value: UInt8) -> String {
    Data(repeating:value,count:32).base64EncodedString().replacingOccurrences(of:"+",with:"-").replacingOccurrences(of:"/",with:"_").replacingOccurrences(of:"=",with:"")
}
private let epoch = Array(repeating:UInt8(7),count:16)
private final class Clock { var now:UInt64=10_000_000_000;func advance(_ ms:UInt64){now+=ms*1_000_000} }
private final class Account: LLFixtureSession {
    var current=true
    func issue(challenge:String,previous:String?,until:LLFixtureDeadline)throws->[UInt8]{
        Array(try JSONSerialization.data(withJSONObject:["version":1,"server":"official-community","context":"Community","mode":"Freeroam","challenge":challenge,"ticket":opaque(3),"previous":previous.map{$0 as Any} ?? NSNull(),"expiresInMs":30000]))
    }
}
private final class Channel: LLFixtureChannel {
    var input:[UInt8]; var writes=[[UInt8]]();var closed=false;var onRead:(()->Void)?
    init(_ key:LLFixturePeer,_ binding:UInt8){input=Array("LCT1".utf8)+Array(opaque(1).utf8)+[66]+key.wire+Array(opaque(binding).utf8)}
    func readExactly(_ count:Int,until:LLFixtureDeadline)throws->[UInt8]{
        onRead?();guard !closed,count>=0,count<=input.count else {throw LLFixtureFailure.unavailable}
        let result=Array(input.prefix(count));input.removeFirst(count);return result
    }
    func write(_ value:[UInt8],until:LLFixtureDeadline)throws{guard !closed else{throw LLFixtureFailure.unavailable};writes.append(value)}
    func close(){closed=true}
}
private func rejects(_ f:()throws->Void){do{try f();fatalError("invalid scene accepted")}catch{}}
private func check(_ b:Bool){if !b{fatalError("scene check")}}
private func wire(_ key:LLFixturePeer,_ tick:UInt64)->[UInt8]{
    [119]+key.wire+llFixtureBE(tick,8)+llFixtureBE((480+(tick/2)%1440)%1440,2)+[UInt8((tick/360)%3)]
}
@main struct SceneTest {
    static func main()throws{
        let a=try LLFixturePeer(epoch:epoch,generation:1),b=try LLFixturePeer(epoch:epoch,generation:2)
        let first=try LLFixtureScene.parse(wire(a,360),peer:a,previous:nil)
        check(first.tick==360&&first.minute==660&&first.weather==1)
        rejects{_ = try LLFixtureScene.parse(wire(b,361),peer:a,previous:first)}
        rejects{_ = try LLFixtureScene.parse(wire(a,359),peer:a,previous:first)}
        rejects{_ = try LLFixtureScene.parse(wire(a,UInt64.max),peer:a,previous:first)}
        var bad=wire(a,360);bad[35]=255
        rejects{_ = try LLFixtureScene.parse(bad,peer:a,previous:first)}
        rejects{_ = try LLFixtureScene.parse(Array(wire(a,360).dropLast()),peer:a,previous:first)}
        let ordinary=Channel(a,4)
        let legacy=LLFixtureTransport(session:Account(),connect:{_ in ordinary})
        _ = try legacy.join();let l=try legacy.claimNative()
        rejects{_ = try legacy.nativeScene(key:l)};check(ordinary.writes.count==1)
        let clock=Clock(),account=Account(),ch=Channel(a,5),next=Channel(b,6)
        var channels=[ch,next]
        let t=LLFixtureTransport(session:account,connect:{_ in channels.removeFirst()},clock:{clock.now},sceneOnly:true)
        _ = try t.join();let k=try t.claimNative()
        rejects{_ = try t.nativeScene(key:b)}
        rejects{_ = try t.domain(LLFixtureCommand(.properties),native:k)}
        ch.input+=wire(a,360);check(try t.nativeScene(key:k)==wire(a,360))
        rejects{_ = try t.nativeScene(key:k)};check(ch.writes.count==2)
        clock.advance(1050);ch.input+=wire(a,361);check(try t.nativeScene(key:k)==wire(a,361))
        try t.releaseNative(k);check(ch.closed);check(try t.reconnect()==b)
        let kb=try t.claimNative()
        next.input+=wire(b,360);rejects{_ = try t.nativeScene(key:kb)};check(next.closed)
        let revoked=Channel(a,7),account2=Account()
        let t2=LLFixtureTransport(session:account2,connect:{_ in revoked},sceneOnly:true)
        _ = try t2.join();let k2=try t2.claimNative();revoked.input+=wire(a,100)
        revoked.onRead={account2.current=false};rejects{_ = try t2.nativeScene(key:k2)};check(revoked.closed)
        print("PASS Swift scene codec, exact generation, no domain fallback, pacing, reconnect watermark and logout refusal")
    }
}
