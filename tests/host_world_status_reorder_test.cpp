// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdio>
using namespace llmp_native;using namespace std::chrono_literals;
int main(){const auto now=Clock::now();HostStoryState host{2,7,false,now};HostWorldObservation current{};
 auto obs=[&](uint32_t request,uint32_t commit,bool age,bool present=true){HostWorldObservation o{};o.recipient=1;o.incarnation=9;o.host=2;o.epoch=7;o.request=request;o.committed=present?commit:0;o.observation=present;o.strict=true;o.flags=present?host_world_peds:0;o.vitality=age;o.age_verified=age&&present;o.age_ms=age&&present?100:0;return o;};
 auto take=[&](HostWorldObservation o,uint32_t request,Clock::time_point sent,Clock::time_point at){return accept_host_world_status(current,o,request,sent,host,1,9,at);};
 assert(take(obs(1,10,false),1,now,now+10ms));assert(current.commit_floor==10&&!current.age_verified);
 assert(!take(obs(1,9,true),1,now,now+20ms));assert(current.committed==10&&!current.age_verified);
 assert(take(obs(1,10,true),1,now,now+25ms));assert(current.age_verified&&current.age_ms==125&&current.seen==now+25ms);
 assert(!take(obs(1,10,false),1,now,now+30ms)&&current.seen==now+25ms&&current.age_verified);
 assert(!take(obs(1,10,true),1,now,now+40ms)&&current.seen==now+25ms);
 assert(take(obs(1,11,false),1,now,now+45ms)&&current.committed==11&&!current.age_verified);
 assert(!take(obs(1,10,true),1,now,now+50ms));assert(take(obs(1,11,true),1,now,now+55ms));
 assert(!take(obs(1,0,false,false),1,now,now+70ms)&&current.age_verified);
 auto stale=obs(2,11,true);stale.age_ms=590;assert(take(stale,2,now+100ms,now+120ms)&&!current.age_verified);
 assert(take(obs(3,0,false,false),3,now+200ms,now+220ms)&&!current.observation&&current.commit_floor==11);
 assert(!take(obs(3,11,true),3,now+200ms,now+230ms));assert(!take(obs(2,12,true),3,now+200ms,now+240ms));
 assert(take(obs(3,12,true),3,now+200ms,now+250ms)&&current.commit_floor==12&&current.age_verified);
 host.epoch=8;auto new_epoch=obs(4,1,true);new_epoch.epoch=8;assert(take(new_epoch,4,now+300ms,now+310ms)&&current.commit_floor==1);assert(!take(obs(4,13,true),4,now+300ms,now+320ms));
 std::puts("LLW2 age/status reordered same-request commits, no age extension, expiry watermark, nonce and epoch PASS");}
