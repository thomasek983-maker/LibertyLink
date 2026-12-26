// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){if(argc!=2)return 2;const unsigned port=unsigned(std::strtoul(argv[1],nullptr,10));if(!port||port==27890||port==27891||port>65535)return 2;
 Client host,guest;Pose a{10,10,5,0},b{11,11,5,0};
 auto until=[&](auto frame,auto predicate){const auto end=Clock::now()+std::chrono::seconds(5);while(Clock::now()<end){auto now=Clock::now();frame(now);if(predicate(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(25));}return false;};
 auto both=[&](auto now,bool active){host.tick(a,now,"127.0.0.1",port);host.send_story_sample(active,now);guest.tick(b,now,"127.0.0.1",port);guest.send_story_sample(false,now);};
 assert(until([&](auto now){host.tick(a,now,"127.0.0.1",port);host.send_story_sample(false,now);},[&](auto now){return host.connected(now)&&host.story(now).id==host.identity()&&host.host_world_status(now).incarnation;}));
 assert(until([&](auto now){both(now,false);},[&](auto now){return guest.connected(now)&&guest.host_world_status(now).incarnation;}));
 assert(!guest.host_world_status().observation&&!guest.host_world_status().strict);
 WorldEntity ped{};ped.id=(host.identity()&0xffffffff00000000ull)|99;ped.owner=host.identity();ped.kind=WorldPed;ped.op=WorldSpawn;ped.flags=1;ped.model=1;ped.x=12;ped.y=11;ped.z=5;
 assert(!guest.send_host_world(host_world_peds,{ped}));
 assert(until([&](auto now){both(now,false);host.send_host_world(host_world_peds,{ped},now);},[&](auto now){const auto s=guest.host_world_status(now);const auto* e=guest.world_entity(ped.id);return s.strict&&s.observation&&s.peds==1&&e&&e->op!=WorldDespawn&&e->owner==host.identity();}));
 const auto old_guest=guest.identity();guest.disconnect();assert(until([&](auto now){both(now,false);host.send_host_world(host_world_peds,{ped},now);},[&](auto now){auto s=guest.host_world_status(now);return guest.identity()!=old_guest&&s.observation&&s.peds==1;}));
 assert(until([&](auto now){both(now,false);},[&](auto now){const auto s=guest.host_world_status(now);const auto* e=guest.world_entity(ped.id);return s.strict&&!s.observation&&(!e||e->op==WorldDespawn);}));
 // A new generation is required after expiry. Same ID must not reanimate.
 ped.id+=1;assert(until([&](auto now){both(now,false);host.send_host_world(host_world_peds,{ped},now);},[&](auto now){auto s=guest.host_world_status(now);return s.observation&&s.peds==1;}));
 assert(until([&](auto now){both(now,true);},[&](auto now){auto s=guest.host_world_status(now);return guest.story(now).active&&s.strict&&!s.observation;}));
 std::cout<<"Actual C++ client LLW2 query, negotiated host-only cut, guest rejection, expiry and story revocation PASS\n";
}
