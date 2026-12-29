// SPDX-License-Identifier: GPL-3.0-only
// Windows/portable real UDP relay probe: quantifies current cut availability,
// without using GTA, mutating an entity, or relaxing any authority check.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <iostream>
#include <thread>
#include <cassert>
using namespace llmp_native;
using namespace std::chrono_literals;
int main(int argc, char** argv){
 if(argc!=2)return 2;
 const unsigned port=std::stoul(argv[1]);
#ifdef _WIN32
 _putenv_s("LLMP_SYNC_AMBIENT_PEDS","1");
 _putenv_s("LLMP_SYNC_AMBIENT_VEHICLES","1");
#else
 setenv("LLMP_SYNC_AMBIENT_PEDS","1",1);setenv("LLMP_SYNC_AMBIENT_VEHICLES","1",1);
#endif
 Client host,guest;
 Pose hp{100,100,5,0},gp{104,100,5,0};
 auto ht=[&](auto n){host.tick(hp,n,"127.0.0.1",port);host.send_story_sample(false,n);};
 auto gt=[&](auto n){guest.tick(gp,n,"127.0.0.1",port);guest.send_story_sample(false,n);};
 auto wait=[&](auto frame,auto pred){auto end=Clock::now()+8s;while(Clock::now()<end){auto n=Clock::now();frame(n);if(pred(n))return true;std::this_thread::sleep_for(10ms);}return false;};
 if(!wait(ht,[&](auto n){return host.connected(n)&&host.story(n).id==host.identity()&&host.host_world_status(n).incarnation;}))return 3;
 if(!wait([&](auto n){ht(n);gt(n);},[&](auto n){return guest.connected(n)&&guest.story(n).id==host.identity()&&guest.host_world_status(n).incarnation;}))return 4;
 WorldEntity ped{},car{};
 ped.id=host.reserve_entity_id();ped.owner=host.identity();ped.kind=WorldPed;ped.op=WorldSpawn;ped.flags=world_host_visual_ped;ped.model=0x22222222u;ped.x=105;ped.y=103;ped.z=5;
 car.id=host.reserve_entity_id();car.owner=host.identity();car.kind=WorldVehicle;car.op=WorldSpawn;car.model=model_hash("futo");car.x=106;car.y=97;car.z=5;
 HostWorldRegion region{};region.x=hp.x;region.y=hp.y;region.z=hp.z;region.radius=80;
 auto next=Clock::now();unsigned uploads=0,samples=0,both=0,cover=0,raw=0,status=0,members=0;uint64_t gap=0,maxgap=0;auto last=Clock::now();
 auto begin=Clock::now(),end=begin+8s;
 while(Clock::now()<end){
  auto n=Clock::now();ht(n);gt(n);
  if(n>=next){ped.x=105.f+float(uploads%10)*0.1f;if(host.send_host_world(host_world_all,{ped,car},n,region))++uploads;next=n+200ms;}
  if(n-begin>=1s){
   ++samples;auto a=guest.host_ped_visual_source(n);auto b=guest.host_vehicle_visual_source(n);
   bool good=a.current==std::vector<uint64_t>{ped.id}&&b.current==std::vector<uint64_t>{car.id};
   both+=good;cover+=guest.host_world_coverage(n).has_value();status+=guest.host_world_status(n).age_verified;members+=guest.host_world_members(n).has_value();
   auto p=guest.world_entity(ped.id),c=guest.world_entity(car.id);raw+=(p&&c&&p->op!=WorldDespawn&&c->op!=WorldDespawn);if(good)last=n;
   gap=std::chrono::duration_cast<std::chrono::milliseconds>(n-last).count();maxgap=std::max(maxgap,gap);
  }else last=n;
  std::this_thread::sleep_for(10ms);
 }
 std::cout<<"uploads="<<uploads<<" samples="<<samples<<" raw="<<raw<<" age="<<status<<" members="<<members<<" currently_verified="<<both<<" whole_scene="<<cover<<" max_gap_ms="<<maxgap<<"\n";
 return uploads>20&&samples>200&&raw>samples/2&&both>0?0:5;
}
