// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <iostream>
using namespace llmp_native;
using namespace std::chrono;
int main(){
 const auto t=Clock::now();
 GuestMissionVisualGate gate;GuestMissionVisualStamp stamp{8,5,3,7,90,0};
 gate.frame(true,stamp,t);
 assert(!gate.allows(5,3,7,t,t));
 const auto t1=t+milliseconds(16);gate.frame(true,stamp,t1);
 assert(!gate.allows(5,3,7,t,t1)&&gate.allows(5,3,7,t1,t1));
 assert(!gate.allows(5,3,8,t1,t1)&&!gate.allows(6,3,7,t1,t1)&&!gate.allows(5,4,7,t1,t1));
 assert(!gate.allows(5,3,7,t1+milliseconds(1),t1));
 auto indoor=stamp;indoor.interior=91;gate.frame(true,indoor,t1+milliseconds(16));
 assert(!gate.allows(5,3,7,t1,t1+milliseconds(16)));
 gate.frame(true,indoor,t1+milliseconds(32));
 assert(!gate.allows(5,3,7,t1,t1+milliseconds(32))&&gate.allows(5,3,7,t1+milliseconds(32),t1+milliseconds(32)));
 // A stable nonzero local interior is supported, not compared to a foreign ID.
 gate.suspend();gate.frame(true,indoor,t1+milliseconds(48));
 assert(!gate.allows(5,3,7,t1+milliseconds(48),t1+milliseconds(48)));
 gate.frame(false,indoor,t1+milliseconds(64)); // fade/cutscene/control loss
 gate.frame(true,indoor,t1+milliseconds(80));assert(!gate.allows(5,3,7,t1+milliseconds(80),t1+milliseconds(80)));
 gate.frame(true,indoor,t1+milliseconds(96));assert(gate.allows(5,3,7,t1+milliseconds(96),t1+milliseconds(96)));
 gate.frame(true,indoor,t1+milliseconds(400));assert(!gate.allows(5,3,7,t1+milliseconds(400),t1+milliseconds(400))); // skipped frame
 gate.frame(true,indoor,t1+milliseconds(400));assert(!gate.allows(5,3,7,t1+milliseconds(400),t1+milliseconds(400))); // duplicate time
 gate.frame(true,indoor,t1+milliseconds(380));assert(!gate.allows(5,3,7,t1+milliseconds(380),t1+milliseconds(380))); // rollback cannot establish freshness
 auto changed=indoor;changed.candidate_revision=8;gate.frame(true,changed,t1+milliseconds(416));
 assert(!gate.allows(5,3,7,t1+milliseconds(416),t1+milliseconds(416)));
 gate.frame(true,changed,t1+milliseconds(432));assert(gate.allows(5,3,8,t1+milliseconds(432),t1+milliseconds(432)));
 auto unknown=changed;unknown.interior=0xffffffffu;gate.frame(true,unknown,t1+milliseconds(448));
 assert(!gate.allows(5,3,8,t1+milliseconds(448),t1+milliseconds(448)));
 auto newped=changed;newped.ped=91;gate.frame(true,newped,t1+milliseconds(464));
 assert(!gate.allows(5,3,8,t1+milliseconds(464),t1+milliseconds(464)));
 // Genuine route heartbeat revision, equal/delayed downlink cannot restamp.
 const HostStoryState authority{5,3,true,t};
 HostMissionRoute route{5,3,0xffffffffu,true,{10,20,3,0},t,true,2,7},cache{};
 assert(accept_mission_route(cache,route,authority,t));
 assert(!accept_mission_route(cache,route,authority,t+milliseconds(500))&&cache.seen==t);
 auto fresh=route;fresh.revision=1;assert(accept_mission_route(cache,fresh,authority,t+milliseconds(500)));
 assert(!accept_mission_route(cache,route,authority,t+milliseconds(600)));
 auto old=route;old.verified=false;old.candidate=0;old.candidate_revision=0;
 HostMissionRoute legacy{};assert(accept_mission_route(legacy,old,authority,t));assert(accept_mission_route(legacy,old,authority,t+milliseconds(500))&&legacy.seen!=t);
 assert(route_marker_snapshot(old).points.empty());
 // Actual type readback is stored independently of numeric handle; reused
 // marker with same coordinates but different type may never be moved/deleted.
 MissionCoordinateMarkers marks;uint32_t native_handle=30,type=9;Pose native_pose{};unsigned created=0,moved=0,removed=0;
 auto create=[&](Pose p){++created;native_pose=p;return MissionMarkerHandle{native_handle,type};};
 auto owned=[&](uint32_t h,Pose p,uint32_t expected_type){return h==native_handle&&type==expected_type&&near_coordinate(native_pose,p);};
 auto update=[&](uint32_t,Pose p){++moved;native_pose=p;};
 auto remove=[&](uint32_t){++removed;};
 auto r=route_marker_snapshot(cache);
 marks.tick(true,r,{},t+milliseconds(500),create,owned,update,remove);assert(created==1&&marks.owns_serial(1,owned));
 type=10;r.points.front().pose.x=12;r.seen=t+milliseconds(800);
 marks.tick(true,r,{},t+milliseconds(800),create,owned,update,remove);
 assert(created==1&&!marks.owns_serial(1,owned)&&!moved&&!removed);
 marks.tick(false,r,{},t+milliseconds(800),create,owned,update,remove);assert(!removed);
 // Candidate revision changes restart actor local scope, no old combat
 // inspect or stale snapshot can move/reactivate prior scoped replicas.
 MissionActor a{1,42,ActorPed,uint8_t(ActorAlive|ActorVisual|ActorCombat),2,100,{10,20,3,0}};
 MissionActorSnapshot actors{5,3,1,{a},t,7};MissionActorReplicas replicas;
 unsigned actor_create=0,actor_move=0,actor_release=0,inspect=0;
 Pose released_expected{};bool known=false;
 auto ac=[&](const MissionActor&,bool& pending){++actor_create;pending=true;return uint32_t(88);};
 auto au=[](uint8_t,uint32_t,uint32_t){return true;};
 auto am=[&](uint32_t,const MissionActor&){++actor_move;};
 auto ar=[&](uint8_t,uint32_t,uint32_t,Pose expected,bool expected_known){++actor_release;released_expected=expected;known=expected_known;};
 auto ml=[](uint32_t){};
 auto ai=[&](uint32_t,const MissionActor&,uint16_t&){++inspect;};
 replicas.tick(true,actors,a.pose,t,ac,au,am,ar,ml);assert(actor_create==1);replicas.inspect_combat(actors,ai);assert(inspect==1);
 auto newer=actors;newer.revision=2;newer.candidate_revision=8;newer.seen=t+milliseconds(300);
 replicas.tick(true,newer,a.pose,newer.seen,ac,au,am,ar,ml);
 assert(actor_release==1&&actor_create==2&&known&&mission_replica_position_matches(released_expected,a.pose)&&!mission_replica_position_matches(released_expected,{99,99,99,0}));
 replicas.inspect_combat(actors,ai);assert(inspect==1);replicas.inspect_combat(newer,ai);assert(inspect==2);
 replicas.tick(true,newer,a.pose,t+seconds(3),ac,au,am,ar,ml);assert(actor_release==2&&actor_create==2);
 replicas.inspect_combat(newer,ai);assert(inspect==2);
 std::cout<<"GUEST VISUAL scene/interior/gap, verified route replay/wrap, typed marker reuse and candidate-bound actor retirement PASS\n";
}
