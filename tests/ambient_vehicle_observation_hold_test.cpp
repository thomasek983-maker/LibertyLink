// SPDX-License-Identifier: GPL-3.0-only
// Actual registry + replica controller; synthetic local native callbacks only.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <map>
using namespace llmp_native;using namespace std::chrono_literals;
#ifdef LEGACY_CONTROL
struct Source {uint64_t self=2,inc=3,host=1;uint32_t epoch=1;std::optional<std::vector<uint64_t>> members;std::vector<uint64_t> current;};
#else
using Source=AmbientVehicleSource;
#endif
struct Harness {
 Clock::time_point now=Clock::now();AmbientVehicleVisuals visual;AmbientVehicleAllocations allocation;
 Source source{2,3,1,1};EntityPoolCut base;std::map<uint32_t,WorldEntity> owned;
 unsigned slot=1,creates=0,moves=0,releases=0,deletes=0,abandons=0,reads=0;
 bool readable=true,occupied=false,one_unknown=false;
 Harness(size_t cap=4){base.failure=PoolFailure::None;base.pool=0x10000;base.objects=0x20000;base.flags=0x30000;base.count=128;base.entry=0x100;base.handles={0x101};visual.capacity(cap);}
 WorldEntity record(uint64_t id){WorldEntity e{};e.id=id;e.owner=source.host;e.kind=WorldVehicle;e.op=WorldSpawn;e.model=car_hash(1);e.x=10+float(id%10);e.y=20;e.z=5;e.seen=now;return e;}
 EntityPoolCut cut(){auto c=base;for(auto& [h,e]:owned)c.handles.push_back(h);return c;}
 Pose pos(uint32_t h){const auto& e=owned.at(h);return {e.x,e.y,e.z,e.heading};}
 bool read(uint32_t h,uint32_t model,AmbientVehicleWitness& w){
  ++reads;if(!owned.count(h)||!allocation.verify(h,model,cut(),now))return false;
  if(one_unknown){one_unknown=false;return false;} // deliberately does NOT invalidate ledger: controller must abandon
  return readable&&!occupied&&w.matches(pos(h));
 }
 void step(std::vector<WorldEntity> world,std::vector<uint64_t> current={},std::optional<std::vector<uint64_t>> members={},std::chrono::milliseconds dt=50ms,bool allowed=true){
  now+=dt;source.current=std::move(current);source.members=std::move(members);allocation.prune(cut());
#ifdef LEGACY_CONTROL
  visual.members(source.members);
#else
  visual.vehicle_source(source);
#endif
  auto create=[&](const WorldEntity& e)->AmbientVehicleAllocation{
   if(!allocation.room()||allocation.blocked(e.id))return {};auto before=cut();auto h=(++slot<<8)|1;owned[h]=e;++creates;
   assert(allocation.birth(e.id,h,e.model,before,cut(),now));return {h,false};
  };
  auto usable=[&](uint32_t h,uint32_t m,AmbientVehicleWitness& w){return read(h,m,w);};
  auto move=[&](uint32_t h,const WorldEntity& e,AmbientVehicleWitness& w){if(!read(h,e.model,w))return false;++moves;owned[h]=e;return w.observe_move({e.x,e.y,e.z,e.heading},pos(h));};
  auto release=[&](uint32_t h,uint32_t m,const AmbientVehicleWitness& w){
   ++releases;AmbientVehicleReleaseGuard guard{allocation,h};
   if(!owned.count(h)||!allocation.verify(h,m,cut(),now)||!readable||occupied||!w.matches(pos(h)))return;
   ++deletes;owned.erase(h);
  };
  auto abandon=[&](uint32_t h){++abandons;allocation.abandon(h);};
#ifdef LEGACY_CONTROL
  visual.tick(allowed,source.host,world,now,create,usable,move,release);
#else
  visual.tick(allowed,source.host,world,now,create,usable,move,release,abandon);
#endif
 }
 void fresh(std::vector<WorldEntity> world,std::chrono::milliseconds dt=50ms){
  std::vector<uint64_t> ids;for(auto& e:world){e.seen=now+dt;ids.push_back(e.id);}std::sort(ids.begin(),ids.end());step(world,ids,ids,dt);
 }
};
int main(){
 {Harness h;auto e=h.record(10);h.fresh({e});assert(h.creates==1&&h.moves==1&&h.visual.stats().live==1);
  const auto moves=h.moves,reads=h.reads;
  for(unsigned i=0;i<20;++i){e.seen=h.now+50ms;h.step({e},{},{});assert(h.creates==1&&h.moves==moves&&h.deletes==0&&h.visual.stats().live==0&&h.visual.verified_records().empty()&&h.visual.placed_ids().empty());}
  assert(h.reads>=reads+20&&h.owned.size()==1);
  h.fresh({e});assert(h.creates==1&&h.moves==moves+1&&h.visual.stats().live==1);
  // A true bound removal can delete exactly once with current full local proof.
  h.step({}, {},std::vector<uint64_t>{});assert(h.deletes==1&&h.owned.empty());
 }
 {Harness h;auto e=h.record(10);h.fresh({e});
  // No records and no bound cut. Continue ONLY readback until actual expiry.
  for(unsigned i=0;i<58;++i){h.step({}, {},{},50ms);assert(h.moves==1&&h.creates==1&&h.deletes==0&&h.visual.stats().live==0);}
  h.step({}, {},{},100ms);assert(h.deletes==1&&h.owned.empty());
 }
 {Harness h;auto e=h.record(10);h.fresh({e});h.one_unknown=true;
  // A same-frame second read would succeed and remove this car. Must not release.
  h.step({}, {},{});assert(h.abandons==1&&h.releases==0&&h.deletes==0&&h.owned.size()==1);
  h.fresh({e});assert(h.creates==1&&h.moves==1&&h.visual.stats().live==0);
  h.owned.clear();h.step({}, {},{},3100ms);h.fresh({e});assert(h.creates==2);
 }
 {Harness h;auto e=h.record(10);h.fresh({e});h.occupied=true;
  h.step({}, {},{});assert(h.abandons==1&&h.releases==0&&h.deletes==0&&h.owned.size()==1);
 }
 {Harness h;auto e=h.record(10);h.fresh({e});h.step({}, {},{},250ms);assert(h.abandons==0&&h.owned.size()==1);
  h.step({}, {},{},251ms);assert(h.abandons==1&&h.releases==0&&h.deletes==0&&h.owned.size()==1);
 }
 {Harness h;auto e=h.record(10);h.fresh({e});h.step({}, {},{},50ms);h.one_unknown=true;
  // Real withdrawal of an already held car after invalid local proof: no release.
  h.step({}, {},std::vector<uint64_t>{});assert(h.abandons==1&&h.releases==0&&h.deletes==0);
 }
#ifndef LEGACY_CONTROL
 {Harness h(32);std::vector<WorldEntity> world;for(unsigned i=0;i<32;++i)world.push_back(h.record(100+i));h.fresh(world);
  for(unsigned gen=0;gen<5;++gen){++h.source.host;++h.source.epoch;world.clear();for(unsigned i=0;i<32;++i)world.push_back(h.record(1000*(gen+1)+i));h.fresh(world,600ms);assert(h.allocation.tracked()<=64&&h.allocation.lost()<=64&&h.owned.size()<=64&&h.deletes==0);}
  assert(h.allocation.tracked()==64&&h.allocation.lost()==64&&!h.allocation.room()&&h.creates==64);
  h.owned.clear();++h.source.epoch;world.clear();for(unsigned i=0;i<32;++i)world.push_back(h.record(9990+i));h.fresh(world);assert(h.creates==96&&h.allocation.tracked()==32);
 }
 {Harness h(40);auto before=h.cut();for(unsigned i=0;i<63;++i){auto e=h.record(i+1);uint32_t handle=(++h.slot<<8)|1;h.owned[handle]=e;assert(h.allocation.birth(e.id,handle,e.model,before,h.cut(),h.now));h.allocation.abandon(handle);before=h.cut();}
  auto e=h.record(70);uint32_t handle=(++h.slot<<8)|1;h.owned[handle]=e;assert(h.allocation.birth(e.id,handle,e.model,before,h.cut(),h.now));assert(!h.allocation.room());
  // Witnessed LLV3 rebind is not a new allocation and still works at cap.
  assert(h.allocation.rebind(handle,71,e.model,h.cut(),h.now+50ms)&&!h.allocation.blocked(70)&&h.allocation.blocked(71));
  h.allocation.abandon(handle);assert(h.allocation.lost()==64);
 }
#endif
 std::puts("Vehicle stale source hold, current withdrawal, same-frame invalid reread veto, 250ms wall, repeated host gap hard64 and witnessed rebind PASS");
}
