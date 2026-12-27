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
 // Position-aware Mac replicas must prove the last local pose before
 // movement, cleanup or combat. A same-model recycled handle far away is
 // not our allocation; a later valid readback cannot resurrect that record.
 MissionActorReplicas guarded;Pose observed=a.pose;unsigned creates=0,moves=0,releases=0,probes=0,combat_reads=0,models=0;
 bool readable=true,collision=false,invalid_create=false,lose_on_second_check=false;
 auto gc=[&](const MissionActor& v,bool& pending,bool& invalid){++creates;pending=true;invalid=invalid_create;observed=v.pose;return uint32_t(77);};
 auto gu=[&](uint8_t kind,uint32_t h,uint32_t model,Pose expected,bool expected_known){
  ++probes;return kind==ActorPed&&h==77&&model==42&&expected_known&&readable&&!collision&&
    !(lose_on_second_check&&probes%2==0)&&mission_replica_position_matches(expected,observed);
 };
 auto gm=[&](uint32_t h,const MissionActor& v){assert(h==77);++moves;observed=v.pose;};
 auto gr=[&](uint8_t,uint32_t,uint32_t,Pose,bool){++releases;};
 auto gl=[&](uint32_t){++models;};
 auto gi=[&](uint32_t h,const MissionActor& v,uint16_t&,Pose expected,bool known){
  if(!gu(v.kind,h,v.model,expected,known))return false;++combat_reads;return true;
 };
 auto g=actors;g.seen=t+milliseconds(1000);
 guarded.tick(true,g,a.pose,g.seen,gc,gu,gm,gr,gl);
 assert(creates==1&&moves==1&&models==1&&releases==0&&guarded.uses_ped(77));
 guarded.inspect_combat(g,gi);assert(combat_reads==1);
 // The foreign host goal moved far; continuity checks against our last
 // locally applied pose, not the new wire target, then updates normally.
 g.actors[0].pose.x+=10;g.seen+=milliseconds(200);++g.revision;
 guarded.tick(true,g,a.pose,g.seen,gc,gu,gm,gr,gl);
 assert(moves==2&&observed.x==g.actors[0].pose.x);
 observed.x+=50;g.seen+=milliseconds(200);++g.revision;
 guarded.tick(true,g,a.pose,g.seen,gc,gu,gm,gr,gl);guarded.inspect_combat(g,gi);
 assert(moves==2&&creates==1&&releases==0&&combat_reads==1&&guarded.uses_ped(77));
 observed=g.actors[0].pose;g.seen+=milliseconds(300);++g.revision;
 guarded.tick(true,g,a.pose,g.seen,gc,gu,gm,gr,gl);guarded.inspect_combat(g,gi);
 assert(moves==2&&creates==1&&releases==0&&combat_reads==1);
 // Changing combat permission is not a new identity for a retired serial.
 g.actors[0].flags&=uint8_t(~ActorCombat);g.seen+=milliseconds(300);++g.revision;
 guarded.tick(true,g,a.pose,g.seen,gc,gu,gm,gr,gl);assert(creates==1&&moves==2&&releases==0);
 // A different verified candidate can allocate anew, never release the old
 // unproved handle. Failed creation proof must not retry even if it recovers.
 ++g.candidate_revision;g.seen+=milliseconds(300);++g.revision;invalid_create=true;
 guarded.tick(true,g,a.pose,g.seen,gc,gu,gm,gr,gl);
 assert(creates==2&&moves==2&&models==2&&releases==0&&guarded.uses_ped(77));
 invalid_create=false;g.seen+=milliseconds(300);++g.revision;
 guarded.tick(true,g,a.pose,g.seen,gc,gu,gm,gr,gl);assert(creates==2&&moves==2);
 // A late combat proof failure after the ordinary tick retires the actor
 // whether it arose from unreadable position or another local replica.
 ++g.candidate_revision;g.actors[0].flags|=ActorCombat;g.seen+=milliseconds(300);++g.revision;
 guarded.tick(true,g,a.pose,g.seen,gc,gu,gm,gr,gl);assert(creates==3&&moves==3);
 readable=false;guarded.inspect_combat(g,gi);readable=true;
 guarded.inspect_combat(g,gi);assert(combat_reads==1&&releases==0);
 g.seen+=milliseconds(300);++g.revision;guarded.tick(true,g,a.pose,g.seen,gc,gu,gm,gr,gl);assert(creates==3&&moves==3);
 // Ordinary verified removal still uses one proof-aware cleanup for a
 // currently proven new actor. Retired old records never reach release.
 ++g.candidate_revision;g.seen+=milliseconds(300);++g.revision;
 guarded.tick(true,g,a.pose,g.seen,gc,gu,gm,gr,gl);assert(creates==4&&moves==4);
 g.actors.clear();g.seen+=milliseconds(300);++g.revision;
 guarded.tick(true,g,a.pose,g.seen,gc,gu,gm,gr,gl);assert(releases==1&&!guarded.uses_ped(77));
 // Last check immediately before a move prevents a mid-frame identity loss.
 g.actors={a};++g.candidate_revision;g.seen+=milliseconds(300);++g.revision;
 probes=0;lose_on_second_check=true;
 guarded.tick(true,g,a.pose,g.seen,gc,gu,gm,gr,gl);assert(creates==5&&moves==4&&releases==1);
 lose_on_second_check=false;guarded.tick(false,g,a.pose,g.seen+milliseconds(300),gc,gu,gm,gr,gl);
 assert(releases==1&&!guarded.uses_ped(77));
 MissionActorReplicas occupied;MissionActorContinuity status=MissionActorContinuity::Ready;
 auto use_state=[&](uint8_t,uint32_t,uint32_t,Pose,bool){return status;};
 auto current=g;current.seen+=milliseconds(500);
 occupied.tick(true,current,a.pose,current.seen,gc,use_state,gm,gr,gl);
 const auto before=moves, released_before=releases;
 status=MissionActorContinuity::Blocked;current.seen+=milliseconds(200);++current.revision;
 occupied.tick(true,current,a.pose,current.seen,gc,use_state,gm,gr,gl);
 assert(moves==before&&releases==released_before+1&&!occupied.uses_ped(77));
 status=MissionActorContinuity::Ready;current.seen+=milliseconds(300);++current.revision;
 occupied.tick(true,current,a.pose,current.seen,gc,use_state,gm,gr,gl);assert(moves==before);
 ++current.candidate_revision;current.seen+=milliseconds(300);++current.revision;
 occupied.tick(true,current,a.pose,current.seen,gc,use_state,gm,gr,gl);assert(moves==before+1);
 status=MissionActorContinuity::Unproven;current.seen+=milliseconds(200);++current.revision;
 occupied.tick(true,current,a.pose,current.seen,gc,use_state,gm,gr,gl);
 assert(releases==released_before+1&&occupied.uses_ped(77));
 occupied.tick(false,current,a.pose,current.seen+milliseconds(300),gc,use_state,gm,gr,gl);
 assert(releases==released_before+1&&!occupied.uses_ped(77));
 // One pending actor must not starve other visible actors in a current snapshot.
 MissionActorReplicas fair;MissionActor pending=a,unsupported=a,valid_actor=a;pending.serial=31;pending.model=51;unsupported.serial=32;unsupported.model=52;valid_actor.serial=33;valid_actor.model=53;
 auto scope=current;scope.actors={pending,unsupported,valid_actor};scope.seen=t+seconds(20);
 std::vector<uint32_t> attempts,model_release,actor_remove,moved_handle;
 auto fc=[&](const MissionActor& v,bool& is_pending){attempts.push_back(v.serial);is_pending=v.model==51;return v.model==53?uint32_t(533):0u;};
 auto fu=[](uint8_t,uint32_t h,uint32_t m){return h==533&&m==53;};
 auto fm=[&](uint32_t h,const MissionActor&){moved_handle.push_back(h);};
 auto fr=[&](uint8_t,uint32_t h,uint32_t){actor_remove.push_back(h);};
 auto fl=[&](uint32_t m){model_release.push_back(m);};
 auto step=[&](int dt){scope.seen+=milliseconds(dt);++scope.revision;fair.tick(true,scope,a.pose,scope.seen,fc,fu,fm,fr,fl);};
 step(0);assert((attempts==std::vector<uint32_t>{31}));step(249);assert(attempts.size()==1);
 step(1);assert((attempts==std::vector<uint32_t>{31,32}));step(250);assert((attempts==std::vector<uint32_t>{31,32,33})&&fair.uses_ped(533));
 assert((model_release==std::vector<uint32_t>{53})&&moved_handle.size()==1);step(250);assert(attempts.back()==31&&attempts.size()==4);
 step(250);assert(attempts.back()==32);scope.actors={valid_actor};step(10);assert((model_release==std::vector<uint32_t>{53,51})&&fair.uses_ped(533));
 ++scope.candidate_revision;step(239);assert(attempts.size()==5&&!fair.uses_ped(533)&&actor_remove==std::vector<uint32_t>{533});
 step(1);assert(attempts.size()==6&&attempts.back()==33&&fair.uses_ped(533));
 std::cout<<"GUEST VISUAL scene/interior/gap, verified route replay/wrap, typed marker reuse and candidate-bound actor retirement PASS\n";
}
