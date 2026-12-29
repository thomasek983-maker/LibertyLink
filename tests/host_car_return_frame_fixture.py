#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Actual guest LLV3 rebind/place lambdas; mocked native scene and pool only."""
import os
from pathlib import Path
import subprocess
import tempfile
ROOT=Path(__file__).resolve().parents[1]
common=r'''
#include "llmp_native_net.h"
#include <functional>
#include <cassert>
#include <cstdio>
using namespace llmp_native;
int writes=0,flip=0,gate_reads=0,fail_gate_at=0;bool occupied=false,alive=true,identity=true,scene=true,local_in_car=false,record_ready=true,pool_same=true;
auto now=Clock::now();Pose at{100,100,5,0},target{105,101,5,90};
void mutate(){++writes;if(writes==flip)occupied=true;}
constexpr unsigned car_move=1,SET_CAR_HEADING=2,car_freeze=3,car_collision=4,SET_CAR_CAN_BE_DAMAGED=5,IS_CHAR_IN_ANY_CAR=6;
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
struct C{WorldEntity record{};std::optional<WorldEntity> host_car_return_record(const HostCarReturnBinding&,Clock::time_point){if(!record_ready)return {};return record;}} client;
int main(){
 AmbientVehicleAllocations guest_vehicle_allocations;
 const auto guest_vehicle_cut=[](){return cut();};
 const auto guest_vehicle_unchanged=[](const EntityPoolCut&){return pool_same;};
 const auto parked_vehicle_raw_identity=[](uint32_t h,uint32_t m){return alive&&identity&&h==77&&m==123;};
 [[maybe_unused]] const auto parked_vehicle_free=[&](uint32_t h,uint32_t m){return parked_vehicle_raw_identity(h,m)&&guest_vehicle_allocations.verify(h,m,cut(),now)&&!occupied;};
 const auto parked_vehicle_position=[](uint32_t){return at;};
 const auto car_return_ready=[](){++gate_reads;return scene&&gate_reads!=fail_gate_at;};
 [[maybe_unused]] const auto guest_native_ready=car_return_ready;
 struct Base{} guest_car_native;
 const bool canonical_enabled=false; struct CanonicalStub{void note_return(uint32_t,EntityPoolLayout,const HostCarReturnBinding&){} } canonical_identity;
 HostCarReturnBinding binding{};binding.old_id=10;binding.new_id=12;binding.model=123;
 client.record.id=12;client.record.model=123;client.record.x=target.x;client.record.y=target.y;client.record.z=target.z;client.record.heading=target.h;
'''
tail=r'''
 auto reset=[&]{guest_vehicle_allocations={};writes=flip=gate_reads=fail_gate_at=0;occupied=local_in_car=false;alive=identity=scene=record_ready=pool_same=true;at={100,100,5,0};assert(guest_vehicle_allocations.birth(10,77,123,cut(false),cut(),now));};
 reset();assert(!guest_car_v3.return_rebind(77,10,13,123,binding)&&!writes&&guest_vehicle_allocations.matches_id(77,10,123,cut(),now));
 reset();record_ready=false;assert(!guest_car_v3.return_rebind(77,10,12,123,binding)&&!writes);
 reset();fail_gate_at=2;assert(!guest_car_v3.return_rebind(77,10,12,123,binding)&&!writes);
 reset();assert(guest_car_v3.return_rebind(77,10,12,123,binding)&&!writes);
 assert(guest_car_v3.return_place(77,123,target,binding)&&writes==5);
 reset();assert(!guest_car_v3.return_place(77,123,target,binding)&&!writes); // exact new ID must already be bound
 for(int i=1;i<=5;++i){reset();assert(guest_car_v3.return_rebind(77,10,12,123,binding));flip=i;assert(!guest_car_v3.return_place(77,123,target,binding)&&writes==i);}
 reset();assert(guest_car_v3.return_rebind(77,10,12,123,binding));local_in_car=true;assert(!guest_car_v3.return_place(77,123,target,binding)&&!writes);
 reset();assert(guest_car_v3.return_rebind(77,10,12,123,binding));record_ready=false;assert(!guest_car_v3.return_place(77,123,target,binding)&&!writes);
}
'''
for path in ('game-adapters/liberty-pro-max/llmp_native_frame.inc','game-client/native_crossplay.inc'):
    text=(ROOT/path).read_text()
    first=text.index('struct : decltype(guest_car_native)')
    # Extract only the existing return callbacks; the separately tested
    # production allocation admission gate is not part of this fixture.
    last=text.index('if(parked_guest_allowed)',first) if 'if(parked_guest_allowed)' in text[first:] else text.index('const auto canonical_vehicle_empty=',first)
    with tempfile.TemporaryDirectory() as name:
        cpp=Path(name)/'actual.cpp';exe=cpp.with_suffix('.exe')
        claim=''
        if path.startswith('game-client/'):
            a=text.index('const auto guest_claim_identity=');b=text.index('const auto guest_borrowed_empty=',a)
            claim='uint32_t local_car=0; const auto parked_vehicle_occupancy=[](uint32_t){return occupied?AmbientVehicleOccupancy::Occupied:AmbientVehicleOccupancy::Empty;};\n'+text[a:b]
        extra=''
        if path.startswith('game-client/'):
            extra='reset();guest_vehicle_allocations.prune(cut(false));assert(guest_vehicle_allocations.birth(99,77,123,cut(false),cut(),now));assert(!guest_car_v3.return_rebind(77,10,12,123,binding)&&!guest_car_v3.return_place(77,123,target,binding)&&!writes&&guest_vehicle_allocations.matches_id(77,99,123,cut(),now));\n'
        cpp.write_text(common+claim+text[first:last]+tail.replace('\n}', '\n'+extra+'}', 1))
        subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-Wall','-Wextra','-Werror','-Wno-unused-variable',
                        '-isystem',str(ROOT/'game-adapters/liberty-pro-max'),str(cpp),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
    print(path+': actual LLV3 wrong/missing binding and occupancy rechecks before every write PASS')
