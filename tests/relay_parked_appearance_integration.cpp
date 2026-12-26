// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
using namespace std::chrono;
int main(int argc,char** argv){
 if(argc!=3)return 2;
 const unsigned port=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));
 assert(port>=1024&&port<=65535&&port!=27890&&port!=27891);
 const bool supported=std::string_view(argv[2])=="new";
 Client host,guest;Pose own{10,20,3,4},other{12,20,3,4};
 WorldEntity e{};e.kind=WorldVehicle;e.op=WorldSpawn;e.model=car_hash(1);e.x=10;e.y=20;e.z=3;e.heading=4;
 bool publish=false,stale=false,mission=false;
 auto pump=[&](){
  const auto now=Clock::now();
  host.tick(own,now,"127.0.0.1",port);guest.tick(other,now,"127.0.0.1",port);
  host.send_story_sample(mission,now);guest.send_story_sample(false,now);
  if(publish){e.owner=host.identity();e.seen=stale?now-milliseconds(700):now;host.send_world({e},now);}
  std::this_thread::sleep_for(milliseconds(25));
 };
 auto until=[&](auto condition){auto deadline=Clock::now()+seconds(6);while(Clock::now()<deadline){pump();if(condition())return;}assert(false&&"timed out");};
 until([&]{const auto now=Clock::now();return host.connected(now)&&guest.connected(now)&&host.story(now).id==host.identity()&&guest.story(now).id==host.identity()&&host.parked_appearance_capable(now)==supported&&guest.parked_appearance_capable(now)==supported;});
 e.id=host.identity()^0x100u;if(!e.id)e.id=123;e.owner=host.identity();
 assert(add_parked_appearance(e,{7,81,9.6f}));publish=true;
 until([&]{const auto* v=guest.world_entity(e.id);ParkedAppearance p{};const auto now=Clock::now();
  return v&&v->op!=WorldDespawn&&v->x==10&&v->owner==host.identity()&&fresh_parked_appearance(*v,guest.parked_appearance_capable(now),now,p)==supported&&(!supported||(p.primary==7&&p.secondary==81&&p.dirt_tenths==96));
 });
 if(supported){
  assert(add_parked_appearance(e,{11,12,4.2f}));
  until([&]{const auto* v=guest.world_entity(e.id);ParkedAppearance p{};const auto now=Clock::now();return v&&fresh_parked_appearance(*v,guest.parked_appearance_capable(now),now,p)&&p.primary==11&&p.secondary==12&&p.dirt_tenths==42;});
 }
 // Source scan is stale even when the host still sends its world packet.
 // Pose is not dropped but appearance can no longer be replayed as new.
 stale=true;e.x=14;
 until([&]{const auto* v=guest.world_entity(e.id);ParkedAppearance p{};const auto now=Clock::now();return v&&v->x==14&&!fresh_parked_appearance(*v,guest.parked_appearance_capable(now),now,p)&&!parked_appearance_tagged(*v);});
 publish=false;mission=true;
 until([&]{const auto* v=guest.world_entity(e.id);return v&&v->op==WorldDespawn&&guest.story(Clock::now()).active;});
 std::cout<<(supported?"new capability/age/owner verified parked appearance":"legacy relay normal parked pose without appearance")<<" actual isolated relay PASS\n";
}
