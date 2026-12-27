// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdio>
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
 assert(created==4&&deleted==1);std::puts("Ambient ped control-loss resume, long-gap quarantine, terminal retirement and uncertain CREATE no duplicate PASS");}
