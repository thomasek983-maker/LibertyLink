// SPDX-License-Identifier: GPL-3.0-only
// Guest replica selection with more host records than the replica cap.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdio>
#include <map>
using namespace llmp_native;
int main(){
 auto now=Clock::now();AmbientPedVisuals peds;std::map<uint32_t,uint64_t> handles;uint32_t next=100;unsigned released=0;
 std::vector<WorldEntity> world;
 for(uint64_t i=0;i<20;++i){WorldEntity e{};e.id=1000+i;e.owner=7;e.kind=WorldPed;e.op=WorldSpawn;e.flags=world_host_visual_ped;e.model=5;e.x=200.f-float(i)*10.f;e.y=0;e.z=0;e.seen=now;world.push_back(e);}
 auto tick=[&](){peds.tick(true,7,world,now,[&](const WorldEntity& e){handles[++next]=e.id;return next;},[&](uint32_t h,uint32_t){return handles.count(h)!=0;},
  [&](uint32_t,const WorldEntity&,AmbientFootMotion&){},[&](uint32_t h,uint32_t){handles.erase(h);++released;});};
 auto ids=[&](){std::vector<uint64_t> v;for(auto& [h,id]:handles)v.push_back(id);std::sort(v.begin(),v.end());return v;};
 // Without a focus: legacy map order, nine replicas.
 tick();assert(handles.size()==9);assert(peds.stats().candidates==20&&peds.stats().live==9);
 // Guest at the origin: the nine nearest (x=10..90, ids 1011..1019) replace far ones.
 peds.focus({0,0,0,0});
 for(int i=0;i<6;++i){now+=std::chrono::milliseconds(350);for(auto& e:world)e.seen=now;tick();}
 std::vector<uint64_t> want;for(uint64_t i=11;i<20;++i)want.push_back(1000+i);
 assert(ids()==want);
 // A small move does not churn (hysteresis): no releases for 5 m changes.
 const auto before=released;peds.focus({5,0,0,0});for(int i=0;i<4;++i){now+=std::chrono::milliseconds(350);for(auto& e:world)e.seen=now;tick();}
 assert(released==before&&ids()==want);
 // Far move: the other end of the line takes over.
 peds.focus({200,0,0,0});for(int i=0;i<8;++i){now+=std::chrono::milliseconds(350);for(auto& e:world)e.seen=now;tick();}
 want.clear();for(uint64_t i=0;i<9;++i)want.push_back(1000+i);assert(ids()==want);
 // Held is not applied: a replica whose identity check fails is not reported.
 {AmbientPedVisuals v;std::map<uint32_t,uint64_t> hs;uint32_t n=500;bool ok=true;
  std::vector<WorldEntity> w{world[5]};
  auto t=[&](){v.tick(true,7,w,now,[&](const WorldEntity& e){hs[++n]=e.id;return n;},[&](uint32_t h,uint32_t){return ok&&hs.count(h);},[&](uint32_t,const WorldEntity&,AmbientFootMotion&){},[&](uint32_t h,uint32_t){hs.erase(h);});};
  t();assert(v.live_ids().size()==1&&v.stats().live==1);
  ok=false;t();assert(v.live_ids().empty()&&v.stats().live==0);
  // A record no longer received is not reported either, even if still held.
  ok=true;v=AmbientPedVisuals{};hs.clear();t();assert(v.live_ids().size()==1);w.clear();t();assert(v.live_ids().empty());}
 // Despawn still releases immediately; authority loss releases all.
 world[0].op=WorldDespawn;tick();assert(handles.size()==8);
 peds.tick(false,7,world,now,[&](const WorldEntity&){return 0u;},[&](uint32_t,uint32_t){return true;},[&](uint32_t,const WorldEntity&,AmbientFootMotion&){},[&](uint32_t h,uint32_t){handles.erase(h);});
 assert(handles.empty());
 std::puts("Guest replicas: nearest-first within cap, hysteresis, far handover, despawn and authority release PASS");
}
