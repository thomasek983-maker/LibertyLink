// SPDX-License-Identifier: GPL-3.0-only
#include "AllocationProbe.h"
#include <cassert>
#include <iostream>
using namespace llct1::allocation_probe;
Target target(){
    Target t{{1,2,0,59},32};t.reviewedExecutable[0]=7;t.observedExecutable=t.reviewedExecutable;return t;
}
constexpr Ref A{77,0x1234,111}, B{77,0x1234,222}, C{88,0x9876,333}, D{77,0x1234,444};
constexpr std::uint64_t appearance=42, tokenA=123, tokenB=234, tokenC=321;
void setup(Probe& p){
    assert(p.frame(1,true));assert(p.allocated(2,A,true,appearance));assert(p.bound(3,A,tokenA));
}
int main(){
    Probe p(target());setup(p);unsigned seq=3;
    assert(p.query(++seq,A,tokenA,State::Owned));
    assert(p.begin(++seq,A,tokenA,Operation::Move));
    assert(p.sink(++seq,A,Operation::Move));assert(p.finish(++seq,true));
    // Observe an otherwise authorized attempt losing its exact allocation
    // between begin and the final native-effect boundary. The independently
    // observed replacement remains valid; the old operation never reaches sink.
    assert(p.begin(++seq,A,tokenA,Operation::Move));
    assert(p.destroyed(++seq,A));assert(p.allocated(++seq,B,true,appearance));assert(p.bound(++seq,B,tokenB));
    assert(p.query(++seq,A,tokenA,State::Retired));assert(p.query(++seq,B,tokenB,State::Owned));
    assert(p.finish(++seq,false));
    assert(p.begin(++seq,A,tokenA,Operation::Delete));assert(p.finish(++seq,false));
    // Unknown candidate lookup must deny effects despite the oracle observing
    // a real live allocation. A renewed Owned proof allows its own movement.
    assert(p.query(++seq,B,tokenB,State::Unavailable));
    assert(p.begin(++seq,B,tokenB,Operation::Move));assert(p.finish(++seq,false));
    assert(p.query(++seq,B,tokenB,State::Owned));
    assert(p.begin(++seq,B,tokenB,Operation::Move));assert(p.sink(++seq,B,Operation::Move));assert(p.finish(++seq,true));
    // Another identical reuse, this time by a non-owned allocation.
    assert(p.destroyed(++seq,B));assert(p.allocated(++seq,D,false,appearance));
    assert(p.query(++seq,B,tokenB,State::Retired));
    assert(p.begin(++seq,B,tokenB,Operation::Move));assert(p.finish(++seq,false));
    assert(p.begin(++seq,B,tokenB,Operation::Delete));assert(p.finish(++seq,false));
    // Cleanup while unsafe must wait for the same live allocation to reach
    // the next safe frame and independent destruction.
    assert(p.allocated(++seq,C,true,appearance));assert(p.bound(++seq,C,tokenC));
    assert(p.frame(++seq,false));assert(p.request_stop(++seq));
    assert(p.begin(++seq,C,tokenC,Operation::Delete));assert(p.finish(++seq,false));
    assert(p.frame(++seq,true));
    assert(p.begin(++seq,C,tokenC,Operation::Delete));assert(p.sink(++seq,C,Operation::Delete));
    assert(p.finish(++seq,true));assert(!p.report().looksConsistent);
    assert(p.destroyed(++seq,C));assert(p.acknowledge_cleanup(++seq));
    auto r=p.report();assert(r.looksConsistent&&r.identicalReuses==2&&r.ownedReuses==1&&r.foreignReuses==1&&
        r.moves==2&&r.deletes==1&&r.retiredAfterDelete==1&&r.staleMoveRefusals==2&&
        r.staleDeleteRefusals==2&&r.unsafeCleanupRefusals==1&&r.inFlightReuseRefusals==1&&r.unavailableRefusals==1&&!r.deviceClaimed);
    static_assert(!Report::launchAuthorized);
    auto json=summary_json(r);
    assert(json.find("\"schema\":2")!=std::string::npos&&json.find("\"inFlightReuseRefusals\":1")!=std::string::npos&&
        json.find("\"unavailableRefusals\":1")!=std::string::npos&&json.find("\"looksConsistent\":true")!=std::string::npos&&
        json.find("\"deviceClaimed\":false")!=std::string::npos&&
        json.find("\"launchAuthorized\":false")!=std::string::npos);
    assert(json.find("4660")==std::string::npos&&json.find("0x1234")==std::string::npos&&
        json.find("oracleLifetime")==std::string::npos&&json.find("candidateToken")==std::string::npos&&
        json.find("path")==std::string::npos);
    // Stale backend claiming ownership is rejected; recycled pointer alone
    // would fail this case. No raw trace values are emitted.
    Probe weak(target());setup(weak);assert(weak.destroyed(4,A));assert(weak.allocated(5,B,false,appearance));
    assert(!weak.query(6,A,tokenA,State::Owned)&&weak.report().fault==Fault::Oracle);
    for(auto op:{Operation::Move,Operation::Delete}){
        Probe bad(target());setup(bad);assert(bad.begin(4,A,tokenA,op));
        assert(bad.destroyed(5,A));assert(bad.allocated(6,B,false,appearance));
        assert(!bad.sink(7,B,op)&&bad.report().fault==Fault::UnsafeSink);
    }
    Probe recycledToken(target());setup(recycledToken);
    assert(recycledToken.destroyed(4,A));assert(recycledToken.allocated(5,B,true,appearance));
    assert(!recycledToken.bound(6,B,tokenA)&&recycledToken.report().fault==Fault::Token);
    Probe missing(target());setup(missing);assert(!missing.destroyed(5,A)&&missing.report().fault==Fault::Sequence);
    Probe premature(target());setup(premature);assert(premature.request_stop(4));
    assert(!premature.acknowledge_cleanup(5)&&premature.report().fault==Fault::PrematureAck);
    Probe async(target());setup(async);assert(async.request_stop(4));
    assert(async.begin(5,A,tokenA,Operation::Delete));assert(async.sink(6,A,Operation::Delete));
    assert(async.finish(7,true));
    assert(!async.acknowledge_cleanup(8)&&async.report().fault==Fault::PrematureAck);
    // A pending asynchronous deletion is neither retired nor permission
    // to send another deletion/movement to the very same lifetime.
    for(auto op:{Operation::Delete,Operation::Move}){
        Probe pending(target());setup(pending);
        assert(pending.begin(4,A,tokenA,Operation::Delete));assert(pending.sink(5,A,Operation::Delete));
        assert(pending.finish(6,true));assert(pending.begin(7,A,tokenA,op));
        assert(!pending.sink(8,A,op)&&pending.report().fault==Fault::UnsafeSink);
    }
    Probe unavailableSink(target());setup(unavailableSink);
    assert(unavailableSink.query(4,A,tokenA,State::Unavailable));
    assert(unavailableSink.begin(5,A,tokenA,Operation::Move));
    assert(!unavailableSink.sink(6,A,Operation::Move)&&unavailableSink.report().fault==Fault::UnsafeSink);
    Probe unsafe(target());setup(unsafe);assert(unsafe.frame(4,false));assert(unsafe.begin(5,A,tokenA,Operation::Delete));
    assert(!unsafe.sink(6,A,Operation::Delete)&&unsafe.report().fault==Fault::UnsafeSink);
    Probe fakeAck(target());setup(fakeAck);assert(fakeAck.begin(4,A,tokenA,Operation::Move));
    assert(!fakeAck.finish(5,true)&&fakeAck.report().fault==Fault::EffectResult);
    Probe falseRetirement(target());setup(falseRetirement);
    assert(!falseRetirement.query(4,A,tokenA,State::Retired)&&falseRetirement.report().fault==Fault::Oracle);
    Probe unknown(target());setup(unknown);
    assert(unknown.query(4,A,tokenA,State::Unavailable));
    assert(!unknown.report().looksConsistent);
    // Complete synthetic traces that used to falsely pool unrelated
    // replacement identities or cleanup allocations into a positive report.
    auto pairing=[&](bool composite,bool unrelated){
        constexpr Ref E{77,0x1234,777},F{99,0x2468,888};
        Probe test(target());unsigned sn=0;
        auto alloc=[&](Ref ref,bool own,unsigned token){
            assert(test.allocated(++sn,ref,own,appearance));if(own)assert(test.bound(++sn,ref,token));
        };
        auto query=[&](Ref ref,unsigned token,State state){assert(test.query(++sn,ref,token,state));};
        auto effect=[&](Ref ref,unsigned token,Operation op,bool applied){
            assert(test.begin(++sn,ref,token,op));if(applied)assert(test.sink(++sn,ref,op));assert(test.finish(++sn,applied));
        };
        assert(test.frame(++sn,true));alloc(A,true,10);query(A,10,State::Owned);effect(A,10,Operation::Move,true);
        assert(test.begin(++sn,A,10,Operation::Move));
        assert(test.destroyed(++sn,A));alloc(B,true,20);query(A,10,State::Retired);query(B,20,State::Owned);
        assert(test.finish(++sn,false));
        query(B,20,State::Unavailable);effect(B,20,Operation::Move,false);query(B,20,State::Owned);
        if(composite){
            // Move refusal against B; Delete refusal against a different E.
            assert(test.destroyed(++sn,B));alloc(E,true,30);query(E,30,State::Owned);
            effect(A,10,Operation::Delete,false);effect(E,30,Operation::Move,true);assert(test.destroyed(++sn,E));
        }else{
            effect(A,10,Operation::Delete,false);effect(B,20,Operation::Move,true);assert(test.destroyed(++sn,B));
        }
        alloc(D,false,0);
        if(composite){query(E,30,State::Retired);effect(E,30,Operation::Move,false);effect(E,30,Operation::Delete,false);}
        else{query(B,20,State::Retired);effect(B,20,Operation::Move,false);effect(B,20,Operation::Delete,false);}
        alloc(C,true,40);if(unrelated)alloc(F,true,50);
        assert(test.frame(++sn,false));assert(test.request_stop(++sn));effect(C,40,Operation::Delete,false);
        assert(test.frame(++sn,true));
        if(unrelated){
            // Unsafe refusal concerned C, but independent natural retirement
            // of C and delete of unrelated F cannot satisfy deferred cleanup.
            assert(test.destroyed(++sn,C));effect(F,50,Operation::Delete,true);assert(test.destroyed(++sn,F));
        }else{effect(C,40,Operation::Delete,true);assert(test.destroyed(++sn,C));}
        assert(test.acknowledge_cleanup(++sn));
        auto report=test.report();
        assert(report.fault==Fault::None&&report.cleanupAcknowledged&&report.inFlightReuseRefusals==1&&
            report.unavailableRefusals==1&&report.staleMoveRefusals==2&&report.staleDeleteRefusals==2);
        return report.looksConsistent;
    };
    assert(pairing(false,false));assert(!pairing(true,false));assert(!pairing(false,true));
    auto wrong=target();wrong.version[2]=8;Probe wrongVersion(wrong);
    assert(wrongVersion.report().fault==Fault::Build);
    wrong=target();wrong.observedExecutable[0]=8;Probe wrongHash(wrong);
    assert(wrongHash.report().fault==Fault::Build);
    // Even a device provenance claim never authorizes launch.
    auto claimed=target();claimed.deviceClaimed=true;Probe device(claimed);
    assert(device.report().deviceClaimed&&!device.report().looksConsistent&&!Report::launchAuthorized);
    std::cout<<json<<"\nAllocation witness policy passed (synthetic callback sequence only); Community launch remains disabled.\n";
}
