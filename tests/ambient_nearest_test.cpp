// SPDX-License-Identifier: GPL-3.0-only
// Guest replica selection with more host records than the replica cap.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdio>
#include <map>
#include <set>
using namespace llmp_native;
int main(){
 auto now=Clock::now();AmbientPedVisuals peds;std::map<uint32_t,uint64_t> handles;uint32_t next=100;unsigned released=0;
 std::vector<WorldEntity> world;
 for(uint64_t i=0;i<20;++i){WorldEntity e{};e.id=1000+i;e.owner=7;e.kind=WorldPed;e.op=WorldSpawn;e.flags=world_host_visual_ped;e.model=5;e.x=200.f-float(i)*10.f;e.y=0;e.z=0;e.seen=now;world.push_back(e);}
 auto tick=[&](){peds.tick(true,7,world,now,[&](const WorldEntity& e){handles[++next]=e.id;return next;},[&](uint32_t h,uint32_t){return handles.count(h)!=0;},
  [&](uint32_t,const WorldEntity&,AmbientFootMotion&){return true;},[&](uint32_t h,uint32_t){handles.erase(h);++released;});};
 // Slots change hands one per tick and only beyond the 20 m hysteresis.
 auto settled=[&](float at){float farthest=0,near_out=1e9f;for(const auto& e:world){if(e.op==WorldDespawn)continue;const float d=std::abs(e.x-at);
   if(std::any_of(handles.begin(),handles.end(),[&](const auto& h){return h.second==e.id;}))farthest=std::max(farthest,d);else near_out=std::min(near_out,d);}
  return handles.size()==9&&farthest<=near_out+20.f;};
 auto ids=[&](){std::vector<uint64_t> v;for(auto& [h,id]:handles)v.push_back(id);std::sort(v.begin(),v.end());return v;};
 // Without a focus: legacy map order, nine replicas.
 tick();assert(handles.size()==9);assert(peds.stats().candidates==20&&peds.stats().live==9);
 // Guest at the origin: the nine nearest (x=10..90, ids 1011..1019) replace far ones.
 peds.focus({0,0,0,0});
 for(int i=0;i<14;++i){now+=std::chrono::milliseconds(350);for(auto& e:world)e.seen=now;tick();}
 assert(settled(0));auto want=ids();
 // A small move does not churn (hysteresis): no releases for 5 m changes.
 const auto before=released;peds.focus({5,0,0,0});for(int i=0;i<4;++i){now+=std::chrono::milliseconds(350);for(auto& e:world)e.seen=now;tick();}
 assert(released==before&&ids()==want);
 // Far move: the other end of the line takes over.
 peds.focus({200,0,0,0});for(int i=0;i<14;++i){now+=std::chrono::milliseconds(350);for(auto& e:world)e.seen=now;tick();}
 assert(settled(200));
 // Held is not applied: a replica whose identity check fails is not reported.
 {AmbientPedVisuals v;std::map<uint32_t,uint64_t> hs;uint32_t n=500;bool ok=true;
  std::vector<WorldEntity> w{world[5]};
  auto t=[&](){v.tick(true,7,w,now,[&](const WorldEntity& e){hs[++n]=e.id;return n;},[&](uint32_t h,uint32_t){return ok&&hs.count(h);},[&](uint32_t,const WorldEntity&,AmbientFootMotion&){return true;},[&](uint32_t h,uint32_t){hs.erase(h);});};
  t();assert(v.live_ids().size()==1&&v.stats().live==1);
  ok=false;t();assert(v.live_ids().empty()&&v.stats().live==0);
  // A record no longer received is not reported either, even if still held.
  ok=true;v=AmbientPedVisuals{};hs.clear();t();assert(v.live_ids().size()==1);w.clear();t();assert(v.live_ids().empty());}
 // Despawn still releases immediately; authority loss releases all.
 world[0].op=WorldDespawn;tick();assert(std::none_of(handles.begin(),handles.end(),[](const auto& h){return h.second==1000;})&&handles.size()<=9);
 peds.tick(false,7,world,now,[&](const WorldEntity&){return 0u;},[&](uint32_t,uint32_t){return true;},[&](uint32_t,const WorldEntity&,AmbientFootMotion&){return true;},[&](uint32_t h,uint32_t){handles.erase(h);});
 assert(handles.empty());
 // Domi #8103302581 (1): nine nearer failed allocations never starve a farther valid one.
 {AmbientPedVisuals v;std::map<uint32_t,uint64_t> hs;uint32_t n=900;std::vector<WorldEntity> w;
  for(uint64_t i=0;i<10;++i){WorldEntity e=world[0];e.op=WorldSpawn;e.id=5000+i;e.x=float(i);e.seen=now;w.push_back(e);}
  v.focus({0,0,0,0});
  auto t=[&](){v.tick(true,7,w,now,[&](const WorldEntity& e)->uint32_t{if(e.id<5009)return 0;hs[++n]=e.id;return n;},[&](uint32_t h,uint32_t){return hs.count(h)!=0;},
   [&](uint32_t,const WorldEntity&,AmbientFootMotion&){return true;},[&](uint32_t h,uint32_t){hs.erase(h);});};
  for(int i=0;i<3;++i){now+=std::chrono::milliseconds(350);for(auto& e:w)e.seen=now;t();}
  assert(v.live_ids()==std::vector<uint64_t>{5009});}
 // (2) a lost handle is not reported and the proving release does not delete it; (4) a no-op mover is not credited.
 {AmbientPedVisuals v;std::map<uint32_t,uint64_t> hs;uint32_t n=950;unsigned deleted=0;bool lost=false,moved=true;std::vector<WorldEntity> w{world[3]};w[0].op=WorldSpawn;w[0].seen=now;
  auto t=[&](){v.tick(true,7,w,now,[&](const WorldEntity& e){hs[++n]=e.id;return n;},[&](uint32_t h,uint32_t){return !lost&&hs.count(h);},
   [&](uint32_t,const WorldEntity&,AmbientFootMotion&){return moved;},[&](uint32_t h,uint32_t){if(lost||!hs.count(h))return;hs.erase(h);++deleted;});};
  t();assert(v.live_ids().size()==1);
  moved=false;t();assert(v.live_ids().empty()&&v.stats().live==0);moved=true;
  lost=true;t();assert(v.live_ids().empty()&&deleted==0);
  // Authority loss with the handle unproven: forgotten, not deleted.
  v.tick(false,7,w,now,[&](const WorldEntity&){return 0u;},[&](uint32_t,uint32_t){return false;},[&](uint32_t,const WorldEntity&,AmbientFootMotion&){return true;},[&](uint32_t h,uint32_t){if(lost||!hs.count(h))return;hs.erase(h);++deleted;});
  assert(deleted==0);}
 // Eviction goes through the proving release: recycled handles are not deleted.
 {AmbientPedVisuals v;std::map<uint32_t,uint64_t> hs;uint32_t n=1000;unsigned deleted=0;std::set<uint32_t> foreign;std::vector<WorldEntity> w;
  for(uint64_t i=0;i<9;++i){WorldEntity e=world[0];e.op=WorldSpawn;e.id=6000+i;e.x=200.f+float(i);e.seen=now;w.push_back(e);}
  auto t=[&](){v.tick(true,7,w,now,[&](const WorldEntity& e){hs[++n]=e.id;return n;},[&](uint32_t h,uint32_t){return hs.count(h)&&!foreign.count(h);},
   [&](uint32_t,const WorldEntity&,AmbientFootMotion&){return true;},[&](uint32_t h,uint32_t){if(foreign.count(h))return;hs.erase(h);++deleted;});};
  v.focus({0,0,0,0});t();assert(v.live_ids().size()==9);
  for(auto& [h,id]:hs)foreign.insert(h); // the game recycled all nine handles
  for(uint64_t i=0;i<9;++i){WorldEntity e=world[0];e.op=WorldSpawn;e.id=7000+i;e.x=float(i);e.seen=now;w.push_back(e);}
  now+=std::chrono::milliseconds(350);for(auto& e:w)e.seen=now;t();assert(deleted==0);}
 // (3) A newer complete cut retiring nine records frees their slots in the same tick.
 {AmbientPedVisuals v;std::map<uint32_t,uint64_t> hs;uint32_t n=1100;std::vector<WorldEntity> w;
  for(uint64_t i=0;i<9;++i){WorldEntity e=world[0];e.op=WorldSpawn;e.id=8000+i;e.x=float(i);e.seen=now;w.push_back(e);}
  auto t=[&](){v.tick(true,7,w,now,[&](const WorldEntity& e){hs[++n]=e.id;return n;},[&](uint32_t h,uint32_t){return hs.count(h)!=0;},
   [&](uint32_t,const WorldEntity&,AmbientFootMotion&){return true;},[&](uint32_t h,uint32_t){hs.erase(h);});};
  v.focus({0,0,0,0});t();assert(v.live_ids().size()==9);
  for(auto& e:w)e.op=WorldDespawn;
  for(uint64_t i=0;i<9;++i){WorldEntity e=world[0];e.op=WorldSpawn;e.id=9000+i;e.x=float(i)+.5f;e.seen=now;w.push_back(e);}
  t();const auto ids=v.live_ids();assert(ids.size()==9&&ids.front()==9000);}
 // Domi #8104115136: 111 uncreatable nearer records never starve the last one.
 {AmbientPedVisuals v;std::map<uint32_t,uint64_t> hs;uint32_t n=1200;std::vector<WorldEntity> w;
  for(uint64_t i=0;i<112;++i){WorldEntity e=world[1];e.id=20000+i;e.x=float(i);e.seen=now;w.push_back(e);}
  v.focus({0,0,0,0});
  v.tick(true,7,w,now,[&](const WorldEntity& e)->uint32_t{if(e.id!=20111)return 0;hs[++n]=e.id;return n;},[&](uint32_t h,uint32_t){return hs.count(h)!=0;},
   [&](uint32_t,const WorldEntity&,AmbientFootMotion&){return true;},[&](uint32_t h,uint32_t){hs.erase(h);});
  assert(v.live_ids()==std::vector<uint64_t>{20111});}
 // Nine uncreatable nearest records never cost a live farther replica; once
 // one becomes creatable it replaces exactly one.
 {AmbientPedVisuals v;std::map<uint32_t,uint64_t> hs;uint32_t n=1400;unsigned created=0,deleted=0;bool near_ok=false;std::vector<WorldEntity> w;
  for(uint64_t i=0;i<9;++i){WorldEntity e=world[1];e.id=30000+i;e.x=float(i);e.seen=now;w.push_back(e);}
  for(uint64_t i=0;i<9;++i){WorldEntity e=world[1];e.id=31000+i;e.x=100.f+float(i);e.seen=now;w.push_back(e);}
  v.focus({0,0,0,0});
  auto t=[&](){v.tick(true,7,w,now,[&](const WorldEntity& e)->uint32_t{if(e.id<31000&&!near_ok)return 0;++created;hs[++n]=e.id;return n;},[&](uint32_t h,uint32_t){return hs.count(h)!=0;},
   [&](uint32_t,const WorldEntity&,AmbientFootMotion&){return true;},[&](uint32_t h,uint32_t){hs.erase(h);++deleted;});assert(hs.size()<=9);};
  for(int i=0;i<60;++i){now+=std::chrono::milliseconds(50);for(auto& e:w)e.seen=now;t();}
  assert(created==9&&deleted==0&&v.live_ids().size()==9);
  near_ok=true;for(int i=0;i<400;++i){now+=std::chrono::milliseconds(50);for(auto& e:w)e.seen=now;t();}
  assert(created==18&&deleted==9&&v.live_ids().back()==30008);}
 // Handle lost during the move itself: position alone is no credit.
 {AmbientPedVisuals v;bool alive=true;std::vector<WorldEntity> w{world[1]};w[0].seen=now;
  v.tick(true,7,w,now,[&](const WorldEntity&){return 77u;},[&](uint32_t,uint32_t){return alive;},
   [&](uint32_t,const WorldEntity&,AmbientFootMotion&){alive=false;return true;},[](uint32_t,uint32_t){});
  assert(v.verified_records().empty());}
 // A newer proven cut that omits a record frees it in that tick, without a tombstone.
 {AmbientPedVisuals v;std::map<uint32_t,uint64_t> hs;uint32_t n=1600;std::vector<WorldEntity> w{world[1],world[2]};w[0].seen=w[1].seen=now;
  auto t=[&](){v.tick(true,7,w,now,[&](const WorldEntity& e){hs[++n]=e.id;return n;},[&](uint32_t h,uint32_t){return hs.count(h)!=0;},[&](uint32_t,const WorldEntity&,AmbientFootMotion&){return true;},[&](uint32_t h,uint32_t){hs.erase(h);});};
  v.members(std::nullopt);t();assert(hs.size()==2);
  v.members(std::vector<uint64_t>{w[1].id});t();assert(hs.size()==1&&v.live_ids()==std::vector<uint64_t>{w[1].id});}
 // Domi #8104642325: x10 -> x20 moves smoothly; the intermediate frame is
 // correctly placed but is not the record, so it is not credited until reached.
 {AmbientPedVisuals v;float placed=0;std::vector<WorldEntity> w{world[1]};w[0].x=10.f;w[0].seen=now;
  auto t=[&](){v.tick(true,7,w,now,[&](const WorldEntity&){return 78u;},[&](uint32_t,uint32_t){return true;},
   [&](uint32_t,const WorldEntity& f,AmbientFootMotion&){placed=f.x;return true;},[](uint32_t,uint32_t){});};
  t();assert(v.verified_records().size()==1);
  w[0].x=20.f;now+=std::chrono::milliseconds(16);w[0].seen=now;t();
  assert(placed<17.f&&v.verified_records().empty());
  for(int i=0;i<120;++i){now+=std::chrono::milliseconds(16);w[0].seen=now;t();}
  assert(std::abs(placed-20.f)<=3.f&&v.verified_records().size()==1&&v.verified_records()[0].x==20.f);}
 std::puts("Guest replicas: nearest-first within cap, hysteresis, far handover, despawn and authority release PASS");
}
