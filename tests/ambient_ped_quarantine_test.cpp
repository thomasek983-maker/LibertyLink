// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdio>
#include <map>
using namespace llmp_native;using namespace std::chrono_literals;
int main(){auto now=Clock::now();AmbientPedVisuals visual;visual.capacity(2);WorldEntity record{};record.id=100;record.owner=1;record.kind=WorldPed;record.op=WorldSpawn;record.flags=world_host_visual_ped;record.model=42;record.x=100;record.y=100;record.z=5;
 bool readable=true,active=true,present=false,abandon_create=false,foreign=false;uint32_t handle=0x201,created=0,deleted=0;EntityPoolCut before;before.failure=PoolFailure::None;before.pool=0x10000;before.objects=0x20000;before.flags=0x30000;before.count=8;before.entry=0x100;before.handles={0x101};
 auto proof=[&](){return readable&&present&&!foreign?AmbientPedProof{EntityPoolReader::identity(before),handle,42,{100,100,5,0},false}:AmbientPedProof{};};
 auto make=[&](const WorldEntity& e){++created;present=true;foreign=false;auto after=before;after.handles.push_back(handle);AmbientPedWitness w;if(abandon_create)return AmbientPedAllocation{handle,true,w};assert(w.allocate(e.id,before,after,proof(),{e.x,e.y,e.z,e.heading},now));return AmbientPedAllocation{handle,false,w};};
 auto usable=[&](uint32_t,uint32_t,AmbientPedWitness& w){return w.matches(proof(),now);};auto move=[&](uint32_t,const WorldEntity& e,AmbientFootMotion&,AmbientPedWitness& w){return w.moved(e.id,proof(),{e.x,e.y,e.z,e.heading},now);};
 auto release=[&](uint32_t,uint32_t,AmbientPedWitness& w,bool suspend){if(!readable)return AmbientPedRetirement::Hold;if(!present||foreign)return AmbientPedRetirement::Gone;if(!w.matches(proof(),now))return AmbientPedRetirement::Hold;if(suspend)return AmbientPedRetirement::Resume;if(!active||!w.retirement_due(now))return AmbientPedRetirement::Hold;++deleted;present=false;return AmbientPedRetirement::Gone;};
 auto tick=[&](bool allowed,auto dt){now+=dt;record.seen=now;visual.tick(allowed,1,{record},now,make,usable,move,release);};
 tick(true,1ms);assert(created==1&&visual.stats().live==1);
 active=false;tick(false,50ms);assert(created==1&&deleted==0&&visual.stats().quarantined==1&&visual.uses(handle));tick(false,100ms);active=true;tick(true,100ms);assert(created==1&&deleted==0&&visual.stats().live==1&&!visual.stats().quarantined);
 // No proof during a long loading gap; the old raw handle cannot be reused or
 // duplicated even when it returns with its former model and position.
 active=false;readable=false;tick(false,100ms);tick(false,500ms);active=true;readable=true;tick(true,50ms);assert(created==1&&deleted==0&&visual.stats().quarantined==1&&visual.stats().live==0);tick(true,500ms);assert(created==1&&deleted==0);
 present=false;handle++;tick(true,50ms);assert(created==2&&deleted==0&&visual.stats().live==1);
 // A genuine withdrawal during suspension retires rather than resumes; native
 // delete happens only after active proof returns, not while control is lost.
 active=false;record.op=WorldDespawn;tick(false,50ms);assert(deleted==0&&visual.stats().quarantined==1);active=true;tick(true,50ms);assert(deleted==1&&visual.stats().quarantined==0);
 // An uncertain nonzero CREATE result cannot be repeated after suspension.
 record.id=101;record.op=WorldSpawn;handle++;abandon_create=true;tick(true,50ms);assert(created==3&&visual.stats().quarantined==1);tick(false,100ms);tick(true,100ms);assert(created==3&&deleted==1);
 foreign=true;handle++;abandon_create=false;present=false;tick(true,100ms); // definitive foreign/absent clears quarantine; next record can be newly allocated
 assert(created==4&&deleted==1);
 // Capacity preference may create at most one speculative replacement. If
 // the old ped's exact retirement cannot be confirmed, quarantine still
 // owns that allocation, preventing further swaps or a duplicate source ID.
 {AmbientPedVisuals v;v.capacity(1);v.focus({0,100,5,0});std::map<uint32_t,WorldEntity> owned;uint32_t h=0x500,old_handle=0;unsigned creates=0,releases=0;bool hold=true;
  WorldEntity a=record,b=record,c=record;a.id=900;a.x=100;a.op=WorldSpawn;b.id=901;b.x=50;b.op=WorldSpawn;c.id=902;c.x=1;c.op=WorldSpawn;
  auto cut=[&](){auto q=before;q.handles={0x101};for(const auto& [id,e]:owned)q.handles.push_back(id);return q;};
  auto proof=[&](uint32_t id){const auto it=owned.find(id);return it==owned.end()?AmbientPedProof{}:AmbientPedProof{EntityPoolReader::identity(before),id,it->second.model,{it->second.x,it->second.y,it->second.z,it->second.heading},false};};
  auto t=[&](bool third){now+=50ms;a.seen=b.seen=c.seen=now;std::vector<WorldEntity> world{a,b};if(third)world.push_back(c);v.members(third?std::optional{std::vector<uint64_t>{a.id,b.id,c.id}}:std::optional{std::vector<uint64_t>{a.id,b.id}});
   v.tick(true,1,world,now,[&](const WorldEntity& e){const auto prior=cut();const auto id=++h;owned[id]=e;++creates;AmbientPedWitness w;assert(w.allocate(e.id,prior,cut(),proof(id),{e.x,e.y,e.z,e.heading},now));return AmbientPedAllocation{id,false,w};},[&](uint32_t id,uint32_t,AmbientPedWitness& w){return w.matches(proof(id),now);},[&](uint32_t id,const WorldEntity& e,AmbientFootMotion&,AmbientPedWitness& w){return w.moved(e.id,proof(id),{e.x,e.y,e.z,e.heading},now);},[&](uint32_t id,uint32_t,AmbientPedWitness& w,bool suspend){if(!owned.count(id))return AmbientPedRetirement::Gone;if(!w.matches(proof(id),now))return AmbientPedRetirement::Hold;if(suspend)return AmbientPedRetirement::Resume;if(id==old_handle&&hold)return AmbientPedRetirement::Hold;++releases;owned.erase(id);return AmbientPedRetirement::Gone;});};
  // Initially only the far record exists; make the nearer record eligible
  // after the initial slot is genuinely occupied.
  const auto saved=b.op;b.op=WorldDespawn;t(false);b.op=saved;old_handle=owned.begin()->first;assert(creates==1&&v.live_ids()==std::vector<uint64_t>{a.id});
  for(int i=0;i<8;++i)t(false);assert(creates==2&&releases==0&&v.stats().quarantined==1&&v.uses(old_handle)&&v.live_ids()==std::vector<uint64_t>{b.id});
  for(int i=0;i<30;++i)t(true);assert(creates==2&&releases==0&&v.stats().quarantined==1&&v.uses(old_handle));
  // Only disappearance proof clears old quarantine; not elapsed time or a
  // newly closer candidate. The valid nearer candidate can now win normally.
  owned.erase(old_handle);hold=false;for(int i=0;i<10;++i)t(true);assert(creates==3&&releases==1&&v.stats().quarantined==0&&v.live_ids()==std::vector<uint64_t>{c.id});}
 std::puts("Ambient ped control-loss resume, long-gap quarantine, terminal retirement and uncertain CREATE no duplicate PASS");}
