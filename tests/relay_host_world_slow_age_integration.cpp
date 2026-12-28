// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#undef NDEBUG
#include <cassert>
#include <iostream>
#include <thread>
using namespace llmp_native;using namespace std::chrono_literals;
int main(int argc,char** argv){
 assert(argc==3);const unsigned hostport=std::stoul(argv[1]),guestport=std::stoul(argv[2]);
 setenv("LLMP_SYNC_AMBIENT_PEDS","1",1);Client host,guest;Pose hp{10,10,5,0},gp{15,15,5,0};
 auto host_tick=[&](auto now){host.tick(hp,now,"127.0.0.1",hostport);host.send_story_sample(false,now);};
 auto guest_tick=[&](auto now){guest.tick(gp,now,"127.0.0.1",guestport);guest.send_story_sample(false,now);};
 auto until=[&](auto body,auto pred,auto limit){auto end=Clock::now()+limit;while(Clock::now()<end){auto now=Clock::now();body(now);if(pred(now))return true;std::this_thread::sleep_for(15ms);}return false;};
 assert(until(host_tick,[&](auto now){return host.connected(now)&&host.story(now).id==host.identity()&&host.host_world_status(now).incarnation;},5s));
 auto exchange=[&](auto now){host_tick(now);guest_tick(now);};
 assert(until(exchange,[&](auto now){return guest.connected(now)&&guest.story(now).id==host.identity()&&guest.host_world_status(now).incarnation;},5s));
 WorldEntity e{};e.id=host.reserve_entity_id();e.owner=host.identity();e.kind=WorldPed;e.op=WorldSpawn;e.flags=world_host_visual_ped;e.model=42;e.x=20;e.y=20;e.z=5;
 HostWorldRegion region{};region.x=hp.x;region.y=hp.y;region.z=hp.z;region.radius=80;
 auto publish=[&](auto now){host_tick(now);host.send_host_world(host_world_peds,{e},now,region);};
 auto has_source=[&](auto now){return guest.host_ped_visual_source(now).current==std::vector<uint64_t>{e.id};};
 assert(until([&](auto now){publish(now);guest_tick(now);},has_source,8s));
 auto begin=Clock::now(),next=begin;unsigned samples=0,fresh_after_1s=0,age_status_after_1s=0;bool old_receive_stamp=false;
 while(Clock::now()-begin<3600ms){
  auto now=Clock::now();publish(now);
  if(now>=next){guest_tick(now);++samples;next+=350ms;
   assert(guest.connected(now));
   if(now-begin>1s){fresh_after_1s+=has_source(now);age_status_after_1s+=guest.host_world_status(now).age_verified;
    for(const auto& v:guest.world_entities)if(v.id==e.id&&remote_pose_fresh(v.seen,now))old_receive_stamp=true;}
  }
  std::this_thread::sleep_for(15ms);
 }
 std::cout<<"slow samples="<<samples<<" current source after1s="<<fresh_after_1s<<" age status after1s="<<age_status_after_1s<<" record received recently="<<old_receive_stamp<<std::endl;
 assert(samples>=8&&age_status_after_1s>0&&old_receive_stamp);
 assert(until([&](auto now){publish(now);guest_tick(now);},has_source,8s));
 std::cout<<"Fast callback same relay/proxy recovered source PASS; slow age status recovered (exact current source independently gated)"<<std::endl;
}
