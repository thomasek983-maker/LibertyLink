#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Run exact Mac/Win eligibility callbacks and common deletion proof on fake pool state."""
import pathlib, subprocess, tempfile
ROOT=pathlib.Path(__file__).resolve().parents[1]
HEADER=r'''
#include "llmp_host_world.h"
#include <cassert>
using namespace llmp_native;
static constexpr uint32_t driver=0x22457083u,coords=2,car_coords=3,car_heading=4,GET_CHAR_HEADING=5,IS_CHAR_IN_ANY_CAR=6,get_model=7;
static uint32_t slot=0,who=0,seats=1,model=model_hash("futo"),object_base=1000,me=5,local_car=0;
static bool present=true,foot=true,offscreen=true,replica=false,passenger_free=true,enter_during_pose=false,move_during_pose=false,unreadable=false,delete_effect=true;
static unsigned deletes=0;
static bool ordinary(uint32_t){return present&&!replica;}
static bool own_free_car(uint32_t){return present&&!replica;}
static uint32_t get_car_model(uint32_t){return model;}
static bool B(uint32_t h,std::initializer_list<uint32_t>){if(h==IS_CHAR_IN_ANY_CAR)return !foot;return !offscreen;}
static void Wr32(uint32_t,uint32_t v){slot=v;}static uint32_t Out(uint32_t h){return h;}static uint32_t OutVal(uint32_t){return slot;}
static void N(uint32_t h,std::initializer_list<uint32_t>){if(h==driver)slot=who;else if(h==get_model)slot=model;}
static uint32_t raw_seats(uint32_t){return seats;}static bool seat_free(uint32_t,uint32_t){return passenger_free;}
static Pose pose(){if(enter_during_pose){who=55;foot=false;}if(move_during_pose)++object_base;return {10,0,0,0};}
static Pose scene_pose(uint32_t,uint32_t,uint32_t){return pose();}
namespace n {using Ped=uint32_t;using Vehicle=uint32_t;uint32_t GetCarModel(Vehicle){return model;}uint32_t GetCharModel(Ped){return model;}bool IsCarPassengerSeatFree(Vehicle,uint32_t){return passenger_free;}template<class T> T invoke(uint32_t,uint32_t){return T(!offscreen);}template<class T> void invoke(uint32_t h,uint32_t,T* out){*out=h==driver?T(who):T(seats);}}
struct Known{int ped=0,car=0;}known_replica;
static bool windows_ambient_ped_candidate(uint32_t,uint32_t,bool,int){return present&&foot&&!replica;}
static bool windows_ambient_car_candidate(uint32_t,uint32_t,uint32_t,int){return present&&!replica;}
static Pose windows_ambient_sample_pose(uint32_t,bool){return pose();}
static EntityPoolCut cut(){EntityPoolCut c;if(unreadable)return c;c.failure=PoolFailure::None;c.pool=100;c.objects=object_base;c.flags=200;c.count=4;c.entry=256;if(present)c.handles={12};return c;}
static bool unchanged(const EntityPoolCut& c){auto a=cut();return a.complete()&&EntityPoolReader::identity(a)==EntityPoolReader::identity(c)&&a.handles==c.handles;}
static void del(uint32_t){++deletes;if(delete_effect)present=false;}
int main(){const Pose center{0,0,0,0};
'''
BODY=r'''
 const auto snapshot=[&](auto sample){return scene_local_proof(12,cut,sample,unchanged);};
 const auto erase=[&](auto proof,auto sample){return scene_local_erase(proof,12,center,cut,sample,unchanged,del);};
 who=55;assert(!snapshot(car_sample));who=0;passenger_free=false;assert(!snapshot(car_sample));passenger_free=true;who=0xffffffffu;assert(!snapshot(car_sample));who=0;
 auto p=snapshot(car_sample);assert(p);who=55;assert(erase(p,car_sample)==SceneErase::Skipped&&!deletes);who=0;
 p=snapshot(car_sample);enter_during_pose=true;assert(erase(p,car_sample)==SceneErase::Skipped&&!deletes);enter_during_pose=false;who=0;foot=true;
 p=snapshot(car_sample);move_during_pose=true;assert(erase(p,car_sample)==SceneErase::Skipped&&!deletes);move_during_pose=false;
 p=snapshot(car_sample);++object_base;assert(erase(p,car_sample)==SceneErase::Skipped&&!deletes);
 p=snapshot(car_sample);replica=true;assert(erase(p,car_sample)==SceneErase::Skipped&&!deletes);replica=false;
 p=snapshot(car_sample);assert(erase(p,car_sample)==SceneErase::Confirmed&&deletes==1&&!present);
 present=true;model=0x879495e2u;foot=true;auto person=snapshot(ped_sample);assert(person);foot=false;assert(erase(person,ped_sample)==SceneErase::Skipped&&deletes==1);foot=true;person=snapshot(ped_sample);++object_base;assert(erase(person,ped_sample)==SceneErase::Skipped&&deletes==1);person=snapshot(ped_sample);assert(erase(person,ped_sample)==SceneErase::Confirmed&&deletes==2);
 present=true;person=snapshot(ped_sample);delete_effect=false;assert(erase(person,ped_sample)==SceneErase::Unconfirmed&&deletes==3);
}
'''
for rel in ('game-adapters/liberty-pro-max/llmp_native_frame.inc','game-client/native_crossplay.inc'):
 s=(ROOT/rel).read_text();i=s.index('const auto ped_sample=[&](uint32_t h,Pose& at)');j=s.index('std::optional<SceneLocalProof> ped_proof',i);callbacks=s[i:j]
 with tempfile.TemporaryDirectory(prefix='ll-scene-clean-') as d:
  d=pathlib.Path(d);(d/'test.cpp').write_text(HEADER+callbacks+BODY)
  subprocess.run(['c++','-std=c++20','-Wall','-Wextra','-Werror','-Wno-unused-function','-Wno-unused-variable','-Wno-misleading-indentation','-I',str(ROOT/'game-adapters/liberty-pro-max'),str(d/'test.cpp'),'-o',str(d/'test')],check=True)
  subprocess.run([str(d/'test')],check=True)
 print(rel+': actual native eligibility + occupied/recycled/transition protection + confirmed removal PASS')
