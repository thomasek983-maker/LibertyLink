#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compile the actual Windows objective-ped frame with pinned native ABI mocks."""
from pathlib import Path
import os, subprocess,tempfile
ROOT=Path(__file__).resolve().parents[1]
frame=(ROOT/'game-client/native_crossplay.inc').read_text()
a=frame.index('  const auto current_ped_model=');b=frame.index('  if(mission_combat_enabled()&&menu.active())client.pump_mission_hits',a)
actual=frame[a:b]
source=r'''
#include "llmp_native_net.h"
#include <cassert>
#include <cstdio>
using namespace llmp_native;
static uint32_t allocation=50,model=0x44,health=1000;static Pose pos{10,20,3,0};
static bool exists=false,seated=false,wrong_ped=false,unknown=false,readable=true,damage=true,recycle_on_health=false;
static unsigned created=0,mutated=0,moved=0,headed=0,cleared=0,restored=0,deleted=0,queued=0;
namespace n {
using Ped=uint32_t;using Vehicle=uint32_t;struct Vector3{float x,y,z;}; constexpr int kPedTypeCivMale=4;
bool handler(uint32_t h){return readable||h!=0x2B5C06E6u;}
bool DoesCharExist(uint32_t h){return h==allocation&&exists;}
uint32_t GetCharModel(uint32_t h){assert(DoesCharExist(h));return model;}
bool IsCharInAnyCar(uint32_t h){return h==allocation&&seated;}
bool IsCharDead(uint32_t h){assert(h==allocation);return health==0;}
bool IsModelInCdimage(uint32_t){return true;}bool IsThisModelAPed(uint32_t){return true;}void RequestModel(uint32_t){}bool HasModelLoaded(uint32_t){return true;}void MarkModelAsNoLongerNeeded(uint32_t){}
template<class R> R invoke(uint32_t h,uint32_t){assert(h==0x37C85316u||h==0x6EA92FD5u);return R(h==0x37C85316u?wrong_ped:true);}
void invoke(uint32_t h,uint32_t who,float* x,float* y,float* z){assert(h==0x2B5C06E6u&&who==allocation);if(!unknown){*x=pos.x;*y=pos.y;*z=pos.z;}}
void invoke(uint32_t h,uint32_t who,uint32_t* v){assert(h==0x4B6C2256u&&who==allocation);*v=health;if(recycle_on_health){pos.x=500;recycle_on_health=false;}}
void invoke(uint32_t h,int type,uint32_t m,float x,float y,float z,Ped* out,bool net){assert(h==0x4A673763u&&type==4&&!net);*out=allocation;exists=true;model=m;++created;if(!wrong_ped)pos={x,y,z,0};}
void invoke(uint32_t,uint32_t,float,float,float,Vehicle*,bool){assert(false);}
void invoke(uint32_t h,uint32_t who,bool){assert(h==0x440D0A91u&&who==allocation);++mutated;}
void invoke(uint32_t,uint32_t,float){assert(false);}
void invoke(uint32_t,uint32_t,Vector3*){assert(false);}
void SetBlockingOfNonTemporaryEvents(uint32_t,bool){++mutated;}void FreezeCharPosition(uint32_t,bool){++mutated;}void SetCharCollision(uint32_t,bool){++mutated;}void SetCharInvincible(uint32_t,bool){++mutated;}
void SetCharCoordinatesNoOffset(uint32_t h,Vector3 p){assert(h==allocation);++moved;pos={p.x,p.y,p.z,0};}void SetCharHeading(uint32_t,float){++headed;}
void SetCharHealth(uint32_t h,uint32_t value){assert(h==allocation);++restored;health=value;}void ClearCharLastDamageEntity(uint32_t h){assert(h==allocation);++cleared;}
bool HasCharBeenDamagedByChar(uint32_t h,uint32_t me){assert(h==allocation&&me==1);return damage;}void DeleteChar(Ped& h){assert(h==allocation);++deleted;exists=false;h=0;}
bool IsCarPassengerSeatFree(uint32_t,uint32_t){assert(false);return false;}
bool DoesVehicleExist(uint32_t){return false;}uint32_t GetCarModel(uint32_t){return 0;}void FreezeCarPosition(uint32_t,bool){assert(false);}void SetCarCollision(uint32_t,bool){assert(false);}void SetCarCanBeDamaged(uint32_t,bool){assert(false);}void SetCarCoordinatesNoOffset(uint32_t,Vector3){assert(false);}void DeleteCar(Vehicle&){assert(false);}
}
struct Other{uint32_t h=0;bool uses(uint32_t x){return h&&x==h;}bool owns(uint32_t x){return uses(x);}};static Other zombie;
Other& online_zombie_wave(){return zombie;}
int main(){using namespace std::chrono;setenv("LLMP_SYNC_MISSION_COMBAT","1",1);auto t=Clock::now(),now=t;
 const uint32_t me=1;bool combat_participation_ready=true,objective_guest=true,full_replica=true,guest_cleanup_ready=true,cars_ready=true,car_natives=true;
 auto raw_seats=[](n::Vehicle){assert(false);return 0xffffffffu;};Other ambient_peds,parked_visuals;uint32_t local_car=0;struct Avatar{uint32_t ped=0,car=0;};std::array<Avatar,1>avatars{};
 HostStoryState story{};story.id=99;story.epoch=1;story.seen=t;story.active=true;guest_mission_gate().set_available(true);guest_mission_gate().set_launch_available(true);guest_mission_gate().frame(true,true,true,22,story);
 MissionActorReplicas objective_visuals;MissionActorSnapshot objective_snapshot{};objective_snapshot.id=99;objective_snapshot.epoch=1;objective_snapshot.candidate_revision=4;objective_snapshot.revision=1;objective_snapshot.seen=t;
 MissionActor a{};a.serial=7;a.kind=ActorPed;a.model=model;a.flags=ActorAlive|ActorVisual|ActorCombat;a.candidate=1;a.health=100;a.pose=pos;objective_snapshot.actors={a};Pose own=pos;
 struct Client {bool queue_verified_mission_hit(const MissionActor& a,uint8_t d,Clock::time_point){assert(a.serial==7&&d==20);++queued;return true;}} client;
 auto step=[&](int millis){now=t+milliseconds(millis);objective_snapshot.seen=now;++objective_snapshot.revision;
''' + actual + r'''
 };
 // SAFE/player-tasks no ped creation. Exact full guest mode tracks genuine local allocation.
 full_replica=false;step(0);assert(created==0);full_replica=true;step(300);assert(created==1&&health==1000&&queued==0&&moved==1&&headed==1);
 health=980;step(450);assert(queued==1&&health==1000);const auto moved_before=moved,cleared_before=cleared,restored_before=restored,deleted_before=deleted;
 // A far same-model recycled handle cannot move, heal, queue or delete; no resurrection in same candidate.
 pos.x=500;health=980;step(600);assert(moved==moved_before&&queued==1&&cleared==cleared_before&&restored==restored_before&&deleted==deleted_before);pos=a.pose;step(850);assert(moved==moved_before&&queued==1&&created==1);
 // New scope permits reallocation, but a returned handle already owned by another subsystem must retire without mutations.
 ++objective_snapshot.candidate_revision;ambient_peds.h=allocation;const auto mutation_before=mutated;step(1150);assert(created==2&&mutated==mutation_before&&moved==moved_before&&deleted==deleted_before);ambient_peds.h=0;step(1450);assert(created==2&&queued==1);
 // Missing native/unknown coordinates cannot establish ownership, including creation.
 ++objective_snapshot.candidate_revision;readable=false;step(1750);assert(created==3&&mutated==mutation_before&&moved==moved_before);readable=true;unknown=true;++objective_snapshot.candidate_revision;step(2050);assert(created==4&&mutated==mutation_before&&deleted==deleted_before);unknown=false;
 // A handle recycled during health read cannot create a hit or restore health.
 ++objective_snapshot.candidate_revision;step(2350);assert(created==5);health=980;const auto r=restored,c=cleared;recycle_on_health=true;step(2500);assert(queued==1&&restored==r&&cleared==c);
 std::puts("Windows exact mission ActorPed ownership, attributed hit, retired reuse, absent native and safe mode PASS");
}
'''
with tempfile.TemporaryDirectory() as d:
 p=Path(d)/'fixture.cpp';p.write_text(source);exe=Path(d)/'fixture'
 subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-Wall','-Wextra','-Werror','-isystem',str(ROOT/'game-adapters/liberty-pro-max'),str(p),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
