// SPDX-License-Identifier: GPL-3.0-only
// Host visual locomotion/position only; no native engine or actual game.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <iostream>
using namespace llmp_native;
int main(){
 using namespace std::chrono;
 const auto now=Clock::now();
 WorldEntity ped{};ped.id=8;ped.owner=5;ped.kind=WorldPed;ped.op=WorldSpawn;ped.flags=world_host_visual_ped;ped.model=123;ped.x=10;ped.heading=179;ped.vx=2;ped.seen=now;
 AmbientPoseFollower follower; auto f=follower.follow(ped,now);assert(f.x==10&&f.vx==2);
 ped.x=14;ped.heading=-179;ped.seen=now+milliseconds(50);
 f=follower.follow(ped,ped.seen);assert(f.x>10&&f.x<14&&std::abs(f.heading)>178);
 auto previous=f.x;ped.seen=now+milliseconds(100);f=follower.follow(ped,ped.seen);assert(f.x>previous&&f.x<=14);
 // Repeated snapshots with fresh receiver timestamps cannot keep motion alive.
 ped.seen=now+milliseconds(700);f=follower.follow(ped,ped.seen);assert(f.vx==0&&f.vy==0&&f.vz==0);
 ped.x=15;ped.seen=now+milliseconds(750);f=follower.follow(ped,ped.seen);assert(f.vx==2&&f.x<15);
 // Large discontinuity snaps to the new sample instead of sweeping the world.
 ped.x=300;ped.seen=now+milliseconds(800);f=follower.follow(ped,ped.seen);assert(f.x==300);
 WorldEntity car{};car.id=9;car.owner=5;car.kind=WorldVehicle;car.op=WorldSpawn;car.flags=world_host_moving_vehicle;car.model=car_hash(1);car.x=5;car.vx=20;car.seen=now;
 AmbientPoseFollower traffic;assert(traffic.follow(car,now).x==5);
 car.seen=now+milliseconds(200);auto v=traffic.follow(car,car.seen);assert(v.x>=5&&v.x<=7);
 car.seen=now+milliseconds(900);v=traffic.follow(car,car.seen);assert(v.vx==0&&v.x>=5&&v.x<7);
 // Exercise the same native dispatch abstraction used on both game adapters.
 AmbientFootMotion motion;unsigned freezes=0,unfreezes=0,tasks=0,clears=0,corrections=0;uint32_t mode=0;
 Pose actual{ped.x,ped.y,ped.z,ped.heading};
 auto tick=[&](bool support,WorldEntity e,Clock::time_point t){motion.tick(support,e,t,
  [&](bool hold){hold?++freezes:++unfreezes;},[&](Pose target,uint32_t m,uint32_t duration){assert(valid(target)&&duration==700);++tasks;mode=m;},[&]{++clears;},[&]{return actual;},[&](float h){actual.h=h;},[&](Pose p){actual=p;++corrections;});};
 ped.seen=now;ped.vx=1.5f;tick(true,ped,now);assert(unfreezes==1&&tasks==1&&mode==2);
 ped.vx=4.5f;ped.seen=now+milliseconds(100);tick(true,ped,ped.seen);assert(tasks==1); // churn limit
 ped.seen=now+milliseconds(250);tick(true,ped,ped.seen);assert(tasks==2&&mode==4);
 ped.vx=0;ped.seen=now+milliseconds(251);tick(true,ped,ped.seen);assert(clears==1&&freezes==1&&corrections>0);
 ped.vx=4.5f;ped.seen=now+milliseconds(252);tick(false,ped,ped.seen);assert(tasks==2&&unfreezes==1);
 ped.vx=13;tick(true,ped,ped.seen);assert(tasks==2); // unsupported speed
 ped.vx=3;ped.seen=now;tick(true,ped,now+seconds(1));assert(tasks==2); // stale metadata
 // Host ownership, cap, lifecycle and motion state per owned handle.
 AmbientPedVisuals peds;unsigned creates=0,releases=0,frames=0;ped.vx=1.5f;ped.seen=now;
 auto frame=[&](bool allowed,uint64_t host,const std::vector<WorldEntity>& data,Clock::time_point t){peds.tick(allowed,host,data,t,
  [&](const WorldEntity&){++creates;return uint32_t(101);},[](uint32_t h,uint32_t model){return h==101&&model==123;},
  [&](uint32_t,const WorldEntity&,AmbientFootMotion&){++frames;},[&](uint32_t,uint32_t){++releases;});};
 auto foreign=ped;foreign.owner=7;foreign.id=9;frame(true,5,{foreign,ped},now);assert(creates==1&&frames==1&&peds.uses(101));
 frame(false,5,{ped},now+milliseconds(1));assert(releases==1&&!peds.uses(101));
 // The strict same-handle suspension retains the replica for safe resume.
 // It must not retain an already sent, opposite direction locomotion task.
 {AmbientPedVisuals v;unsigned sent=0,stopped=0,allocated=0;Pose here{10,0,0,0},last{};auto at=now;WorldEntity e=ped;e.x=10;e.heading=0;e.vx=2;e.seen=at;
  auto render=[&](uint32_t,const WorldEntity& value,AmbientFootMotion& m,AmbientPedWitness&){m.tick(true,value,at,[](bool){},[&](Pose p,uint32_t,uint32_t){++sent;last=p;},[&](){++stopped;},[&](){return here;},[&](float h){here.h=h;},[&](Pose p){here=p;});return true;};
  auto frame=[&](bool enabled){v.tick(enabled,5,{e},at,[&](const WorldEntity&){++allocated;return uint32_t(101);},[](uint32_t,uint32_t,AmbientPedWitness&){return true;},render,[](uint32_t,uint32_t,AmbientPedWitness&,bool suspend){return suspend?AmbientPedRetirement::Resume:AmbientPedRetirement::Gone;});};
  frame(true);assert(sent==1&&last.x>10);at+=milliseconds(10);frame(false);assert(v.stats().quarantined==1);at+=milliseconds(10);e.seen=at;e.vx=-2;frame(true);assert(allocated==1&&sent==2&&last.x<10&&stopped==1);
 }
 assert(ambient_heading_matches(360,0)&&ambient_heading_matches(179.99f,-180.f)&&!ambient_heading_matches(90,0)&&!ambient_heading_matches(std::nanf(""),0)&&!ambient_heading_matches(720,0));
 std::cout<<"Ambient world interpolation, bounded locomotion and stale/host guard PASS\n";
}
