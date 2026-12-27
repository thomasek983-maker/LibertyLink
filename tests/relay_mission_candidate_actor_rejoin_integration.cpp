// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){
 if(argc!=2)return 2;
 const unsigned port=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));
 auto now=Clock::now();
 HostStoryState authority{1,3,true,now};
 MissionActor a{17,42,ActorPed,uint8_t(ActorAlive|ActorVisual),1,100,{12,20,3,0}};
 MissionActorSnapshot state{1,3,1,{a},now};
 HostMissionCandidate known{};
 assert(mission_actor_candidate_matches(state,authority,known,now)); // legacy
 known.id=1;known.epoch=3;known.seq=1;known.candidate=2;known.seen=now;
 restrict_mission_actor_candidate(state,authority,known,now);
 assert(state.actors.empty()&&state.revision==1);
 MissionActorSnapshot old{1,3,1,{a},now};
 assert(!accept_mission_actors(state,old,authority,now));
 // Candidate 0 explicitly denies all previously captured actors.
 known.candidate=0;old.revision=2;
 assert(accept_mission_actors(state,old,authority,now));
 restrict_mission_actor_candidate(state,authority,known,now);
 assert(state.actors.empty()&&state.revision==2);
 Client host,guest,late; Pose hp{10,10,5,0},gp{15,15,5,0};
 uint8_t candidate=1,actor_candidate=1;bool late_join=false,three_actors=false;
 auto until=[&](auto tick,auto check){auto end=Clock::now()+std::chrono::seconds(5);while(Clock::now()<end){auto t=Clock::now();tick(t);if(check(t))return true;std::this_thread::sleep_for(std::chrono::milliseconds(25));}return false;};
 auto guest_tick=[&](Client& c,auto t){c.tick(gp,t,"127.0.0.1",port);c.send_story_sample(false,t);c.send_mission_candidate(0,t);if(three_actors)c.send_verified_mission_actors({},0,t);else c.send_mission_actors({},t);};
 auto tick=[&](auto t){host.tick(hp,t,"127.0.0.1",port);host.send_story_sample(true,t);host.send_mission_candidate(candidate,t);auto actor=a;actor.candidate=actor_candidate;auto rows=std::vector<MissionActor>{actor};if(three_actors){auto second=actor,third=actor;++second.serial;++second.model;third.serial+=2;third.model+=2;rows.push_back(second);rows.push_back(third);host.send_verified_mission_actors(rows,actor_candidate,t);}else host.send_mission_actors(rows,t);guest_tick(guest,t);if(late_join)guest_tick(late,t);};
 assert(until(tick,[&](auto t){return guest.connected(t)&&guest.story(t).id==host.identity()&&guest.observed_host_mission(t)==1&&guest.mission_actors(t).actors.size()==1;}));
 const auto epoch=guest.story(Clock::now()).epoch;
 candidate=2; // deliberately continue publishing stale candidate 1 actors
 assert(until(tick,[&](auto t){return guest.observed_host_mission(t)==2&&guest.mission_actors(t).actors.empty();}));
 late_join=true;
 assert(until(tick,[&](auto t){return late.connected(t)&&late.story(t).id==host.identity()&&late.observed_host_mission(t)==2&&late.mission_actors(t).actors.empty();}));
 actor_candidate=2;
 assert(until(tick,[&](auto t){return guest.mission_actors(t).actors.size()==1&&guest.mission_actors(t).actors[0].candidate==2&&late.mission_actors(t).actors.size()==1&&late.mission_actors(t).actors[0].candidate==2;}));
 candidate=0; // explicit ambiguous transition, still same active epoch
 assert(until(tick,[&](auto t){return guest.observed_host_mission(t)==0&&late.observed_host_mission(t)==0&&guest.mission_actors(t).actors.empty()&&late.mission_actors(t).actors.empty();}));
 candidate=actor_candidate=1;
 assert(until(tick,[&](auto t){return guest.observed_host_mission(t)==1&&guest.mission_actors(t).actors.size()==1&&guest.mission_actors(t).actors[0].candidate==1&&late.mission_actors(t).actors.size()==1&&late.mission_actors(t).actors[0].candidate==1;}));
 assert(guest.story(Clock::now()).epoch==epoch&&guest.story(Clock::now()).active);
 // Upgrade the final segment to age-verified LLS8; the legacy transition
 // checks above intentionally use candidate_revision=0. A late guest now
 // receives three verified objective records in this same mission, and two
 // failed native allocations must not starve the third.
 three_actors=true;assert(until(tick,[&](auto){return late.verified_mission_actors(Clock::now()).actors.size()==3;}));
 const auto frame=Clock::now();const auto live=late.verified_mission_actors(frame);const auto active_scope=late.observed_mission_scope(frame);
 assert(live.id==host.identity()&&live.epoch==epoch&&live.age_stamped&&live.candidate_revision&&live.actors.size()==3);
 assert(active_scope.id==live.id&&active_scope.epoch==live.epoch&&active_scope.seq==live.candidate_revision&&active_scope.candidate==actor_candidate);
 assert(live.actors[0].serial==17&&live.actors[1].serial==18&&live.actors[2].serial==19);
 MissionActorReplicas replicas;std::vector<uint32_t> attempts,models,moved;using namespace std::chrono_literals;
 auto create=[&](const MissionActor& v,bool& pending){attempts.push_back(v.serial);pending=v.serial==17;return v.serial==19?uint32_t(1919):0u;};
 auto usable=[](uint8_t,uint32_t h,uint32_t m){return h==1919&&m==44;};
 auto move=[&](uint32_t h,const MissionActor&){moved.push_back(h);};
 auto release=[](uint8_t,uint32_t,uint32_t){};auto release_model=[&](uint32_t m){models.push_back(m);};
 auto visual=[&](auto when){replicas.tick(true,live,gp,when,create,usable,move,release,release_model);};
 visual(frame);visual(frame+249ms);assert(attempts==std::vector<uint32_t>{17});
 visual(frame+250ms);assert((attempts==std::vector<uint32_t>{17,18}));
 visual(frame+500ms);assert((attempts==std::vector<uint32_t>{17,18,19})&&replicas.uses_ped(1919)&&moved==std::vector<uint32_t>{1919});
 replicas.tick(false,live,gp,frame+600ms,create,usable,move,release,release_model);assert((models==std::vector<uint32_t>{44,42}));

 std::cout<<"Candidate transition, ambiguous state, stale actor denial, late join current snapshot and same-epoch recovery passed\n";
}
