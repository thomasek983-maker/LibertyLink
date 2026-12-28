// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#undef NDEBUG
#include <cassert>
#include <chrono>
#include <iostream>
#include <thread>
using namespace llmp_native;using namespace std::chrono_literals;
int main(int argc,char** argv){
 assert(argc==4);
 const unsigned host_port=unsigned(std::stoul(argv[1])),guest_port=unsigned(std::stoul(argv[2]));
 const std::string mode=argv[3];Client host,guest;Pose hp{10,10,5,90},gp{15,15,5,0};
 auto body=[&]()->const Remote*{for(const auto& r:guest.peers)if(r.id&&r.id==host.identity())return &r;return nullptr;};
 auto start=Clock::now();
 while(Clock::now()-start<5s){
  auto now=Clock::now();
  host.tick(hp,now,"127.0.0.1",host_port);host.send_story_sample(true,now);host.send_mission_candidate(1,now);
  if(host.identity()&&host.story(now).id==host.identity()){
   guest.tick(gp,now,"127.0.0.1",guest_port);guest.send_story_sample(false,now);guest.send_mission_candidate(0,now);
  }
  if(host.vehicle_identity_ready(now)&&guest.story(now).id==host.identity()&&guest.story(now).active&&body()&&remote_pose_fresh(body()->seen,now)&&guest.observed_host_mission(now)==1)break;
  std::this_thread::sleep_for(15ms);
 }
 auto now=Clock::now();assert(host.connected(now)&&host.vehicle_identity_ready(now)&&guest.story(now).id==host.identity()&&body()&&guest.observed_host_mission(now)==1);
 auto id=host.identity();auto epoch=guest.story(now).epoch;auto initial_seq=body()->seq;
 start=now;bool ever_lost=false,fresh_after_1s=false;unsigned calls=0;
 const bool slow=mode=="slow-known"||mode=="slow-reordered"||mode=="expiry-edge";const bool unknown=mode=="fast-unknown";
 const auto dt=slow?350ms:15ms;
 while(Clock::now()-start<4800ms){
  now=Clock::now();
  if(mode!="no-callback"){host.keep_alive(unknown?std::nullopt:std::optional<bool>(true),unknown?0:1,now);++calls;}
  guest.tick(gp,now,"127.0.0.1",guest_port);
  // Don't elect a second loopback host by sending a new story flag after authority expires.
  if(guest.story(now).id==id)guest.send_mission_candidate(0,now);
  if(Clock::now()-start>1s&&body()&&remote_pose_fresh(body()->seen,Clock::now()))fresh_after_1s=true;
  if(!host.connected(Clock::now()))ever_lost=true;
  std::this_thread::sleep_for(dt);
 }
 now=Clock::now();
 std::cout<<mode<<" callbacks="<<calls<<" connected="<<host.connected(now)<<" lost="<<ever_lost<<" fresh_pose_after_1s="<<fresh_after_1s<<" old_host_authority="<<(host.story(now).id==id)<<" epoch_same="<<(host.story(now).epoch==epoch)<<std::endl;
 assert(!fresh_after_1s);
 if(mode=="fast-known"||slow){
  assert(!ever_lost&&host.identity()==id&&host.story(now).id==id&&host.story(now).epoch==epoch);
  hp.x=20;auto deadline=Clock::now()+2s;bool resumed=false;
  while(Clock::now()<deadline){
   now=Clock::now();host.tick(hp,now,"127.0.0.1",host_port);host.send_story_sample(true,now);
   guest.tick(gp,now,"127.0.0.1",guest_port);
   if(body()&&body()->seq!=initial_seq&&body()->goal.x==20&&remote_pose_fresh(body()->seen,now)){resumed=true;break;}
   std::this_thread::sleep_for(15ms);
  }
  assert(resumed&&host.identity()==id);
 }
 else if(unknown){assert(!ever_lost&&host.identity()==id&&host.story(now).id==0&&host.observed_host_mission(now)==0);}
 else{
  assert(ever_lost&&!host.connected(now));
  host.keep_alive(true,1,now);assert(!host.connected(now)&&host.identity()==id);
  host.tick(hp,Clock::now(),"127.0.0.1",host_port);assert(host.identity()!=id&&host.identity()!=0);
  std::cout<<"stale explicit keepalive refused; genuine tick opens new identity"<<std::endl;
 }
}
