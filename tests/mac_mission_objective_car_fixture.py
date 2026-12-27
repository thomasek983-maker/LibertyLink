#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compile actual Mac objective-car frame against pinned native-call mocks."""
from pathlib import Path
import os,subprocess,sys,tempfile
root=Path(__file__).resolve().parents[1]
src=(root/'game-adapters/liberty-pro-max/llmp_native_frame.inc').read_text()
a=src.index('    const auto current_ped_model=');b=src.index('    if(mission_combat_enabled()&&menu.active())client.pump_mission_hits',a)
actual=src[a:b]
mock=r'''
#include "llmp_native_net.h"
#include <cassert>
#include <bit>
#include <iostream>
using namespace llmp_native;
struct Local{uint32_t ped=1;}g;int context=0;int* g_c=&context;
constexpr uint32_t coords=0x2B5C06E6,exists=0x46531797,get_model=0x0A3D60CE,car_coords=0x2D432EAB,car_exists=0x67A42263,car_model=0x5FF84497,driver=0x22457083,IS_CHAR_IN_ANY_CAR=0x71184DA3,GET_CAR_CHAR_IS_USING=0x1B067237;
constexpr uint32_t CREATE_CAR=0x2F1D6843,SET_CAR_CAN_BE_DAMAGED=0x394E733E,car_freeze=0x295C4C52,car_collision=0x6A9033B3,car_move=0x12D64378,SET_CAR_HEADING=0x75E40528,delete_car=0x7F71342D;
constexpr uint32_t create=0x4A673763,erase=0x0E3B49BF,heading=0x46B5523B,freeze=0x20266A86,collision=0x2A7413EB,block=0x76247429,move=0x57C758F0,is_ped=0x0E2438E5,IS_MODEL_IN_CDIMAGE=0x11111111,REQUEST_MODEL=0x11111112,HAS_MODEL_LOADED=0x11111113,MARK_MODEL_AS_NO_LONGER_NEEDED=0x11111114,SET_CHAR_INVINCIBLE=0x11111115;
constexpr uint32_t allocation=50,model=43;
uint32_t missing=0;namespace natives{bool Find(int&,uint32_t h){return h!=missing;}}
std::array<uint32_t,8> out{};uint32_t Out(int i){return uint32_t(i);}void Wr32(uint32_t i,uint32_t v){out[i]=v;}uint32_t OutVal(int i){return out[i];}float Float(uint32_t v){return std::bit_cast<float>(v);}uint32_t Bits(float f){return std::bit_cast<uint32_t>(f);}
Pose pos{10,20,3,0};bool present=false,position_readable=true,local_seated=false,local_readable=true,driver_readable=true,passengers_free=true,reuse_return=false,move_readback=true,car_natives=true,cars_ready=true;
uint32_t occupant=0,capacity=2,local_car=0,current_car=0;unsigned created=0,mutated=0,moved=0,headed=0,deleted=0,driver_reads=0,switch_namespace_at=0;
struct Registry{uint32_t h=0;bool uses(uint32_t v)const{return v&&v==h;}bool owns(uint32_t v)const{return uses(v);}} ambient_peds,parked_visuals,zombie;Registry& online_zombie_wave(){return zombie;}
struct Peer{uint32_t ped=0,car=0;};std::array<Peer,3> avatars{};
uint32_t get_car_model(uint32_t h){return h==allocation&&present?model:0;}uint32_t raw_seats(uint32_t){return capacity;}bool seat_free(uint32_t,uint32_t){return passengers_free;}
bool B(uint32_t hash,std::initializer_list<uint32_t> vals){const auto h=*vals.begin();if(hash==exists)return h==g.ped;if(hash==car_exists)return h==allocation&&present;if(hash==IS_CHAR_IN_ANY_CAR)return h==g.ped&&local_seated;if(hash==IS_MODEL_IN_CDIMAGE||hash==HAS_MODEL_LOADED||hash==0x6EA92FD5u)return true;return false;}
uint32_t N(uint32_t hash,std::initializer_list<uint32_t> vals){const auto* v=vals.begin();const uint32_t h=v[0];
 if(hash==GET_CAR_CHAR_IS_USING){assert(h==g.ped);if(local_readable)Wr32(v[1],current_car);}
 else if(hash==car_coords){assert(h==allocation);if(position_readable){Wr32(v[1],Bits(pos.x));Wr32(v[2],Bits(pos.y));Wr32(v[3],Bits(pos.z));}}
 else if(hash==driver){assert(h==allocation);if(driver_readable)Wr32(v[1],occupant);if(++driver_reads==switch_namespace_at)parked_visuals.h=allocation;}
 else if(hash==CREATE_CAR){assert(h==model&&!v[5]);Wr32(v[4],allocation);present=true;++created;if(!reuse_return)pos={Float(v[1]),Float(v[2]),Float(v[3]),0};}
 else if(hash==car_freeze||hash==car_collision||hash==SET_CAR_CAN_BE_DAMAGED){assert(h==allocation);++mutated;}
 else if(hash==car_move){assert(h==allocation);++moved;if(move_readback)pos={Float(v[1]),Float(v[2]),Float(v[3]),0};}
 else if(hash==SET_CAR_HEADING){assert(h==allocation);++headed;}
 else if(hash==delete_car){assert(OutVal(h)==allocation);++deleted;present=false;Wr32(h,0);}
 else if(hash==REQUEST_MODEL||hash==MARK_MODEL_AS_NO_LONGER_NEEDED){}else assert(false);
 return 0;
}
[[maybe_unused]] uint32_t CurrentCar(){if(!B(IS_CHAR_IN_ANY_CAR,{g.ped}))return 0;Wr32(Out(0),0);N(GET_CAR_CHAR_IS_USING,{g.ped,Out(0)});return OutVal(0);}
int main(){using namespace std::chrono;auto t=Clock::now(),now=t;bool combat_participation_ready=true,objective_guest=true,guest_cleanup_ready=true;
 HostStoryState story{};story.id=99;story.epoch=1;story.seen=t;story.active=true;guest_mission_gate().set_available(true);guest_mission_gate().set_launch_available(true);guest_mission_gate().frame(true,true,true,22,story);
 MissionActorReplicas objective_visuals;MissionActorSnapshot objective_snapshot{};objective_snapshot.id=99;objective_snapshot.epoch=1;objective_snapshot.candidate_revision=4;objective_snapshot.revision=1;objective_snapshot.seen=t;
 MissionActor a{};a.serial=7;a.kind=ActorCar;a.model=model;a.flags=ActorAlive|ActorVisual;a.candidate=1;a.health=900;a.pose=pos;objective_snapshot.actors={a};Pose own=pos;
 struct Client{bool queue_verified_mission_hit(const MissionActor&,uint8_t,Clock::time_point){assert(false);return false;}}client;
 auto step=[&](int millis){now=t+milliseconds(millis);objective_snapshot.seen=now;++objective_snapshot.revision;
'''
checks=r'''
 };
 objective_guest=false;step(0);assert(created==0);objective_guest=true;step(300);assert(created==1&&mutated==3&&moved==1&&headed==1);
#ifdef EXPECT_OLD_NAMESPACE
 switch_namespace_at=driver_reads+2;step(450);assert(parked_visuals.h==allocation&&moved==2&&headed==1);std::cout<<"Original Mac post-occupancy namespace change still allowed movement REPRO\n";return 0;
#endif
 // Pinned local CurrentCar wrapper prezeros a no-write result; the local
 // player is known seated, but the current car identity is unknown.
 local_seated=true;local_readable=false;step(450);
#ifdef EXPECT_OLD
 assert(moved==2&&headed==2);std::cout<<"Original Mac unknown local-current-car witness allowed mutation REPRO\n";return 0;
#else
 assert(moved==1&&headed==1&&mutated==3&&deleted==0);local_seated=false;step(600);assert(created==1&&moved==1);
 auto scope=[&](){++objective_snapshot.candidate_revision;};scope();step(900);assert(created==2&&mutated==6&&moved==2&&headed==2);local_readable=true;
 // Namespace changes during the *second* occupancy proof, immediately
 // before a regular movement; the actual move callback must never run.
 switch_namespace_at=driver_reads+2;step(1050);assert(parked_visuals.h==allocation&&moved==2&&headed==2&&mutated==6&&deleted==0);parked_visuals.h=0;switch_namespace_at=0;
 scope();step(1350);assert(created==3&&mutated==9&&moved==3&&headed==3);
 // Known local vehicle must be excluded even if cached local_car is zero.
 local_seated=true;current_car=allocation;step(1500);assert(moved==3&&headed==3&&mutated==9&&deleted==0);local_seated=false;current_car=0;
 scope();step(1800);assert(created==4&&moved==4&&headed==4&&mutated==12);
 driver_readable=false;step(1950);assert(moved==4&&headed==4&&mutated==12&&deleted==0);driver_readable=true;
 scope();step(2250);assert(created==5&&moved==5&&headed==5&&mutated==15);
 occupant=77;step(2400);assert(moved==5&&headed==5&&mutated==18&&deleted==0);occupant=0;
 scope();step(2700);assert(created==6&&moved==6&&headed==6&&mutated==21);
 // No move readback, no subsequent heading, no deletion of the abandoned handle.
 objective_snapshot.actors[0].pose.x=30;move_readback=false;step(2850);assert(moved==7&&headed==6&&pos.x==10);step(3000);assert(moved==7&&headed==6&&deleted==0);move_readback=true;objective_snapshot.actors[0].pose=a.pose;
 scope();step(3300);assert(created==7&&moved==8&&mutated==24);
 // During control/loading loss no native cleanup runs; after recovery a
 // now-foreign namespace must not receive any release mutations.
 guest_cleanup_ready=false;objective_guest=false;parked_visuals.h=allocation;step(3450);assert(mutated==24&&deleted==0);guest_cleanup_ready=true;step(3600);assert(mutated==24&&deleted==0);parked_visuals.h=0;
 objective_guest=true;scope();step(3900);assert(created==8&&mutated==27);objective_guest=false;step(4050);assert(deleted==1&&mutated==27);
 std::cout<<"Mac objective vehicle actual local exclusion, recheck after occupancy, post-move and safe cleanup PASS\n";
#endif
}
'''
with tempfile.TemporaryDirectory(prefix='llmp-mac-objective-car-') as name:
 d=Path(name);cpp=d/'fixture.cpp';exe=d/'fixture';cpp.write_text(mock+actual+checks)
 subprocess.run([os.environ.get('CXX','clang++'),'-std=c++20','-Wall','-Wextra','-Werror',*(['-DEXPECT_OLD']if '--old'in sys.argv else []),*(['-DEXPECT_OLD_NAMESPACE']if '--old-namespace'in sys.argv else []),'-I'+str(root/'game-adapters/liberty-pro-max'),str(cpp),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
