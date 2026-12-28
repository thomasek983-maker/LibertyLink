#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compile the actual Windows registry + pre-tick migration/create blocks with inert native readbacks."""
from pathlib import Path
import os,subprocess,tempfile
R=Path(__file__).resolve().parents[1]
s=(R/'game-client/native_crossplay.inc').read_text()
a=s.index('// BEGIN WINDOWS CANONICAL NATIVE REGISTRY');b=s.index('// END WINDOWS CANONICAL NATIVE REGISTRY',a);helper=s[a:b]
a=s.index('  const auto canonical_vehicle_empty=');b=s.index('  if(car_natives)parked_visuals.tick',a);migration=s[a:b]
a=s.index('      const auto row=canonical_identity.world(e.id,WorldVehicle);');b=s.index('      if(!guest_vehicle_allocations.room()||guest_vehicle_allocations.blocked(e.id))',a);adopt=s[a:b]
cpp=r'''
#include "llmp_native_net.h"
#include <cassert>
#include <cstdio>
using namespace llmp_native;using namespace std::chrono_literals;
'''+helper+r'''
namespace n {using Vehicle=uint32_t;}
struct FakeVisuals{uint64_t id=10;uint32_t h=0x201;unsigned detaches=0,attaches=0;uint32_t verified_vehicle_handle(uint64_t a)const{return a==id?h:0;}
 uint64_t vehicle_scope(uint32_t v,uint32_t,Pose)const{return v==h?id:0;}uint32_t detach(uint64_t a){if(a!=id||!h)return 0;auto v=h;h=0;++detaches;return v;}bool attach(uint64_t a,uint32_t v,Pose){if(a!=id||h)return false;h=v;++attaches;return true;}};
struct FakeSource{bool applies(const WorldEntity&,Clock::time_point)const{return true;}};
struct FakeClient{WorldEntity e{};uint64_t identity()const{return 99;}FakeSource host_vehicle_visual_source(Clock::time_point)const{return {};}const WorldEntity* world_entity(uint64_t v)const{return e.id==v?&e:nullptr;}};
struct Forget{unsigned n=0;void forget(uint32_t){++n;}};
struct Case{WindowsCanonicalIdentity canonical_identity;AmbientVehicleAllocations guest_vehicle_allocations;FakeVisuals parked_visuals;FakeClient client;Forget traffic_drivers,traffic_passengers;bool canonical_enabled=true,car_natives=true,parked_allowed=true,connected=true,occupied=false,foreign=false,unknown=false;unsigned capacity=1,occupant_seat=1;HostStoryState parked_story{1,1,false,{}};Clock::time_point now=Clock::now();EntityPoolCut cut{};uint32_t model=model_hash("futo");
 Case(){cut.failure=PoolFailure::None;cut.pool=0x10000;cut.objects=0x20000;cut.flags=0x30000;cut.count=8;cut.entry=256;auto before=cut;cut.handles={0x201};assert(guest_vehicle_allocations.birth(10,0x201,model,before,cut,now));frame(10,1);auto row=canonical_identity.world(10,WorldVehicle);assert(row&&canonical_identity.birth(*row,0x201,EntityPoolReader::identity(cut),now));}
 HostIdentityProjection project(uint64_t id,uint32_t commit,uint64_t scope=1){return {9,scope,1,commit,{{7,id,model,0,WorldVehicle,255}}};}
 void frame(uint64_t id,uint32_t commit,uint64_t scope=1,bool ready=true){canonical_identity.frame(canonical_enabled,ready,project(id,commit,scope),now,[&](uint8_t,uint32_t h,EntityPoolLayout pool){return cut.complete()&&(EntityPoolReader::identity(cut)!=pool||!cut.contains(h));});client.e={};client.e.id=id;client.e.owner=scope;client.e.model=model;client.e.kind=WorldVehicle;client.e.op=WorldSpawn;client.e.x=1;client.e.y=2;client.e.z=3;client.e.heading=4;client.e.seen=now;}
 void migrate(){auto guest_vehicle_cut=[&](){return cut;};auto guest_vehicle_unchanged=[&](const EntityPoolCut& c){return EntityPoolReader::identity(c)==EntityPoolReader::identity(cut)&&c.handles==cut.handles;};auto parked_vehicle_free=[&](uint32_t h,uint32_t m){return !foreign&&h==0x201&&m==model;};auto parked_vehicle_position=[](uint32_t){return Pose{1,2,3,4};};auto raw_seats=[&](n::Vehicle){return capacity;};auto traffic_seat_read=[&](uint32_t,uint8_t seat)->std::optional<uint32_t>{if(unknown&&seat==1)return {};return occupied&&seat==occupant_seat?77u:0u;};
'''+migration+r'''
 }
 AmbientVehicleAllocation allocate(const WorldEntity& e){auto guest_vehicle_cut=[&](){return cut;};auto guest_vehicle_unchanged=[&](const EntityPoolCut& c){return EntityPoolReader::identity(c)==EntityPoolReader::identity(cut)&&c.handles==cut.handles;};auto parked_vehicle_free=[&](uint32_t h,uint32_t m){return !foreign&&h==0x201&&m==model;};auto parked_vehicle_position=[](uint32_t){return Pose{1,2,3,4};};auto canonical_vehicle_empty=[&](uint32_t){return !occupied;};
'''+adopt+r'''
 return {999u,false}; // synthetic old allocation path; should never run for the same token
 }
};
int main(){
 {Case c;c.now+=100ms;c.frame(11,2);c.migrate();assert(c.traffic_drivers.n==1&&c.traffic_passengers.n==1&&c.parked_visuals.detaches==1&&c.canonical_identity.has_staged(11)&&!c.guest_vehicle_allocations.matches_id(0x201,10,c.model,c.cut,c.now));auto result=c.allocate(c.client.e);assert(result.handle==0x201&&!result.abandoned&&!result.deferred);assert(c.guest_vehicle_allocations.matches_id(0x201,11,c.model,c.cut,c.now));assert(!c.canonical_identity.has_staged(11));assert(!c.allocate(c.client.e).handle);}
 for(int which:{0,1,2,3,4,5,6}){Case c;if(which==0)c.occupied=true;if(which==1)c.foreign=true;if(which==2)c.now+=300ms;if(which==3)c.canonical_enabled=false;if(which==4)c.unknown=true;if(which==5){c.occupied=true;c.occupant_seat=0;}if(which==6)c.capacity=9;c.now+=10ms;c.frame(11,2);c.migrate();assert(!c.parked_visuals.detaches&&!c.traffic_drivers.n&&!c.traffic_passengers.n);if(which!=2)assert(c.guest_vehicle_allocations.matches_id(0x201,10,c.model,c.cut,c.now));if(which!=3)assert(!c.allocate(c.client.e).handle);}
 // New authority cannot adopt a handle from previous scope. Missing current
 // cut cannot authorize a new allocation; a complete disappearance may clear it.
 {Case c;c.now+=20ms;c.frame(11,2,2);c.migrate();assert(!c.parked_visuals.detaches&&!c.allocate(c.client.e).handle);c.cut.handles.clear();c.frame(11,3,2);assert(c.canonical_identity.ready());}
 // Foot-to-seat same stable token: no second ped until actual old allocation
 // disappears. This is deliberately not false native witness migration.
 {WindowsCanonicalIdentity reg;auto t=Clock::now();EntityPoolLayout pool{1,2,3,4,5};HostIdentityRow foot{40,100,0x123456,0,WorldPed,255},seat{40,101,0x123456,8,WorldPed,0};HostIdentityProjection p{9,1,1,1,{foot}};reg.frame(true,true,p,t,[](auto...){return false;});assert(reg.birth(foot,88,pool,t));p.commit=2;p.rows={seat};reg.frame(true,true,p,t+10ms,[](auto...){return false;});assert(!reg.can_birth(seat));reg.frame(true,true,p,t+20ms,[](auto...){return true;});assert(reg.can_birth(seat)&&reg.birth(seat,99,pool,t+20ms));}
 {WindowsCanonicalIdentity reg;auto t=Clock::now();EntityPoolLayout pool{1,2,3,4,5};HostIdentityProjection p{9,1,1,1,{}};for(uint64_t i=1;i<=257;++i)p.rows.push_back({i,1000+i,0x123456,0,WorldPed,255});reg.frame(true,true,p,t,[](auto...){return false;});for(uint32_t i=1;i<=256;++i)assert(reg.birth(p.rows[i-1],100+i,pool,t));assert(!reg.can_birth(p.rows.back()));reg.frame(true,false,p,t,[](auto...){return false;});assert(!reg.ready());}
 // Correct existing LLV3 native rebind only, then explicit applied receipt
 // and strictly newer canonical projection: old scoped handle transfers once.
 {Case c;HostCarReturnBinding b{};b.inc=9;b.host=1;b.guest=99;b.old_id=10;b.new_id=12;b.epoch=1;b.seq=7;b.cut=3;b.model=c.model;b.driver_instance=44;
 c.now+=100ms;c.canonical_identity.note_return(0x201,EntityPoolReader::identity(c.cut),b);c.frame(12,3);HostIdentityTransferReceipt t{};t.inc=b.inc;t.host=b.host;t.guest=b.guest;t.old_id=b.old_id;t.new_id=b.new_id;t.token=7;t.epoch=b.epoch;t.claim=b.seq;t.model=b.model;t.instance=b.driver_instance;t.after_cut=3;t.state=host_car_applied;t.seen=c.now;
 auto read=[](uint32_t h,EntityPoolLayout){return h==0x201;};assert(!c.canonical_identity.complete_return(t,c.now,read));c.frame(12,4);auto wrong=t;wrong.inc++;assert(!c.canonical_identity.complete_return(wrong,c.now,read));wrong=t;wrong.instance++;assert(!c.canonical_identity.complete_return(wrong,c.now,read));assert(!c.canonical_identity.complete_return(t,c.now,[](auto...){return false;}));assert(c.canonical_identity.complete_return(t,c.now,read));assert(!c.canonical_identity.complete_return(t,c.now,read));}
 assert(!windows_canonical_identity_enabled());std::puts("Windows canonical actual extracted frame: same verified empty mirror handle rekey/consume once; occupied, foreign, stale, disabled, scope, ped duplicate and exact LLV3 receipt guards PASS");
}
'''
with tempfile.TemporaryDirectory() as d:
 p=Path(d)/'canonical.cpp';p.write_text(cpp);exe=Path(d)/'canonical';env=dict(os.environ);env.pop('LLMP_TEST_WINDOWS_CANONICAL_IDENTITY',None)
 subprocess.run([os.environ.get('CXX','g++'),'-std=c++20','-pthread','-I'+str(R/'game-adapters/liberty-pro-max'),str(p),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True,env=env)
