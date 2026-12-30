#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Actual Mac/Windows borrowed-car release callbacks against scripted readbacks."""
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
using namespace std::chrono_literals;
int writes=0, flips=0;bool occupied=false,alive=true,identity=true;auto now=Clock::now();
void mutate(){++writes;if(writes==flips)occupied=true;}
constexpr unsigned car_freeze=1,car_collision=2,SET_CAR_CAN_BE_DAMAGED=3;
int context=0;int* g_c=&context;
struct Local {uint32_t ped=1;} g;int me=1;
namespace natives {bool Find(int&,unsigned){return true;}}
unsigned Out(int){return 1;}void Wr32(unsigned,unsigned){}
unsigned N(unsigned,std::initializer_list<unsigned>){mutate();return 0;}
namespace n {
 using Vehicle=uint32_t;
 bool handler(unsigned){return true;}
 void FreezeCarPosition(uint32_t,bool){mutate();}
 void SetCarCollision(uint32_t,bool){mutate();}
 void SetCarCanBeDamaged(uint32_t,bool){mutate();}
 template<class... A>void invoke(unsigned,A...){mutate();}
 void ClearCharTasks(int){mutate();}
 bool IsCharInAnyCar(int){return false;} uint32_t StoreCarCharIsInNoSave(int){return 0;}
}
EntityPoolCut cut(bool has=true){EntityPoolCut c;c.failure=PoolFailure::None;c.pool=100;c.objects=200;c.flags=300;c.count=4;c.entry=256;if(has)c.handles.push_back(77);return c;}
int main(){
 AmbientVehicleAllocations guest_vehicle_allocations;
 const auto parked_vehicle_identity=[&](uint32_t h,uint32_t m){return alive&&identity&&guest_vehicle_allocations.verify(h,m,cut(),now);};
 const auto parked_vehicle_free=[&](uint32_t h,uint32_t m){return parked_vehicle_identity(h,m)&&!occupied;};
 const auto parked_vehicle_position=[](uint32_t){return Pose{100,100,5,0};};
 struct Other{bool uses(uint32_t)const{return false;}bool uses_vehicle(uint32_t)const{return false;}} parked_visuals,objective_visuals;
 struct Avatar{uint32_t car=0;};std::array<Avatar,1> avatars{};
'''
tail=r'''
 auto reset=[&]{guest_vehicle_allocations={};writes=flips=0;occupied=false;alive=identity=true;assert(guest_vehicle_allocations.birth(10,77,123,cut(false),cut(),now));};
 reset();guest_car_native.forget(77);assert(writes==4&&!guest_vehicle_allocations.verify(77,123,cut(),now));
 reset();occupied=true;guest_car_native.forget(77);assert(writes==0&&!guest_vehicle_allocations.verify(77,123,cut(),now));
 reset();flips=1;guest_car_native.forget(77);assert(writes==1&&!guest_vehicle_allocations.verify(77,123,cut(),now));
 reset();flips=2;guest_car_native.forget(77);assert(writes==2&&!guest_vehicle_allocations.verify(77,123,cut(),now));
 reset();flips=3;guest_car_native.forget(77);assert(writes==3&&!guest_vehicle_allocations.verify(77,123,cut(),now));
 reset();identity=false;guest_car_native.forget(77);assert(writes==0&&!guest_vehicle_allocations.verify(77,123,cut(),now));
 reset();flips=1;guest_car_native.close(77);assert(writes==1&&!guest_vehicle_allocations.verify(77,123,cut(),now));
 reset();guest_car_native.close(77);assert(writes==3&&guest_vehicle_allocations.verify(77,123,cut(),now));
 reset();flips=1;guest_car_native.open(77);guest_car_native.enter(77);assert(writes==1&&!guest_vehicle_allocations.verify(77,123,cut(),now));
 reset();guest_car_native.abandon(77);assert(writes==0&&replica_car(77)&&!replica_car(78));
 guest_vehicle_allocations.prune(cut(false));assert(!replica_car(77));
 reset();guest_vehicle_allocations.uncertain_birth(11,78,cut(false),cut());assert(replica_car(78));
 guest_vehicle_allocations.prune(cut());assert(!replica_car(78)&&replica_car(77));
}
'''
for path in ('game-adapters/liberty-pro-max/llmp_native_frame.inc','game-client/native_crossplay.inc'):
    text=(ROOT/path).read_text()
    first=text.index('const auto borrowed_car_empty=')
    last=text.index('const auto car_return_ready=',first)
    callbacks=text[first:last]
    prefix=''
    extra=''
    if path.startswith('game-client/'):
        # The Windows native gate is established before the callbacks.
        start=text.index('struct {std::function<bool(uint32_t,uint32_t)> identity,free;',last)
        end=text.index('if(!guest_native_ready())guest_car.withdraw_native',start)
        prefix='bool scene=true,quarantined=false; struct TaskHold {bool& blocked;void defer_task(Clock::time_point){blocked=true;}} guest_car_continuity{quarantined}; const auto guest_native_ready=[&](){return scene;}; uint32_t local_car=0; struct Claim {bool selected=false;WorldEntity e{};bool return_selected()const{return selected;}const WorldEntity& original_record()const{return e;}} guest_car; const auto guest_vehicle_cut=[](){return cut();}; const auto guest_vehicle_unchanged=[](const EntityPoolCut&){return true;}; const auto parked_vehicle_raw_identity=[](uint32_t h,uint32_t m){return alive&&identity&&h==77&&m==123;}; const auto parked_vehicle_occupancy=[](uint32_t){return occupied?AmbientVehicleOccupancy::Occupied:AmbientVehicleOccupancy::Empty;};\n'
        claim_start=text.index('const auto guest_claim_identity=',last)
        callbacks+=text[claim_start:end]
        extra='reset();scene=false;guest_car_native.forget(77);assert(!writes);scene=true;reset();guest_car_native.abandon_enter(77);assert(!writes&&quarantined); reset();guest_car.selected=true;guest_car.e.id=10;guest_car.e.model=123;assert(guest_car_native.identity(77,123)); guest_vehicle_allocations.prune(cut(false));assert(guest_vehicle_allocations.birth(11,77,123,cut(false),cut(),now));assert(!guest_car_native.identity(77,123)&&!guest_car_native.free(77,123)); guest_car_native.open(77);guest_car_native.enter(77);guest_car_native.abandon(77);guest_car_native.abandon_enter(77);guest_car_native.abandon_unproven(77);assert(!writes&&guest_vehicle_allocations.matches_id(77,11,123,cut(),now));\n'
    cleanup=text[text.index('const auto replica_car='):].split('\n',1)[0]
    with tempfile.TemporaryDirectory() as name:
        cpp=Path(name)/'actual.cpp';exe=cpp.with_suffix('.exe')
        cpp.write_text(common+prefix+callbacks+cleanup+tail.replace('\n}', '\n'+extra+'}', 1))
        compiler=os.environ.get('CXX','c++')
        inc=ROOT/'game-adapters/liberty-pro-max'
        if Path(compiler).stem.lower()=='cl':
            subprocess.run([compiler,'/nologo','/std:c++20','/EHsc','/DNOMINMAX','/DWIN32_LEAN_AND_MEAN',
                            '/I'+str(inc),'/Fe:'+str(exe),'/Fo:'+str(cpp.with_suffix('.obj')),str(cpp),'ws2_32.lib'],check=True,cwd=name)
        else:
            subprocess.run([compiler,'-std=c++20','-Wall','-Wextra','-Werror','-Wno-unused-variable',
                            '-isystem',str(inc),str(cpp),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
    print(path+': actual release/reattach/enter occupancy rechecks and cleanup exclusion PASS')
