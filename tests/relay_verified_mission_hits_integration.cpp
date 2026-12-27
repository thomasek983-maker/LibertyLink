// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){
 const auto t=Clock::now();MissionHit hit{2,1,3,7,17,20,1,t,5,9};auto wire=verified_mission_hit_packet("LLS9EVT1",hit);MissionHit decoded{};
 assert(parse_verified_mission_hit(wire.data(),wire.size(),"LLS9EVT1",decoded)&&same_mission_hit(hit,decoded));assert(verified_hit_poll_matches(decoded,9,t,t));assert(!verified_hit_poll_matches(decoded,8,t,t)&&!verified_hit_poll_matches(decoded,9,t,t+std::chrono::milliseconds(251)));
 wire[47]=0;assert(!parse_verified_mission_hit(wire.data(),wire.size(),"LLS9EVT1",decoded));wire[47]=9;wire[43]=0;assert(!parse_verified_mission_hit(wire.data(),wire.size(),"LLS9EVT1",decoded));
 unsigned calls=0;uint32_t health=100;auto read=[&](){return health;};auto apply=[&](uint8_t damage){++calls;health-=damage;};auto result=apply_observed_mission_hit(20,read,apply);assert(result.effect==MissionHitEffect::ObservedDecrease&&result.before==100&&result.after==80&&calls==1);
 auto unchanged=apply_observed_mission_hit(20,read,[&](uint8_t){++calls;});assert(unchanged.effect==MissionHitEffect::NoObservedDecrease&&calls==2);
 health=0xffffffffu;assert(apply_observed_mission_hit(20,read,apply).effect==MissionHitEffect::NoAttempt&&calls==2);health=100;
 auto failed=apply_observed_mission_hit(20,read,[&](uint8_t){++calls;health=0xffffffffu;});assert(failed.effect==MissionHitEffect::ReadbackUnavailable&&calls==3);
 Client local;local.observe_mission_participation(true,t);assert(local.mission_participation_fresh(t));local.observe_mission_participation(false,t+std::chrono::milliseconds(10));local.observe_mission_participation(true,t+std::chrono::milliseconds(20));assert(!local.mission_participation_fresh(t+std::chrono::milliseconds(20)));
 // The one deferred observation never mutates its in-flight packet or
 // renews its original age. A wrong actor/candidate/epoch cannot replace it.
 VerifiedHitBacklog backlog;MissionHit flight{2,1,3,7,17,20,1,t,5};MissionHit second=flight;second.damage=15;second.seen=t+std::chrono::milliseconds(10);
 backlog.last_dispatch=t;assert(backlog.offer(second,42,flight,42,second.seen));assert(backlog.waiting.seq==0&&backlog.waiting.damage==15&&flight.damage==20&&flight.seq==7);
 assert(!backlog.offer(second,42,flight,42,second.seen));assert(!backlog.take(t+std::chrono::milliseconds(249)).serial);auto later=backlog.take(t+std::chrono::milliseconds(250));assert(later.serial==17&&later.seq==0&&later.seen==second.seen&&later.damage==15&&!backlog.waiting.serial);
 for(int changing=0;changing<4;++changing){auto bad=second;if(changing==0)++bad.serial;if(changing==1)++bad.candidate_revision;if(changing==2)++bad.epoch;if(changing==3)++bad.host;assert(!backlog.offer(bad,42,flight,42,bad.seen));}
 assert(!backlog.offer(second,43,flight,42,second.seen));assert(backlog.offer(second,42,flight,42,second.seen));assert(backlog.fresh(second.seen+std::chrono::milliseconds(500)));assert(!backlog.fresh(second.seen+std::chrono::milliseconds(501)));assert(!backlog.take(second.seen+std::chrono::milliseconds(501)).serial);backlog.clear();assert(!backlog.waiting.serial);
 if(argc==1){std::cout<<"Pure verified hit wire/poll nonce/recovery/actual-readback classification PASS\n";return 0;}
 if(argc!=2)return 2;const unsigned port=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));if(!port||port==27890||port==27891||port>65535)return 2;
 Client host,guest;Pose hp{10,10,5,0},gp{15,15,5,0};MissionActor actor{17,42,ActorPed,uint8_t(ActorAlive|ActorVisual|ActorCombat),1,100,{16,16,5,0}};uint8_t candidate=1;bool host_ready=true,guest_ready=true;unsigned applied=0;uint32_t engine_health=100;
 auto world=[&](Client& c,Pose p,bool ready,auto now){WorldEntity e{};e.id=e.owner=c.identity();e.kind=WorldPlayer;e.op=WorldSpawn;e.model=100;e.health=100;e.state=ready?0:world_participation_unavailable;e.x=p.x;e.y=p.y;e.z=p.z;if(e.id)c.send_world({e},now);};
 auto until=[&](auto tick,auto check){auto deadline=Clock::now()+std::chrono::seconds(8);while(Clock::now()<deadline){auto now=Clock::now();tick(now);if(check(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(25));}return false;};
 auto tick=[&](auto now,bool poll){host.observe_mission_participation(host_ready,now);guest.observe_mission_participation(guest_ready,now);host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(true,now);host.send_mission_candidate(candidate,now);host.send_verified_mission_actors({actor},candidate,now);world(host,hp,host_ready,now);guest.tick(gp,now,"127.0.0.1",port);guest.send_story_sample(false,now);guest.send_mission_candidate(0,now);guest.send_verified_mission_actors({},0,now);world(guest,gp,guest_ready,now);
 guest_mission_gate().set_available(true);guest_mission_gate().set_launch_available(true);guest_mission_gate().frame(true,true,guest.connected(now),guest.identity(),guest.story(now));
 if(poll)host.pump_mission_hits(now,[&](const MissionHit& event){assert(event.candidate_revision&&event.poll_nonce&&event.serial==actor.serial&&event.damage==20);auto effect=apply_observed_mission_hit(event.damage,[&](){return engine_health;},[&](uint8_t damage){engine_health-=damage;});assert(effect.effect==MissionHitEffect::ObservedDecrease);++applied;},true);
 guest.pump_mission_hits(now,[](const MissionHit&){assert(false);},true);};
 auto spin=[&](int ms,bool poll){auto deadline=Clock::now()+std::chrono::milliseconds(ms);while(Clock::now()<deadline){tick(Clock::now(),poll);std::this_thread::sleep_for(std::chrono::milliseconds(25));}};
 assert(until([&](auto now){tick(now,true);},[&](auto now){return guest.verified_mission_actors(now).actors.size()==1&&host.verified_mission_actors(now).actors.size()==1&&host.world_entity(guest.identity())&&guest.world_entity(host.identity());}));
 assert(guest.queue_verified_mission_hit(actor,20,Clock::now()));assert(guest.queue_verified_mission_hit(actor,20,Clock::now()));assert(!guest.queue_verified_mission_hit(actor,20,Clock::now()));assert(until([&](auto now){tick(now,true);},[&](auto){return applied==2;}));spin(400,true);assert(applied==2&&engine_health==60);
 // Receive an accepted observation while not polling, then host loses control; relay and local cooldown retire it.
 assert(guest.queue_verified_mission_hit(actor,20,Clock::now()));assert(guest.queue_verified_mission_hit(actor,20,Clock::now()));spin(350,false);host_ready=false;spin(350,false);host_ready=true;spin(2200,true);assert(applied==2);
 // A new hit after recovery is allowed; old receipt/replay cannot add damage.
 assert(guest.queue_verified_mission_hit(actor,20,Clock::now()));assert(until([&](auto now){tick(now,true);},[&](auto){return applied==3;}));spin(400,true);assert(applied==3&&engine_health==40);
 // Candidate A-B-A while pending: old event must disappear despite same numeric candidate.
 assert(guest.queue_verified_mission_hit(actor,20,Clock::now()));assert(guest.queue_verified_mission_hit(actor,20,Clock::now()));spin(350,false);candidate=2;assert(until([&](auto now){tick(now,false);},[&](auto now){return guest.observed_host_mission(now)==2;}));candidate=1;assert(until([&](auto now){tick(now,true);},[&](auto now){return guest.verified_mission_actors(now).actors.size()==1;}));spin(400,true);assert(applied==3);
 guest_ready=false;spin(300,true);assert(!guest.queue_verified_mission_hit(actor,20,Clock::now()));guest_ready=true;spin(2200,true);assert(applied==3);
 // The observed actor serial changes while a pair is pending, before host
 // polls. Neither old hit can be credited to that newly observed actor.
 assert(guest.queue_verified_mission_hit(actor,20,Clock::now()));assert(guest.queue_verified_mission_hit(actor,20,Clock::now()));spin(100,false);++actor.serial;
 assert(until([&](auto now){tick(now,false);},[&](auto now){auto v=guest.verified_mission_actors(now);return v.actors.size()==1&&v.actors[0].serial==actor.serial;}));spin(600,true);assert(applied==3&&engine_health==40);
 // Leaving before either queued observation was sent must discard both;
 // reconnection creates a new peer identity and cannot revive either event.
 assert(guest.queue_verified_mission_hit(actor,20,Clock::now()));assert(guest.queue_verified_mission_hit(actor,20,Clock::now()));const auto old_guest=guest.identity();guest.disconnect();
 assert(until([&](auto now){tick(now,true);},[&](auto now){return guest.connected(now)&&guest.identity()!=old_guest&&guest.verified_mission_actors(now).actors.size()==1;}));spin(600,true);assert(applied==3&&engine_health==40);
 // The mission host may receive a guest's proven on-foot action while
 // seated in a real host-owned vehicle; the target remains the NPC only.
 hp.car=1;hp.owner=host.identity();hp.seat=0;spin(350,true);
 assert(guest.queue_verified_mission_hit(actor,20,Clock::now()));assert(until([&](auto now){tick(now,true);},[&](auto){return applied==4;}));spin(400,true);assert(applied==4&&engine_health==20);
 // Even a synthetic client that lies about readiness cannot be a seated
 // sender: the relay independently checks the current LLN3 guest pose.
 gp.car=1;gp.owner=guest.identity();gp.seat=0;spin(350,true);
 assert(guest.queue_verified_mission_hit(actor,20,Clock::now()));spin(600,true);assert(applied==4&&engine_health==20);
 std::cout<<"Actual verified C++/Go UDP hit authority, dedup, host/guest control loss and candidate A-B-A retirement PASS\n";
}
