// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <iostream>
using namespace llmp_native;
using namespace std::chrono;
int main(){
 const auto now=Clock::now();
 const HostStoryState active{100,0xffffffffu,true,now},inactive{100,1,false,now},retry{100,2,true,now};
 const HostStoryState foreign{200,1,false,now},stale{100,1,false,now-seconds(3)},future{100,1,false,now+milliseconds(1)};
 const HostMissionCandidate witness{100,0xffffffffu,9,2,now};
 const MissionResult live{100,0xffffffffu,0xffffffffu,2,2,{},false,9};
 auto receipt=live;receipt.terminal_only=true;
 MissionResult cache{};
 assert(!accept_relay_mission_result(cache,receipt,active,{},now)); // no active gate without witness
 assert(!accept_relay_mission_result(cache,live,active,{},now));
 assert(accept_relay_mission_result(cache,live,active,witness,now)&&!cache.terminal_only);
 assert(!accept_relay_mission_result(cache,live,active,witness,now+milliseconds(1)));
 assert(accept_relay_mission_result(cache,receipt,active,witness,now)&&cache.terminal_only);
 cache={}; // late join, no candidate ever observed
 assert(!accept_relay_mission_result(cache,receipt,foreign,{},now));
 assert(!accept_relay_mission_result(cache,receipt,stale,{},now));
 assert(!accept_relay_mission_result(cache,receipt,future,{},now));
 assert(!accept_relay_mission_result(cache,receipt,retry,{},now));
 assert(!accept_relay_mission_result(cache,live,inactive,{},now)); // no fresh unscoped result
 assert(accept_relay_mission_result(cache,receipt,inactive,{},now)&&cache.terminal_only&&cache.candidate_revision==9);
 assert(!accept_relay_mission_result(cache,live,inactive,witness,now+milliseconds(1))); // old visible packet cannot resurrect
 assert(accept_relay_mission_result(cache,receipt,inactive,{},now+milliseconds(1))&&cache.seen==now);
 auto bad=receipt;bad.seq=1;assert(!accept_relay_mission_result(cache,bad,inactive,{},now));
 auto legacy=receipt;legacy.candidate_revision=0;
 cache={};assert(accept_relay_mission_result(cache,legacy,inactive,{},now));
 legacy.terminal_only=false;
 assert(!accept_relay_mission_result(cache,legacy,inactive,{},now));
 assert(!accept_relay_mission_result(cache,legacy,retry,{},now));
 const HostMissionCandidate retryWitness{100,2,1,2,now};
 const MissionResult retryResult{100,2,1,2,1,{},false,1};
 assert(accept_relay_mission_result(cache,retryResult,retry,retryWitness,now)&&!cache.terminal_only&&cache.epoch==2);
 std::cout<<"INACTIVE STORY RESULT RECEIPT: late V2 without witness, strict active witness, wrong authority, replay and wrap PASS\n";
}
