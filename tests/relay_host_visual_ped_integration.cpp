// SPDX-License-Identifier: GPL-3.0-only
// Actual native Client interoperability with an isolated Go UDP relay.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){
 if(argc!=2)return 2;
 const unsigned port=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));
 Client host,guest;Pose first{10,10,5,0},second{15,15,5,0};
 auto until=[&](auto tick,auto check){
  auto deadline=Clock::now()+std::chrono::seconds(5);
  while(Clock::now()<deadline){auto now=Clock::now();tick(now);if(check(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(25));}
  return false;
 };
 auto host_only=[&](auto now){host.tick(first,now,"127.0.0.1",port);host.send_story_sample(false,now);};
 assert(until(host_only,[&](auto now){return host.connected(now)&&host.story(now).id==host.identity();}));
 auto both=[&](auto now,bool active){
  host.tick(first,now,"127.0.0.1",port);host.send_story_sample(active,now);
  guest.tick(second,now,"127.0.0.1",port);guest.send_story_sample(false,now);
 };
 assert(until([&](auto now){both(now,false);},[&](auto now){return guest.connected(now)&&guest.story(now).id==host.identity();}));
 WorldEntity hp{};hp.id=host.track_local_entity(WorldPed,101);hp.owner=host.identity();hp.kind=WorldPed;hp.op=WorldSpawn;hp.flags=world_host_visual_ped;hp.model=123;hp.x=20;hp.y=21;hp.z=5;
 WorldEntity gp=hp;gp.id=guest.track_local_entity(WorldPed,102);gp.owner=guest.identity();gp.x=30;gp.y=31;
 AmbientPedVisuals visuals;int created=0,moved=0,released=0;float newest_x=0;
 auto render=[&](auto now){
  const auto story=guest.story(now);
  visuals.tick(ambient_vehicle_guest_allowed(guest.connected(now),guest.identity(),story),story.id,guest.world_entities,now,
   [&](const WorldEntity& e){assert(e.id==hp.id&&e.owner==host.identity()&&e.flags==world_host_visual_ped);++created;return uint32_t(501);},
   [](uint32_t h,uint32_t m){return h==501&&m==123;},
   [&](uint32_t h,const WorldEntity& e){assert(h==501);newest_x=e.x;++moved;},
   [&](uint32_t h,uint32_t m){assert(h==501&&m==123);++released;});
 };
 auto replicate=[&](auto now){both(now,false);host.send_world({hp},now);guest.send_world({gp},now);render(now);};
 assert(until(replicate,[&](auto){return created==1&&moved>0&&newest_x==20;}));
 assert(!guest.world_entity(gp.id));hp.x=26;
 assert(until(replicate,[&](auto){return newest_x==26;}));
 // Mission transition retires visuals and server rejects continued ambient uploads.
 assert(until([&](auto now){both(now,true);host.send_world({hp},now);render(now);},[&](auto now){const auto* e=guest.world_entity(hp.id);return guest.story(now).active&&released==1&&(!e||e->op==WorldDespawn);}));
 assert(created==1&&!visuals.uses(501));
 std::cout<<"Native C++ -> Go -> native C++ host visual pedestrian, update, guest rejection and mission retirement passed\n";
}
