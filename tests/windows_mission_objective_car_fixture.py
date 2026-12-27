#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the actual Windows objective replica frame and native ABI mocks."""
from pathlib import Path
import os, subprocess,tempfile,sys
ROOT=Path(__file__).resolve().parents[1]
frame=(ROOT/'game-client/native_crossplay.inc').read_text()
a=frame.index('  const auto current_ped_model=');b=frame.index('  if(mission_combat_enabled()&&menu.active())client.pump_mission_hits',a)
actual=frame[a:b]
source=r'''
#include "llmp_native_net.h"
#include <cassert>
#include <cstdio>
using namespace llmp_native;
static constexpr uint32_t allocation=50,model=0x44;
static Pose pos{10,20,3,0};static bool exists=false,position_readable=true,driver_readable=true,seat_free=true,local_readable=true,reuse_return=false,move_readback=true;
static uint32_t missing=0,capacity=2;static int32_t driver=0,local_actual=0;
static unsigned created=0,mutated=0,moved=0,headed=0,deleted=0;
namespace n {
using Ped=int32_t;using Vehicle=int32_t;struct Vector3{float x,y,z;};constexpr int kPedTypeCivMale=4;
bool handler(uint32_t h){return h!=missing;}
bool DoesCharExist(uint32_t){return false;}uint32_t GetCharModel(uint32_t){return 0;}bool IsCharInAnyCar(uint32_t h){return h==1&&local_actual!=0;}bool IsCharDead(uint32_t){return false;}
bool IsModelInCdimage(uint32_t){return true;}bool IsThisModelAPed(uint32_t){return true;}void RequestModel(uint32_t){}bool HasModelLoaded(uint32_t){return true;}void MarkModelAsNoLongerNeeded(uint32_t){}
template<class R> R invoke(uint32_t h,uint32_t){assert(h==0x37C85316u||h==0x6EA92FD5u);return R(h==0x6EA92FD5u);}
void invoke(uint32_t h,uint32_t who,float* x,float* y,float* z){assert(h==0x2D432EABu&&who==allocation);if(position_readable){*x=pos.x;*y=pos.y;*z=pos.z;}}
void invoke(uint32_t,uint32_t,Vector3*){assert(false);}
void invoke(uint32_t h,uint32_t who,uint32_t* v){assert(h==0x4B6C2256u&&who==allocation);*v=1000;}
void invoke(uint32_t h,uint32_t who,int32_t* out){if(h==0x22457083u){assert(who==allocation);if(driver_readable)*out=driver;}else if(h==0x21CC647Fu){assert(who==1);if(local_readable)*out=local_actual;}else assert(false);}
void invoke(uint32_t,int,uint32_t,float,float,float,Ped*,bool){assert(false);}
void invoke(uint32_t h,uint32_t m,float x,float y,float z,Vehicle* out,bool net){assert(h==0x2F1D6843&&m==model&&!net);*out=allocation;exists=true;++created;if(!reuse_return)pos={x,y,z,0};}
void invoke(uint32_t,uint32_t,bool){assert(false);}
void invoke(uint32_t h,uint32_t who,float){assert(h==0x75E40528&&who==allocation);++headed;}
void SetBlockingOfNonTemporaryEvents(uint32_t,bool){assert(false);}void FreezeCharPosition(uint32_t,bool){assert(false);}void SetCharCollision(uint32_t,bool){assert(false);}void SetCharInvincible(uint32_t,bool){assert(false);}
void SetCharCoordinatesNoOffset(uint32_t,Vector3){assert(false);}void SetCharHeading(uint32_t,float){assert(false);}
void SetCharHealth(uint32_t,uint32_t){assert(false);}void ClearCharLastDamageEntity(uint32_t){assert(false);}
bool HasCharBeenDamagedByChar(uint32_t,uint32_t){return false;}void DeleteChar(Ped&){assert(false);}
bool DoesVehicleExist(uint32_t h){return h==allocation&&exists;}uint32_t GetCarModel(uint32_t h){assert(DoesVehicleExist(h));return model;}
bool IsCarPassengerSeatFree(uint32_t h,uint32_t s){assert(h==allocation&&s<capacity);return seat_free;}
void FreezeCarPosition(uint32_t h,bool){assert(h==allocation);++mutated;}void SetCarCollision(uint32_t h,bool){assert(h==allocation);++mutated;}void SetCarCanBeDamaged(uint32_t h,bool){assert(h==allocation);++mutated;}
void SetCarCoordinatesNoOffset(uint32_t h,Vector3 p){assert(h==allocation);++moved;if(move_readback)pos={p.x,p.y,p.z,0};}
void DeleteCar(Vehicle& h){assert(uint32_t(h)==allocation);++deleted;exists=false;h=0;}
}
struct Other{uint32_t h=0;bool uses(uint32_t x){return h&&x==h;}bool owns(uint32_t x){return uses(x);}};static Other zombie;
Other& online_zombie_wave(){return zombie;}
int main(){using namespace std::chrono;auto t=Clock::now(),now=t;
 const uint32_t me=1;bool combat_participation_ready=true,objective_guest=true,full_replica=true,guest_cleanup_ready=true,cars_ready=true,car_natives=true;
 [[maybe_unused]] auto occupied_car=[](uint32_t){return !driver_readable||driver||capacity>8||!seat_free;};[[maybe_unused]] auto raw_seats=[](n::Vehicle){return capacity;};Other ambient_peds;[[maybe_unused]] Other parked_visuals;struct Avatar{uint32_t ped=0,car=0;};std::array<Avatar,1>avatars{};[[maybe_unused]] uint32_t local_car=0;
 HostStoryState story{};story.id=99;story.epoch=1;story.seen=t;story.active=true;guest_mission_gate().set_available(true);guest_mission_gate().set_launch_available(true);guest_mission_gate().frame(true,true,true,22,story);
 MissionActorReplicas objective_visuals;MissionActorSnapshot objective_snapshot{};objective_snapshot.id=99;objective_snapshot.epoch=1;objective_snapshot.candidate_revision=4;objective_snapshot.revision=1;objective_snapshot.seen=t;
 MissionActor a{};a.serial=7;a.kind=ActorCar;a.model=model;a.flags=ActorAlive|ActorVisual;a.candidate=1;a.health=900;a.pose=pos;objective_snapshot.actors={a};Pose own=pos;
 struct Client {bool queue_verified_mission_hit(const MissionActor&,uint8_t,Clock::time_point){assert(false);return false;}} client;
 auto step=[&](int millis){now=t+milliseconds(millis);objective_snapshot.seen=now;++objective_snapshot.revision;
''' + actual + r'''
 };
 full_replica=false;step(0);assert(created==0);full_replica=true;step(300);assert(created==1&&mutated==3&&moved==1&&headed==1);
 pos.x=500;step(450);
#ifdef EXPECT_OLD
 assert(moved==2&&headed==2&&pos.x==10);std::puts("Original Windows same-model recycled/far objective vehicle moved REPRO");return 0;
#else
 assert(moved==1&&headed==1&&mutated==3&&deleted==0);pos=a.pose;step(600);assert(moved==1&&created==1);
 // Reused returned allocation already in another replica/owner namespace.
 auto scope=[&](){++objective_snapshot.candidate_revision;};scope();parked_visuals.h=allocation;step(900);assert(created==2&&mutated==3&&moved==1&&deleted==0);parked_visuals.h=0;
 scope();avatars[0].car=allocation;step(1200);assert(created==3&&mutated==3&&moved==1&&deleted==0);avatars[0].car=0;
 scope();local_car=allocation;step(1500);assert(created==4&&mutated==3&&moved==1&&deleted==0);local_car=0;
 scope();local_actual=99;local_readable=false;step(1800);assert(created==5&&mutated==3&&moved==1&&deleted==0);local_actual=0;local_readable=true;
 // Unknown coordinate or seat read must abandon without unfreeze, damage toggle or delete.
 scope();position_readable=false;step(2100);assert(created==6&&mutated==3&&moved==1&&deleted==0);position_readable=true;
 scope();driver_readable=false;step(2400);assert(created==7&&mutated==3&&moved==1&&deleted==0);driver_readable=true;
 scope();capacity=0xffffffffu;step(2700);assert(created==8&&mutated==3&&moved==1&&deleted==0);capacity=2;
 scope();missing=0x1BDA0DA5u;step(3000);assert(created==9&&mutated==3&&moved==1&&deleted==0);missing=0;
 // A proven allocation can move, but heading is gated on actual post-move pose.
 scope();step(3300);assert(created==10&&mutated==6&&moved==2&&headed==2);objective_snapshot.actors[0].pose.x=20;move_readback=false;step(3450);assert(moved==3&&headed==2&&pos.x==10);move_readback=true;step(3600);assert(moved==3&&headed==2&&deleted==0);objective_snapshot.actors[0].pose=a.pose;
 // A previously proven occupied allocation can relinquish, never delete.
 scope();step(3900);assert(created==11&&mutated==9&&moved==4&&headed==3);driver=77;step(4050);assert(mutated==12&&deleted==0&&moved==4);driver=0;
 // Confirmed empty owned allocation cleans up normally; unrelated local/other handle never does.
 scope();step(4350);assert(created==12&&mutated==15&&moved==5&&headed==4);scope();objective_snapshot.actors.clear();step(4500);assert(deleted==1&&mutated==15);
 objective_snapshot.actors={a};scope();step(4800);assert(created==13&&mutated==18);parked_visuals.h=allocation;scope();objective_snapshot.actors.clear();step(4950);assert(deleted==1&&mutated==18);parked_visuals.h=0;
 objective_snapshot.actors={a};scope();pos.x=500;reuse_return=true;step(5250);assert(created==14&&mutated==18&&moved==6&&deleted==1);reuse_return=false;
 scope();step(5550);assert(created==15&&mutated==21);driver_readable=false;step(5700);assert(mutated==21&&deleted==1);driver_readable=true;
 std::puts("Windows objective car exact creation, ownership, post-move heading, occupancy and safe cleanup PASS");
#endif
}
'''
with tempfile.TemporaryDirectory() as d:
 p=Path(d)/'fixture.cpp';p.write_text(source);exe=Path(d)/'fixture'
 subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-Wall','-Wextra','-Werror',*(['-DEXPECT_OLD']if '--old'in sys.argv else []),'-isystem',str(ROOT/'game-adapters/liberty-pro-max'),str(p),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
