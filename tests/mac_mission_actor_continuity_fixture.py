#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the actual Mac actor identity callback code with mocked native readbacks.
No GTA engine, game files, network or ordinary profiles are used.
"""
from pathlib import Path
import subprocess, tempfile, os
root=Path(__file__).resolve().parents[1]
src=(root/'game-adapters/liberty-pro-max/llmp_native_frame.inc').read_text()
a=src.index('    const auto current_ped_model=')
b=src.index('    const bool combat_guest=',a)
actual=src[a:b]
mock=r"""
#include "llmp_native_net.h"
#include <cassert>
#include <bit>
#include <iostream>
using namespace llmp_native;
struct Local {uint32_t ped=1;} g;
int context=0;int* g_c=&context;
constexpr uint32_t coords=0x2B5C06E6,exists=0x46531797,get_model=0x0A3D60CE,car_coords=0x2D432EAB,car_exists=0x67A42263,car_model=0x5FF84497,driver=0x22457083,IS_CHAR_IN_ANY_CAR=0x71184DA3,GET_CAR_CHAR_IS_USING=0x1B067237;
uint32_t missing=0;namespace natives {bool Find(int&,uint32_t h){return h!=missing;}}
uint32_t out[8]={};
uint32_t Out(int i){return uint32_t(i);} void Wr32(uint32_t i,uint32_t v){out[i]=v;}
uint32_t OutVal(int i){return out[i];}float Float(uint32_t v){return std::bit_cast<float>(v);}
struct Entity{uint32_t handle=0,model=0; Pose pos{};bool present=true,human=false,seated=false,position_readable=true;} ped{10,42,{10,20,3,0}},car{20,43,{10,20,3,0}};
uint32_t occupant=0,capacity=2,local_car=0,current_car=0;bool driver_readable=true,passengers_free=true,car_natives=true,cars_ready=true,local_seated=false,local_readable=true;
unsigned driver_reads=0,switch_namespace_at=0;
uint32_t CurrentCar(){return current_car;}uint32_t get_car_model(uint32_t h){return h==car.handle&&car.present?car.model:0;}
uint32_t raw_seats(uint32_t){return capacity;}bool seat_free(uint32_t,uint32_t){return passengers_free;}
struct Registry{uint32_t h=0;bool uses(uint32_t v)const{return v&&v==h;}bool owns(uint32_t v)const{return uses(v);}} ambient_peds,parked_visuals,zombie;
Registry& online_zombie_wave(){return zombie;}
struct Peer{uint32_t ped=0,car=0;};std::array<Peer,3> avatars{};
bool B(uint32_t hash,std::initializer_list<uint32_t> vals){const auto h=*vals.begin();
 if(hash==exists)return h==ped.handle&&ped.present;
 if(hash==car_exists)return h==car.handle&&car.present;
 if(hash==0x37C85316u)return h==ped.handle&&ped.human;
 if(hash==IS_CHAR_IN_ANY_CAR)return (h==ped.handle&&ped.seated)||(h==g.ped&&(local_seated||current_car!=0));
 return false;
}
uint32_t N(uint32_t hash,std::initializer_list<uint32_t> vals){auto v=vals.begin();const uint32_t h=v[0];
 if(hash==get_model&&h==ped.handle&&ped.present)Wr32(v[1],ped.model);
 if(hash==GET_CAR_CHAR_IS_USING&&h==g.ped&&local_readable)Wr32(v[1],current_car);
 if(hash==driver&&h==car.handle){if(driver_readable)Wr32(v[1],occupant);if(++driver_reads==switch_namespace_at)parked_visuals.h=car.handle;}
 if(hash==coords||hash==car_coords){const auto& e=hash==coords?ped:car;if(h==e.handle&&e.present&&e.position_readable){Wr32(v[1],std::bit_cast<uint32_t>(e.pos.x));Wr32(v[2],std::bit_cast<uint32_t>(e.pos.y));Wr32(v[3],std::bit_cast<uint32_t>(e.pos.z));}}
 return 0;
}
int main(){
"""
checks=r"""
 const Pose expected{10,20,3,0};
 assert(actor_usable(ActorPed,10,42,expected,true)==MissionActorContinuity::Ready);
 assert(actor_usable(ActorPed,10,42,expected,false)==MissionActorContinuity::Unproven);
 ped.pos.x=60;assert(actor_usable(ActorPed,10,42,expected,true)==MissionActorContinuity::Unproven);ped.pos=expected;
 ped.position_readable=false;assert(actor_usable(ActorPed,10,42,expected,true)==MissionActorContinuity::Unproven);ped.position_readable=true;
 avatars[0].ped=10;assert(actor_usable(ActorPed,10,42,expected,true)==MissionActorContinuity::Unproven);avatars[0].ped=0;
 ambient_peds.h=10;assert(actor_usable(ActorPed,10,42,expected,true)==MissionActorContinuity::Unproven);ambient_peds.h=0;
 zombie.h=10;assert(actor_usable(ActorPed,10,42,expected,true)==MissionActorContinuity::Unproven);zombie.h=0;
 ped.human=true;assert(actor_usable(ActorPed,10,42,expected,true)==MissionActorContinuity::Unproven);ped.human=false;
 ped.seated=true;assert(actor_usable(ActorPed,10,42,expected,true)==MissionActorContinuity::Blocked);ped.seated=false;
 missing=coords;assert(actor_usable(ActorPed,10,42,expected,true)==MissionActorContinuity::Unproven);missing=0;
 assert(actor_usable(ActorCar,20,43,expected,true)==MissionActorContinuity::Ready);
 car.pos.z=30;assert(actor_usable(ActorCar,20,43,expected,true)==MissionActorContinuity::Unproven);car.pos=expected;
 car.position_readable=false;assert(actor_usable(ActorCar,20,43,expected,true)==MissionActorContinuity::Unproven);car.position_readable=true;
 avatars[0].car=20;assert(actor_usable(ActorCar,20,43,expected,true)==MissionActorContinuity::Unproven);avatars[0].car=0;
 parked_visuals.h=20;assert(actor_usable(ActorCar,20,43,expected,true)==MissionActorContinuity::Unproven);parked_visuals.h=0;
 local_car=20;assert(actor_usable(ActorCar,20,43,expected,true)==MissionActorContinuity::Unproven);local_car=0;
 current_car=20;assert(actor_usable(ActorCar,20,43,expected,true)==MissionActorContinuity::Unproven);current_car=0;
 driver_readable=false;assert(actor_usable(ActorCar,20,43,expected,true)==MissionActorContinuity::Unproven);driver_readable=true;
 // Readback tests are separate from the deliberately disabled allocation.
 local_seated=true;local_readable=false;assert(actor_usable(ActorCar,20,43,expected,true)==MissionActorContinuity::Unproven);local_seated=false;local_readable=true;
 switch_namespace_at=driver_reads+1;assert(actor_usable(ActorCar,20,43,expected,true)==MissionActorContinuity::Unproven);assert(parked_visuals.h==car.handle);parked_visuals.h=0;switch_namespace_at=0;

 capacity=0xffffffffu;assert(actor_usable(ActorCar,20,43,expected,true)==MissionActorContinuity::Unproven);capacity=2;
 occupant=99;assert(actor_usable(ActorCar,20,43,expected,true)==MissionActorContinuity::Blocked);occupant=0;
 passengers_free=false;assert(actor_usable(ActorCar,20,43,expected,true)==MissionActorContinuity::Blocked);passengers_free=true;
 cars_ready=false;assert(actor_usable(ActorCar,20,43,expected,true)==MissionActorContinuity::Blocked);
 std::cout<<"Mac actual actor callback readback, replica exclusions, no false origin and occupancy distinction PASS\n";
}
"""
assert 'objective_visuals.uses_ped(candidate)' in src and 'objective_visuals.uses_vehicle(candidate)' in src
with tempfile.TemporaryDirectory(prefix='llmp-mac-actor-fixture-') as name:
 d=Path(name);cpp=d/'fixture.cpp';exe=d/'fixture';cpp.write_text(mock+actual+checks)
 subprocess.run([os.environ.get('CXX','clang++'),'-std=c++20','-Wall','-Wextra','-Werror','-I'+str(root/'game-adapters/liberty-pro-max'),str(cpp),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
