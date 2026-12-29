// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
using namespace llmp_native;using namespace std::chrono_literals;
int main(){
 const auto t=Clock::time_point{}+10s;HostStoryState h{2,7,false,t};
 HostWorldPollWindow window;HostWorldObservation current{};
 auto obs=[&](uint32_t request,uint32_t commit,bool aged=true,bool present=true){
  HostWorldObservation o{};o.recipient=1;o.incarnation=9;o.host=h.id;o.epoch=h.epoch;o.request=request;o.committed=present?commit:0;o.observation=present;o.strict=true;o.flags=present?host_world_peds:0;o.vitality=aged;o.age_verified=aged&&present;o.age_ms=aged&&present?100:0;return o;};
 auto record=[&](uint32_t n,auto at){window.record(1,9,h,n,at);};
 auto take=[&](HostWorldObservation o,auto at){return window.accept(current,o,h,1,9,at);};
 record(1,t);record(2,t+250ms);
 assert(take(obs(1,10),t+350ms)&&current.age_verified&&current.age_ms==450&&current.seen==t+350ms);
 assert(!take(obs(1,10),t+355ms)&&current.seen==t+350ms);
 assert(take(obs(2,11,false),t+360ms)&&!current.age_verified);
 assert(!take(obs(1,12),t+365ms)&&current.committed==11);
 assert(take(obs(2,11),t+370ms)&&current.age_ms==220&&current.age_verified);
 assert(!take(obs(2,11),t+380ms)&&current.seen==t+370ms);
 // Ordinary same-request status cannot erase or rejuvenate age proof.
 assert(!take(obs(2,11,false),t+385ms)&&current.age_verified&&current.seen==t+370ms);
 // A current withdrawal retains commit floor and cannot be undone by stale request/commit.
 record(3,t+500ms);assert(take(obs(3,0,false,false),t+520ms)&&!current.observation&&current.commit_floor==11);
 assert(!take(obs(2,12),t+525ms));assert(!take(obs(3,11),t+530ms));
 // Source age plus whole local RTT, even when old receipt delivered after a new poll.
 record(4,t+750ms);auto old=obs(4,12);old.age_ms=350;
 assert(take(old,t+1000ms)&&!current.age_verified);
 record(5,t+1020ms);assert(!take(obs(5,13),t+1621ms)); // request itself expired
 assert(take(obs(5,13),t+1620ms)&&!current.age_verified);
 // Host identity/epoch/active-state and relay/client identities are exact.
 record(6,t+1700ms);auto previous=obs(6,14);h.epoch++;
 assert(!take(previous,t+1710ms));assert(!take(obs(6,1),t+1710ms)); // altered response not a new request
 record(7,t+1720ms);assert(take(obs(7,1),t+1730ms)&&current.commit_floor==1);
 h.id=3;assert(!take(obs(7,2),t+1740ms));record(8,t+1750ms);
 auto wrong=obs(8,2);wrong.incarnation=10;assert(!take(wrong,t+1760ms));
 wrong=obs(8,2);wrong.recipient=8;assert(!take(wrong,t+1760ms));
 h.active=true;assert(!take(obs(8,2),t+1760ms));h.active=false;
 assert(take(obs(8,2),t+1770ms));
 window.clear();assert(!take(obs(8,3),t+1780ms));
 // Wrapped request IDs use serial ordering and cannot accept old matching slots.
 current={};record(0xffffffffu,t+2s);record(0,t+2250ms);
 assert(take(obs(0xffffffffu,3),t+2350ms));
 assert(take(obs(0,4),t+2360ms));
 assert(!take(obs(0xffffffffu,5),t+2370ms));
 record(1,t+2500ms);record(5,t+3500ms);assert(!take(obs(1,5),t+3510ms));
 assert(take(obs(5,5),t+3520ms)&&current.age_ms==120);
 // Power-of-two bounded witnesses retain earliest response at maximum 75ms cadence.
 window.clear();current={};h.active=false;const auto quick=t+5s;
 for(uint32_t n=0;n<9;++n)record(100+n,quick+75ms*n);
 auto delayed=obs(100,50);delayed.age_ms=0;
 assert(take(delayed,quick+600ms)&&!current.age_verified);
 assert(!take(delayed,quick+601ms)); // duplicate or expired
 window.clear();current={};for(uint32_t n=0;n<8;++n)record(200+n,quick+1s+75ms*n);
 delayed=obs(200,51);delayed.age_ms=0;
 assert(take(delayed,quick+1s+550ms)&&current.age_verified&&current.age_ms==550);
 // A newer accepted request is still a floor: more witnesses never allow
 // an old response to undo the new authoritative observation.
 auto newer=obs(207,52);newer.age_ms=0;assert(take(newer,quick+1s+560ms));
 assert(!take(obs(201,53),quick+1s+565ms));
 window.clear();current={};for(uint32_t n=0;n<9;++n)record(0xfffffffcu+n,quick+2s+75ms*n);
 delayed=obs(0xfffffffcu,60);delayed.age_ms=0;
 assert(take(delayed,quick+2s+600ms)); // exact still retained across uint32 wrap
 assert(take(obs(4,61),quick+2s+601ms));assert(!take(obs(0xffffffffu,62),quick+2s+602ms));
 HostWorldPollCadence cadence;auto bound=obs(300,100);
 assert(cadence.due(bound,101));cadence.mark(bound,101);
 assert(!cadence.due(bound,101)&&!cadence.due(bound,100)&&!cadence.due(bound,99));
 assert(cadence.due(bound,102));cadence.mark(bound,102);
 assert(!cadence.due(bound,101)); // older bound cannot re-open early poll
 bound.epoch++;bound.committed=1;assert(cadence.due(bound,2));cadence.mark(bound,2);assert(!cadence.due(bound,2));
 bound.incarnation++;assert(cadence.due(bound,2));cadence.mark(bound,2);bound.host++;assert(cadence.due(bound,2));
 bound.observation=false;assert(!cadence.due(bound,2));bound.observation=true;bound.strict=false;assert(!cadence.due(bound,2));
 cadence.clear();bound.strict=true;bound.committed=0xfffffffeu;
 assert(cadence.due(bound,0xffffffffu));cadence.mark(bound,0xffffffffu);assert(cadence.due(bound,0));cadence.mark(bound,0);assert(!cadence.due(bound,0xffffffffu));
 std::puts("Host world request window: delayed/reordered/duplicate, exact scope and commit floor, original RTT, expiry and serial wrap PASS");
}
