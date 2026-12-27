// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_host_world.h"
#include <cassert>
#include <cstdio>
using namespace llmp_native;
int main(){setenv("LLMP_SYNC_MOVING_TRAFFIC","1",1);setenv("LLMP_SYNC_MOVING_TRAFFIC_VISUAL_TEST","1",1);auto t=Clock::now();AmbientVehicleVisuals v;WorldEntity e{};e.id=100;e.owner=1;e.kind=WorldVehicle;e.op=WorldSpawn;e.flags=world_host_moving_vehicle;e.model=model_hash("futo");e.x=10;e.seen=t;float actual=0;
 auto tick=[&](auto now){v.tick(true,1,{e},now,[](const WorldEntity&){return 900u;},[](uint32_t,uint32_t){return true;},[&](uint32_t,const WorldEntity& frame){actual=frame.x;return true;},[](uint32_t,uint32_t){});};tick(t);assert(actual==10);e.x=20;e.seen=t+std::chrono::milliseconds(16);tick(e.seen);assert(actual<14&&v.placed_ids().size()==1&&v.verified_records().empty());GuestPopulationProof p{};p.guest=p.playable=p.host_fresh=p.wanted_clear=true;p.own={0,0,0,0};HostWorldCoverage c{};c.flags=host_world_all;c.region.radius=110;c.records={e};p.cover=c;GuestPopulation pop;
 p.proven=v.verified_records();assert(!pop.complete(p));std::printf("FIX: actual mover x=%.3f vs bound x20 does not authorize\n",actual);
}
