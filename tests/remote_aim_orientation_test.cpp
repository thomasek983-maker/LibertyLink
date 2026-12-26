// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <iostream>
using namespace llmp_native;
int main(){
 using namespace std::chrono;
 auto t=Clock::now();
 Pose origin{10,20,3,0},out{};
 auto expect=[&](float h,float x,float y){assert(remote_aim_target(origin,h,out));assert(std::abs(out.x-x)<.001f&&std::abs(out.y-y)<.001f&&out.z==3);};
 expect(0,10,28);expect(90,2,20);expect(-90,18,20);expect(180,10,12);expect(-180,10,12);expect(270,18,20);expect(360,10,28);
 assert(!remote_aim_target(origin,std::nanf(""),out));
 assert(!remote_aim_target(origin,361,out));
 WorldEntity e{};e.id=e.owner=7;e.kind=WorldPlayer;e.op=WorldSpawn;e.x=10;e.y=20;e.z=3;e.state=32;e.seen=t;
 Pose goal=origin;goal.h=90;RemoteTaskCadence c;Clock::time_point last{};
 unsigned aims=0,clears=0;
 auto dispatch=[&](auto now,auto seen){
  auto plan=remote_motion_plan(goal,e,seen,now,true);
  dispatch_remote_foot(plan,origin,now,c,last,
   [&](Pose,uint32_t,uint32_t){assert(false);},[&](Pose p,uint32_t dur){assert(dur==600&&std::abs(p.x-2)<.001f&&std::abs(p.y-20)<.001f);++aims;},
   [&]{++clears;},[&]{return origin;},[](float){},[](Pose){});
 };
 dispatch(t,t);assert(aims==1);
 e.state=32|world_player_motion_stale;e.seen=t+milliseconds(100);
 dispatch(e.seen,e.seen);assert(aims==1&&clears==1);
 e.state=32;e.seen=t+milliseconds(300);e.x=18;
 dispatch(e.seen,e.seen);assert(aims==1);
 e.x=10;e.seen=t+milliseconds(600);dispatch(e.seen,e.seen);assert(aims==2);
 dispatch(t+seconds(2),t);assert(aims==2&&clears==2);
 Clock::time_point transform{};
 assert(remote_transform_due(origin,t,t,transform)&&transform==t);
 assert(!remote_transform_due(origin,t,t+milliseconds(99),transform));
 assert(remote_transform_due(origin,t,t+milliseconds(100),transform));
 assert(!remote_transform_due(origin,t,t+milliseconds(601),transform));
 assert(!remote_transform_due(origin,t+seconds(1),t,transform));
 assert(!remote_transform_due(origin,t,t,transform)); // monotonic clock
 assert(remote_transform_due(origin,t+seconds(1),t+seconds(1),transform));
 auto edge=origin;edge.x=9999;
 assert(!remote_aim_target(edge,-90,out));
 std::cout<<"GTA IV yaw cardinal parity, fresh owner aim dispatch, stale task cancellation and bounded fallback PASS\n";
}
