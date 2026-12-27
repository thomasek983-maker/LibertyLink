#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compile both actual objective capture callbacks with deterministic native readbacks."""
from pathlib import Path
import os, subprocess, sys, tempfile
root=Path(__file__).resolve().parents[1]
common=r'''
#include "llmp_native_net.h"
#include <cassert>
#include <bit>
#include <iostream>
#include <tuple>
using namespace llmp_native;
struct E {uint32_t handle,model,health;bool dead=false,write=true,exists=true,seated=false;Pose pose;};
E ped{10,42,100,false,true,true,false,{10,20,3,0}},car{20,43,900,false,true,true,false,{11,20,3,0}};
E& ent(uint32_t h){assert(h==10||h==20);return h==10?ped:car;}
uint32_t missing=0;unsigned unavailable_calls=0;bool car_natives=true;uint32_t local_car=0;Pose own{};
struct Peer{uint32_t ped=0,car=0;};std::array<Peer,4> avatars{};
constexpr uint32_t charhealth=0x4B6C2256u,carhealth=0x4D417CD3u,chardead=0x6A6B4F18u,cardead=0x2AAB340Au;
uint32_t get_car_model(uint32_t h){return ent(h).model;}Pose car_position(uint32_t h){return ent(h).pose;}
bool test_bool(uint32_t hash,uint32_t h){if(hash==0x590A6FF4u)return h==1||h==2;if(hash==chardead||hash==cardead)return ent(h).dead;if(hash==0x05801768u)return true;if(hash==0x37C85316u)return false;return false;}
uint32_t test_value(uint32_t hash,uint32_t h){if(hash==0x5FD47B45u&&h==1)return 10;if(hash==0x566D04C2u&&h==2)return 20;if(hash==0x1B731C3Fu)return 2;return 0;}
void health_out(uint32_t hash,uint32_t h,uint32_t& val){if(hash==missing){++unavailable_calls;return;}auto& e=ent(h);if(e.write)val=e.health;}
'''
mac=r'''
struct Local {uint32_t ped=1;} g;int context=0;int* g_c=&context;
namespace natives {bool Find(int&,uint32_t h){return h!=missing;}}
constexpr uint32_t exists=1,car_exists=2,get_model=3,coords=4,GET_CHAR_HEADING=5,IS_CHAR_IN_ANY_CAR=6;
std::array<uint32_t,8> out{};uint32_t Out(int i){return uint32_t(i);}void Wr32(uint32_t i,uint32_t v){out[i]=v;}uint32_t OutVal(int i){return out[i];}float Float(uint32_t v){return std::bit_cast<float>(v);}
bool B(uint32_t hash,std::initializer_list<uint32_t> vals){const auto h=*vals.begin();if(hash==exists||hash==car_exists)return ent(h).exists;if(hash==IS_CHAR_IN_ANY_CAR)return ent(h).seated;return test_bool(hash,h);}
uint32_t N(uint32_t hash,std::initializer_list<uint32_t> vals){const auto* v=vals.begin();uint32_t h=v[0];if(hash==charhealth||hash==carhealth)health_out(hash,h,out[v[1]]);else if(hash==get_model)Wr32(v[1],ent(h).model);else if(hash==coords){auto p=ent(h).pose;Wr32(v[1],std::bit_cast<uint32_t>(p.x));Wr32(v[2],std::bit_cast<uint32_t>(p.y));Wr32(v[3],std::bit_cast<uint32_t>(p.z));}else if(hash==GET_CHAR_HEADING)Wr32(v[1],std::bit_cast<uint32_t>(ent(h).pose.h));else if(hash==0x59B425DAu)Wr32(v[1],1);else return test_value(hash,h);return 0;}
'''
win=r'''
uint32_t me=1;
namespace n {
 bool handler(uint32_t h){return h!=missing;}
 template<class T=void,class... Args> T invoke(uint32_t hash,Args... args){auto v=std::tuple{args...};uint32_t h=std::get<0>(v);if constexpr(std::is_same_v<T,void>){auto out=std::get<1>(v);if(hash==charhealth||hash==carhealth){uint32_t value=uint32_t(*out);health_out(hash,h,value);*out=static_cast<std::remove_reference_t<decltype(*out)>>(value);}else if(hash==0x59B425DAu)*out=1;}else if constexpr(std::is_same_v<T,bool>)return test_bool(hash,h);else return static_cast<T>(test_value(hash,h));}
 bool DoesCharExist(uint32_t h){return ent(h).exists;}bool DoesVehicleExist(uint32_t h){return ent(h).exists;}
 uint32_t GetCharModel(uint32_t h){return ent(h).model;}uint32_t GetCarModel(uint32_t h){return ent(h).model;}
 Pose GetCharCoordinates(uint32_t h){return ent(h).pose;}Pose GetCarCoordinates(uint32_t h){return ent(h).pose;}
 float GetCharHeading(uint32_t h){return ent(h).pose.h;}float GetCarHeading(uint32_t h){return ent(h).pose.h;}
 [[maybe_unused]] uint32_t GetCharHealth(uint32_t h){uint32_t v=0;invoke(charhealth,h,&v);return v;}
 [[maybe_unused]] uint32_t GetCarHealth(uint32_t h){uint32_t v=0;invoke(carhealth,h,&v);return v;}
 bool IsCharDead(uint32_t h){return ent(h).dead;}bool IsCharInAnyCar(uint32_t h){return ent(h).seated;}
}
'''
checks=r'''
 MissionActorRef pref{1,10,1,ActorPed,1},cref{2,20,2,ActorCar,1};
 auto check=[&](MissionActorRef ref,E& e,uint32_t healthhash,uint32_t deadhash){
  auto read=[&](){MissionActor a{};a.serial=ref.serial;a.kind=ref.kind;a.candidate=ref.candidate;auto v=capture(ref,a);return std::pair{v,a};};
  auto known=read();assert(known.first==ActorVisibility::Visible&&known.second.health==e.health&&(known.second.flags&ActorAlive));
#ifdef EXPECT_OLD
  (void)healthhash;(void)deadhash;
  e.write=false;auto unknown=read();assert(unknown.first==ActorVisibility::Visible&&unknown.second.health==0&&(unknown.second.flags&ActorAlive));e.write=true;
#else
  const auto saved=e.health;missing=healthhash;auto unavailable=read();assert(unavailable.first==ActorVisibility::Hidden&&unavailable_calls==0);missing=0;
  e.write=false;assert(read().first==ActorVisibility::Hidden);e.write=true;
  e.health=70000;assert(read().first==ActorVisibility::Hidden);e.health=0;assert(read().first==ActorVisibility::Hidden);
  e.dead=true;auto dead=read();assert(dead.first==ActorVisibility::Visible&&dead.second.health==0&&dead.second.flags==0);
  e.health=15;dead=read();assert(dead.first==ActorVisibility::Visible&&dead.second.health==15&&dead.second.flags==0);e.dead=false;e.health=saved;
  missing=deadhash;assert(read().first==ActorVisibility::Hidden);missing=0;
  auto recovered=read();assert(recovered.first==ActorVisibility::Visible&&recovered.second.health==saved&&(recovered.second.flags&ActorAlive));
#endif
 };
 check(pref,ped,charhealth,chardead);check(cref,car,carhealth,cardead);
#ifdef EXPECT_OLD
 std::cout<<"Original objective no-write emitted alive zero health REPRO\n";
#else
 std::cout<<"Actual objective capture health unknown/zero/dead/positive native readback PASS\n";
#endif
}
'''
for path,mock in [('game-adapters/liberty-pro-max/llmp_native_frame.inc',mac),('game-client/native_crossplay.inc',win)]:
 src=(root/path).read_text();start=src.index('actors=observation.snapshot(candidate,[&](const MissionActorRef& ref,MissionActor& a){'); start=src.index('[&]',start);end=src.index('});',src.index('return ActorVisibility::Visible;',start))+1; actual=src[start:end]
 with tempfile.TemporaryDirectory(prefix='llmp-mission-capture-health-') as name:
  d=Path(name);cpp=d/'fixture.cpp';exe=d/'fixture';cpp.write_text(common+mock+'\nint main(){auto capture='+actual+';\n'+checks)
  flags=['-DEXPECT_OLD'] if '--old' in sys.argv else []
  subprocess.run([os.environ.get('CXX','clang++'),'-std=c++20','-Wall','-Wextra','-Werror',*flags,'-I'+str(root/'game-adapters/liberty-pro-max'),str(cpp),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True,env={**os.environ,"LLMP_SYNC_MISSION_COMBAT":"1"})
