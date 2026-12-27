// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_host_world.h"
#include <cassert>
#include <cstdio>
using namespace llmp_native;
int main(){WorldEntity e{};e.id=100;e.owner=1;e.kind=WorldPed;e.flags=world_host_visual_ped;e.op=WorldSpawn;e.model=42;
 assert(!observe_ped_vitality(e,false,0xffffffffu,false)&&e.state==ped_vitality_unknown_source&&!e.health);
 assert(!observe_ped_vitality(e,false,0,false)&&e.state==ped_vitality_unknown_source);
 assert(!observe_ped_vitality(e,false,100,true)&&e.state==ped_vitality_unknown_source);
 assert(observe_ped_vitality(e,false,175,false)&&e.state==ped_vitality_alive_source&&e.health==175);
 assert(host_world_upload(1,2,3,4,host_world_peds,{e}).empty());auto up=host_world_upload(1,2,3,4,host_world_peds,{e},true);assert(up.size()==1&&!std::memcmp(up[0].data(),"LLW2UP01",8));assert(get16(up[0].data()+host_world_header+52)==175);
 assert(observe_ped_vitality(e,true,100,true)&&e.state==ped_vitality_dead_source&&!e.health);assert(!host_world_upload(1,2,3,5,host_world_peds,{e},true).empty());
 e.state=ped_vitality_dead_relay;assert(host_world_upload(1,2,3,6,host_world_peds,{e},true).empty());
 auto p=host_world_poll(1,2,3,true);assert(!std::memcmp(p.data(),"LLW2QRY1",8));assert(!std::memcmp(host_world_poll(1,2,3).data(),"LLW2QRY0",8));
 std::puts("Strict vitality observation and versioned wire PASS");}
