// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <iostream>
using namespace llmp_native;
int main(){
 using namespace std::chrono;
 const auto t=Clock::now();
 Pose p{10,10,5,0}, here{0,10,5,0};
 WorldEntity e{};e.id=e.owner=5;e.kind=WorldPlayer;e.op=WorldSpawn;e.x=p.x;e.y=p.y;e.z=p.z;e.seen=t;e.health=180;
 RemoteHealthObservation health;int writes=0;uint16_t out=0;
 auto sample=[&](auto now){return health.observe(p,e,5,now,now,[&](uint16_t h){++writes;out=h;});};
 assert(sample(t)&&writes==1&&out==180);
 assert(!sample(t+milliseconds(10))&&writes==1);
 e.health=150;e.state=128;assert(!sample(t+milliseconds(20)));
 assert(!remote_motion_plan(p,e,t,t,true).follow_pose);
 e.state|=world_player_motion_stale;
 assert(!sample(t+milliseconds(100)));
 auto plan=remote_motion_plan(p,e,t+milliseconds(100),t+milliseconds(100),true);
 assert(plan.mode==RemoteMotion::Idle&&plan.follow_pose);
 RemoteTaskCadence cadence;Clock::time_point last{};int clears=0,corrections=0;
 dispatch_remote_foot(plan,p,t+milliseconds(100),cadence,last,
  [&](Pose,uint32_t,uint32_t){assert(false);},[&](Pose,uint32_t){assert(false);},
  [&]{++clears;},[&]{return here;},[&](float){},[&](Pose v){++corrections;assert(v.x==p.x);});
 assert(clears==1&&corrections==1);
 e.state=16;e.seen=t;assert(remote_motion_plan(p,e,t+seconds(1),t+seconds(1),true).follow_pose);
 e.state=world_participation_unavailable;e.seen=t+seconds(1);
 assert(!remote_motion_plan(p,e,e.seen,e.seen,true).follow_pose&&!sample(e.seen));
 e.state=0;e.x+=7;assert(!sample(e.seen));
 assert(remote_motion_plan(p,e,e.seen,e.seen,true).follow_pose);
 e.x=p.x;e.owner=6;assert(!sample(e.seen));e.owner=5;
 e.health=0;assert(!sample(e.seen));e.health=65535;assert(!sample(e.seen));
 e.health=150;assert(sample(e.seen)&&writes==2&&out==150);
 e.vx=3;assert(remote_motion_plan(p,e,e.seen,e.seen,true).mode==RemoteMotion::Run);
 assert(!remote_motion_plan(p,e,t,e.seen,true).follow_pose);
 std::cout<<"Remote owner body observation: stale transform recovery and bounded fresh positive health PASS\n";
}
