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
    Probe p(target());setup(p);
    assert(p.query(4,A,tokenA,State::Owned));
    assert(p.begin(5,A,tokenA,Operation::Move));
    assert(p.sink(6,A,Operation::Move));assert(p.finish(7,true));
    // Independent destruction and same raw handle, address, appearance reused
    // by another controlled allocation with a different exact token. The stale
    // allocation stays rejected while the new owned allocation can be moved.
    assert(p.destroyed(8,A));assert(p.allocated(9,B,true,appearance));assert(p.bound(10,B,tokenB));
    assert(p.query(11,A,tokenA,State::Retired));assert(p.query(12,B,tokenB,State::Owned));
    assert(p.begin(13,A,tokenA,Operation::Move));assert(p.finish(14,false));
    assert(p.begin(15,A,tokenA,Operation::Delete));assert(p.finish(16,false));
    assert(p.begin(17,B,tokenB,Operation::Move));assert(p.sink(18,B,Operation::Move));assert(p.finish(19,true));
    // Another identical reuse, this time by a non-owned allocation.
    assert(p.destroyed(20,B));assert(p.allocated(21,D,false,appearance));
    assert(p.query(22,B,tokenB,State::Retired));
    assert(p.begin(23,B,tokenB,Operation::Move));assert(p.finish(24,false));
    assert(p.begin(25,B,tokenB,Operation::Delete));assert(p.finish(26,false));
    // Cleanup while unsafe must wait until the next safe frame and independent
    // destruction, even when the delete callback reports success.
    assert(p.allocated(27,C,true,appearance));assert(p.bound(28,C,tokenC));
    assert(p.frame(29,false));assert(p.request_stop(30));
    assert(p.begin(31,C,tokenC,Operation::Delete));assert(p.finish(32,false));
    assert(p.frame(33,true));
    assert(p.begin(34,C,tokenC,Operation::Delete));assert(p.sink(35,C,Operation::Delete));
    assert(p.finish(36,true));assert(!p.report().looksConsistent);
    assert(p.destroyed(37,C));assert(p.acknowledge_cleanup(38));
    auto r=p.report();assert(r.looksConsistent&&r.identicalReuses==2&&r.ownedReuses==1&&r.foreignReuses==1&&
        r.moves==2&&r.deletes==1&&r.retiredAfterDelete==1&&r.staleMoveRefusals==2&&
        r.staleDeleteRefusals==2&&r.unsafeCleanupRefusals==1&&!r.deviceClaimed);
    static_assert(!Report::launchAuthorized);
    auto json=summary_json(r);
    assert(json.find("\"looksConsistent\":true")!=std::string::npos&&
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
    Probe unsafe(target());setup(unsafe);assert(unsafe.frame(4,false));assert(unsafe.begin(5,A,tokenA,Operation::Delete));
    assert(!unsafe.sink(6,A,Operation::Delete)&&unsafe.report().fault==Fault::UnsafeSink);
    Probe fakeAck(target());setup(fakeAck);assert(fakeAck.begin(4,A,tokenA,Operation::Move));
    assert(!fakeAck.finish(5,true)&&fakeAck.report().fault==Fault::EffectResult);
    Probe falseRetirement(target());setup(falseRetirement);
    assert(!falseRetirement.query(4,A,tokenA,State::Retired)&&falseRetirement.report().fault==Fault::Oracle);
    Probe unknown(target());setup(unknown);
    assert(unknown.query(4,A,tokenA,State::Unavailable));
    assert(!unknown.report().looksConsistent);
    auto wrong=target();wrong.version[2]=8;Probe wrongVersion(wrong);
    assert(wrongVersion.report().fault==Fault::Build);
    wrong=target();wrong.observedExecutable[0]=8;Probe wrongHash(wrong);
    assert(wrongHash.report().fault==Fault::Build);
    // Even a device provenance claim never authorizes launch.
    auto claimed=target();claimed.deviceClaimed=true;Probe device(claimed);
    assert(device.report().deviceClaimed&&!device.report().looksConsistent&&!Report::launchAuthorized);
    std::cout<<json<<"\nAllocation witness policy passed (synthetic callback sequence only); Community launch remains disabled.\n";
}
