#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Actual guest LLV3 rebind/place lambdas; mocked native scene and pool only."""
import os
from pathlib import Path
import subprocess
import tempfile
ROOT=Path(os.environ.get('LLMP_FIXTURE_ROOT', Path(__file__).resolve().parents[1]))
common=r'''
#include "llmp_host_car.h"
#include <functional>
#include <cassert>
#include <cstdio>
using namespace llmp_native;
const uint32_t test_model=model_hash("futo");
int writes=0,flip=0,gate_reads=0,fail_gate_at=0,cut_reads=0,fail_cut_at=0;bool occupied=false,alive=true,identity=true,scene=true,local_in_car=false,record_ready=true,pool_same=true;
auto now=Clock::now();Pose at{100,100,5,0},target{105,101,5,90};
void mutate(){++writes;if(writes==flip)occupied=true;}
constexpr unsigned car_move=1,SET_CAR_HEADING=2,car_freeze=3,car_collision=4,SET_CAR_CAN_BE_DAMAGED=5,IS_CHAR_IN_ANY_CAR=6,GET_CAR_CHAR_IS_USING=7;
int context=0;int* g_c=&context;namespace natives{bool Find(int&,unsigned){return true;}}
struct Local {uint32_t ped=1;} g;int me=1;
uint32_t Bits(float f){uint32_t b;std::memcpy(&b,&f,4);return b;}
float Float(uint32_t b){float f;std::memcpy(&f,&b,4);return f;}
bool B(unsigned,std::initializer_list<unsigned>){return local_in_car;}
unsigned N(unsigned h,std::initializer_list<unsigned> args){auto p=args.begin();if(h==car_move){at.x=Float(p[1]);at.y=Float(p[2]);at.z=Float(p[3]);}if(h==SET_CAR_HEADING)at.h=Float(p[1]);mutate();return 0;}
namespace n {
 struct V{float x,y,z;};
 bool IsCharInAnyCar(int){return local_in_car;}
 bool handler(unsigned){return true;} uint32_t StoreCarCharIsInNoSave(int){return local_in_car?77u:0u;}
 void SetCarCoordinatesNoOffset(uint32_t,V p){at.x=p.x;at.y=p.y;at.z=p.z;mutate();}
 void invoke(unsigned,uint32_t,float h){at.h=h;mutate();}
 void FreezeCarPosition(uint32_t,bool){mutate();}
 void SetCarCollision(uint32_t,bool){mutate();}
 void SetCarCanBeDamaged(uint32_t,bool){mutate();}
}
EntityPoolCut cut(bool has=true){EntityPoolCut c;c.failure=PoolFailure::None;c.pool=100;c.objects=200;c.flags=300;c.count=4;c.entry=256;if(has)c.handles.push_back(77);return c;}
struct C{
 WorldEntity record{}; std::optional<HostCarReturnBinding> binding;uint8_t reply=0;uint32_t seq=0,applied=0,failed=0;
 bool connected(Clock::time_point)const{return true;}
 bool host_car_return_capable(Clock::time_point)const{return true;}
 uint64_t identity()const{return 7;}
 HostStoryState story(Clock::time_point)const{return {9,3,false,{}};}
 HostWorldObservation host_world_status(Clock::time_point)const{HostWorldObservation s{};s.incarnation=11;return s;}
 uint32_t next_host_car_seq(){return ++seq;}
 bool send_host_car(uint64_t,uint32_t,uint8_t,Clock::time_point,bool){return true;}
 uint8_t host_car_answer(uint64_t,uint32_t,Clock::time_point,bool)const{return reply;}
 std::optional<HostCarReturnBinding> host_car_return_binding(uint64_t,uint32_t,Clock::time_point)const{return binding;}
 std::optional<WorldEntity> host_car_return_record(const HostCarReturnBinding&,Clock::time_point){if(!record_ready)return {};return record;}
 bool acknowledge_host_car_return(const HostCarReturnBinding&,bool ok,Clock::time_point){if(ok)++applied;else ++failed;return true;}
} client;
struct Visual{WorldEntity e{};std::optional<WorldEntity> nearest_parked(Pose,float){return e;}
 uint32_t detach(uint64_t id){assert(e.id==id);return 77;}
 bool attach(uint64_t,uint32_t,Pose){return true;}};

int main(){
 AmbientVehicleAllocations guest_vehicle_allocations;GuestCarTake guest_car;unsigned legacy_reads=0,legacy_abandons=0;
 const auto guest_vehicle_cut=[](){return cut();};
 const auto guest_vehicle_unchanged=[](const EntityPoolCut&){++cut_reads;return pool_same&&cut_reads!=fail_cut_at;};
 const auto parked_vehicle_raw_identity=[](uint32_t h,uint32_t m){return alive&&identity&&h==77&&m==test_model;};
 [[maybe_unused]] const auto parked_vehicle_free=[&](uint32_t h,uint32_t m){return parked_vehicle_raw_identity(h,m)&&guest_vehicle_allocations.verify(h,m,cut(),now)&&!occupied;};
 const auto parked_vehicle_position=[](uint32_t){return at;};
 const auto car_return_ready=[](){++gate_reads;return scene&&gate_reads!=fail_gate_at;};
 [[maybe_unused]] const auto guest_native_ready=car_return_ready;
 struct Base{
 std::function<bool(uint32_t,uint32_t)> identity,free;
 Pose position(uint32_t){return at;}
 void open(uint32_t){} void close(uint32_t){} void enter(uint32_t){} void stop(){}
 void abandon(uint32_t){} void forget(uint32_t){} void abandon_enter(uint32_t){} void abandon_unproven(uint32_t){}
 } guest_car_native;
 const bool canonical_enabled=true; struct CanonicalStub{int notes=0;void note_return(uint32_t,EntityPoolLayout,const HostCarReturnBinding&){++notes;} } canonical_identity;
 HostCarReturnBinding binding{};binding.old_id=10;binding.new_id=12;binding.model=test_model;
 client.record.id=12;client.record.model=test_model;client.record.x=target.x;client.record.y=target.y;client.record.z=target.z;client.record.heading=target.h;
'''
tail=r'''
 auto reset=[&]{now=Clock::now();guest_vehicle_allocations={};canonical_identity.notes=0;writes=flip=gate_reads=fail_gate_at=cut_reads=fail_cut_at=0;occupied=local_in_car=false;alive=identity=scene=record_ready=pool_same=true;at={100,100,5,0};assert(guest_vehicle_allocations.birth(10,77,test_model,cut(false),cut(),now));};
 reset();assert(!guest_car_v3.return_rebind(77,10,13,test_model,binding)&&!writes&&guest_vehicle_allocations.matches_id(77,10,test_model,cut(),now));
 reset();record_ready=false;assert(!guest_car_v3.return_rebind(77,10,12,test_model,binding)&&!writes);
 reset();fail_gate_at=2;assert(!guest_car_v3.return_rebind(77,10,12,test_model,binding)&&!writes);
 reset();assert(guest_car_v3.return_rebind(77,10,12,test_model,binding)&&!writes);
 assert(guest_car_v3.return_place(77,test_model,target,binding)&&writes==5);
 reset();assert(!guest_car_v3.return_place(77,test_model,target,binding)&&!writes); // exact new ID must already be bound
 for(int i=1;i<=5;++i){reset();assert(guest_car_v3.return_rebind(77,10,12,test_model,binding));flip=i;assert(!guest_car_v3.return_place(77,test_model,target,binding)&&writes==i);}
 reset();assert(guest_car_v3.return_rebind(77,10,12,test_model,binding));local_in_car=true;assert(!guest_car_v3.return_place(77,test_model,target,binding)&&!writes);
 reset();assert(guest_car_v3.return_rebind(77,10,12,test_model,binding));record_ready=false;assert(!guest_car_v3.return_place(77,test_model,target,binding)&&!writes);
}
'''
for path in ('game-adapters/liberty-pro-max/llmp_native_frame.inc','game-client/native_crossplay.inc'):
    text=(ROOT/path).read_text()
    mac=path.startswith('game-adapters/')
    first=text.index('struct : decltype(guest_car_native)')
    if 'struct PendingGuestCarReturn' in text:
        first=text.index('struct PendingGuestCarReturn')
    # Extract only the existing return callbacks; the separately tested
    # production allocation admission gate is not part of this fixture.
    last=text.index('if(parked_guest_allowed)',first) if 'if(parked_guest_allowed)' in text[first:] else text.index('const auto canonical_vehicle_empty=',first)
    with tempfile.TemporaryDirectory() as name:
        cpp=Path(name)/'actual.cpp';exe=cpp.with_suffix('.exe')
        claim=''
        if path.startswith('game-client/'):
            a=text.index('const auto guest_claim_identity=');b=text.index('const auto guest_borrowed_empty=',a)
            claim='uint32_t local_car=0; const auto parked_vehicle_occupancy=[](uint32_t){return occupied?AmbientVehicleOccupancy::Occupied:AmbientVehicleOccupancy::Empty;};\n'+text[a:b]+r'''guest_car_native.identity=[&](uint32_t h,uint32_t m){return guest_claim_identity(h,10,m);}; guest_car_native.free=[&](uint32_t h,uint32_t m){return guest_claim_free(h,10,m);};'''
        if mac:
            claim='bool parked_guest_allowed=true;uint32_t local_car=0;[[maybe_unused]] const auto CurrentCar=[](){return local_in_car?77u:0u;};[[maybe_unused]] const auto parked_vehicle_occupancy=[](uint32_t){return occupied?AmbientVehicleOccupancy::Occupied:AmbientVehicleOccupancy::Empty;};\n'
            if 'const auto guest_return_ready=' in text:
                a=text.index('const auto guest_return_ready=');b=text.index('struct PendingGuestCarReturn',a)
                claim+=text[a:b]
            claim+=r'''guest_car_native.identity=[&](uint32_t h,uint32_t m){++legacy_reads;return parked_vehicle_raw_identity(h,m)&&guest_vehicle_allocations.verify(h,m,cut(),now);};guest_car_native.free=[&](uint32_t h,uint32_t m){++legacy_reads;return parked_vehicle_free(h,m);};guest_car_native.abandon=[&](uint32_t h){++legacy_abandons;guest_vehicle_allocations.abandon(h);};'''
        extra=''
        if path.startswith('game-client/') or mac:
            extra='reset();guest_vehicle_allocations.prune(cut(false));assert(guest_vehicle_allocations.birth(99,77,test_model,cut(false),cut(),now));assert(!guest_car_v3.return_rebind(77,10,12,test_model,binding)&&!guest_car_v3.return_place(77,test_model,target,binding)&&!writes&&guest_vehicle_allocations.matches_id(77,99,test_model,cut(),now));\n'
        if path.startswith('game-client/') or mac:
            extra+=r"""
 // Full GuestCarTake::readmit path: a fifth native write loses proof.
 // The successful prepare must not bind or refresh the new ID.
 int tx_last_cut=0;
 for(int variant : {0,1,2,3}){
  const bool fail=variant!=0;
  reset();const auto t=now;guest_car={};auto& take=guest_car;using S=GuestCarTake::State;using N=GuestCarTake::Notice;using namespace std::chrono_literals;
  client.seq=client.applied=client.failed=0;client.reply=0;client.binding.reset();
  WorldEntity old{};old.id=10;old.owner=9;old.kind=WorldVehicle;old.op=WorldSpawn;old.model=test_model;old.x=100;old.y=100;old.z=5;
  Visual v{old};const Pose foot{100,100,5,0},drive{100,100,5,0,car_id(test_model),0,0,44};
  assert(take.tick(client,v,guest_car_v3,true,true,0,false,foot,now)==N::Asked);
  now=t+10ms;client.reply=host_car_granted;assert(take.tick(client,v,guest_car_v3,true,false,0,false,foot,now)==N::Granted);
  now=t+20ms;occupied=true;client.reply=host_car_taken;take.tick(client,v,guest_car_v3,true,false,77,true,drive,now);assert(take.state()==S::Driving);
  now=t+30ms;take.tick(client,v,guest_car_v3,true,false,77,true,drive,now);
  now=t+40ms;occupied=false;client.reply=host_car_returning;take.tick(client,v,guest_car_v3,true,false,0,false,foot,now);assert(take.state()==S::Returning);
  HostCarReturnBinding actual=binding;actual.inc=11;actual.host=9;actual.guest=7;actual.epoch=3;actual.seq=1;actual.cut=21;actual.driver_instance=44;actual.state=host_car_bound;
  client.binding=actual;client.record.owner=9;client.record.kind=WorldVehicle;client.record.op=WorldSpawn;
  now=t+240ms;flip=variant==1?5:0;if(variant==2)fail_cut_at=tx_last_cut;
  if(variant==3){guest_vehicle_allocations.prune(cut(false));assert(guest_vehicle_allocations.birth(99,77,test_model,cut(false),cut(),now));}
  const auto result=take.readmit(client,guest_car_v3,client.record,now);
  assert(take.state()==S::Idle&&writes==(variant==3?0:5));if(variant==0)tx_last_cut=cut_reads;
  now=t+340ms;
  if(fail){
   assert(!result.handle&&result.abandoned&&client.failed==1&&!client.applied);
   assert(!guest_vehicle_allocations.peek_id(77,12,test_model,cut(),now)&&!canonical_identity.notes);
   // A separate successful old-ID observation at readmit remains protected.
   assert(guest_vehicle_allocations.protects_handle(77));
   if(variant==3){assert(!guest_vehicle_allocations.peek_id(77,10,test_model,cut(),now)&&guest_vehicle_allocations.peek_id(77,99,test_model,cut(),now));}
   else assert(guest_vehicle_allocations.peek_id(77,10,test_model,cut(),now));
  }else{
   assert(result.handle==77&&!result.abandoned&&client.applied==1&&!client.failed);
   assert(guest_vehicle_allocations.peek_id(77,12,test_model,cut(),now)&&!guest_vehicle_allocations.peek_id(77,10,test_model,cut(),now)&&canonical_identity.notes==unsigned(canonical_enabled));
  }
  assert(!take.readmit(client,guest_car_v3,client.record,now).handle&&client.failed==unsigned(fail)&&client.applied==unsigned(!fail)&&writes==(variant==3?0:5));
  std::printf("staged readmit variant=%d applied=%u failed=%u notes=%d old=%d new=%d foreign=%d\n",variant,client.applied,client.failed,canonical_identity.notes,guest_vehicle_allocations.peek_id(77,10,test_model,cut(),now),guest_vehicle_allocations.peek_id(77,12,test_model,cut(),now),guest_vehicle_allocations.peek_id(77,99,test_model,cut(),now));
 }
 // No failed return attempt may extend the 250ms observation window.
 const auto expired=[&](uint64_t id){now+=std::chrono::milliseconds(100);assert(!guest_vehicle_allocations.peek_id(77,id,test_model,cut(),now)&&!guest_vehicle_allocations.peek_id(77,12,test_model,cut(),now)&&!canonical_identity.notes);};
 const auto advance=[&](){now+=std::chrono::milliseconds(200);};
 reset();advance();identity=false;assert(!guest_car_v3.return_rebind(77,10,12,test_model,binding)&&!writes);identity=true;expired(10);
 reset();advance();occupied=true;assert(!guest_car_v3.return_rebind(77,10,12,test_model,binding)&&!writes);occupied=false;expired(10);
 reset();assert(guest_car_v3.return_rebind(77,10,12,test_model,binding));int rebind_cuts=cut_reads;
 reset();advance();fail_cut_at=rebind_cuts;assert(!guest_car_v3.return_rebind(77,10,12,test_model,binding)&&!writes);expired(10);
 reset();advance();assert(guest_car_v3.return_rebind(77,10,12,test_model,binding));scene=false;assert(!guest_car_v3.return_place(77,test_model,target,binding)&&!writes);scene=true;expired(10);
 reset();advance();assert(guest_car_v3.return_rebind(77,10,12,test_model,binding));occupied=true;assert(!guest_car_v3.return_place(77,test_model,target,binding)&&!writes);occupied=false;expired(10);
 reset();advance();assert(guest_car_v3.return_rebind(77,10,12,test_model,binding));pool_same=false;assert(!guest_car_v3.return_place(77,test_model,target,binding)&&!writes);pool_same=true;expired(10);
 reset();assert(guest_car_v3.return_rebind(77,10,12,test_model,binding));cut_reads=0;assert(guest_car_v3.return_place(77,test_model,target,binding));int place_cuts=cut_reads;
 reset();advance();assert(guest_car_v3.return_rebind(77,10,12,test_model,binding));cut_reads=0;fail_cut_at=place_cuts;assert(!guest_car_v3.return_place(77,test_model,target,binding)&&writes==5);expired(10);
 reset();advance();assert(guest_car_v3.return_rebind(77,10,12,test_model,binding));expired(10); // prepare alone never refreshes
 reset();advance();assert(guest_car_v3.return_rebind(77,10,12,test_model,binding));assert(guest_car_v3.return_place(77,test_model,target,binding));now+=std::chrono::milliseconds(100);assert(guest_vehicle_allocations.peek_id(77,12,test_model,cut(),now)&&canonical_identity.notes==unsigned(canonical_enabled)); // only successful placement commits
 reset();advance();assert(guest_car_v3.return_rebind(77,10,12,test_model,binding));auto other=binding;++other.cut;assert(!guest_car_v3.return_place(77,test_model,target,other)&&!writes&&!canonical_identity.notes);assert(!guest_car_v3.return_place(77,test_model,target,binding)&&!writes);
 reset();advance();assert(guest_car_v3.return_rebind(77,10,12,test_model,binding));now+=std::chrono::milliseconds(1);assert(!guest_car_v3.return_place(77,test_model,target,binding)&&!writes);
 reset();advance();assert(guest_car_v3.return_rebind(77,10,12,test_model,binding));guest_vehicle_allocations.prune(cut(false));assert(guest_vehicle_allocations.birth(99,77,test_model,cut(false),cut(),now));assert(!guest_car_v3.return_place(77,test_model,target,binding)&&!writes&&!canonical_identity.notes&&guest_vehicle_allocations.peek_id(77,99,test_model,cut(),now));
 reset();advance();assert(guest_car_v3.return_rebind(77,10,12,test_model,binding));assert(guest_vehicle_allocations.birth(12,88,test_model,cut(false),[]{auto c=cut();c.handles.push_back(88);return c;}(),now));assert(!guest_car_v3.return_place(77,test_model,target,binding)&&!writes&&!canonical_identity.notes);

"""
        selected_common=common
        if mac:
            selected_common=selected_common.replace('const bool canonical_enabled=true;', 'const bool canonical_enabled=false;').replace('void abandon(uint32_t){} void forget(uint32_t){} void abandon_enter(uint32_t){} void abandon_unproven(uint32_t){}','std::function<void(uint32_t)> abandon;void forget(uint32_t){}')
            if 'const auto guest_return_ready=' in text:
                extra+=r'''
 reset();guest_car={};legacy_reads=legacy_abandons=0;assert(guest_car_v3.identity(77,test_model)&&guest_car_v3.free(77,test_model)&&legacy_reads==2);guest_car_v3.abandon(77);assert(legacy_abandons==1&&!guest_vehicle_allocations.peek_id(77,10,test_model,cut(),now));
 reset();parked_guest_allowed=false;advance();assert(!guest_car_v3.return_identity(77,10,test_model)&&!guest_car_v3.return_rebind(77,10,12,test_model,binding)&&!writes&&!gate_reads);parked_guest_allowed=true;expired(10);
'''
        cpp.write_text(selected_common+claim+text[first:last]+tail.replace('\n}', '\n'+extra+'}', 1))
        compiler=os.environ.get('CXX','c++')
        inc=ROOT/'game-adapters/liberty-pro-max'
        if Path(compiler).stem.lower()=='cl':
            subprocess.run([compiler,'/nologo','/std:c++20','/EHsc','/DNOMINMAX','/DWIN32_LEAN_AND_MEAN',
                            '/I'+str(inc),'/Fe:'+str(exe),'/Fo:'+str(cpp.with_suffix('.obj')),str(cpp),'ws2_32.lib'],check=True,cwd=name)
        else:
            subprocess.run([compiler,'-std=c++20','-Wall','-Wextra','-Werror','-Wno-unused-variable',
                            '-isystem',str(inc),str(cpp),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
    print(path+': actual LLV3 wrong/missing binding and occupancy rechecks before every write PASS')
