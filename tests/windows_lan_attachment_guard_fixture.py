#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compile actual Windows native frame slices with deterministic native readbacks.
Public source review origin 0821689f04c5b89004bfce6b3648e94e5fdc16d1;
private mount/seat ownership semantics preserved. No game or network.
"""
from pathlib import Path
import os,subprocess,tempfile
ROOT=Path(__file__).resolve().parents[1]
frame=(ROOT/'game-client/native_crossplay.inc').read_text()
def part(start,end):
 i=frame.index(start);return frame[i:frame.index(end,i)]
source=r'''
#include "llmp_native_net.h"
#include "llmp_host_world.h"
#include <cassert>
#include <iostream>
using namespace llmp_native;
namespace n {
using Ped=int;using Vehicle=int;struct Vector3{float x,y,z;};
int local=0,driver=0,inside=0,local_exits=0,remote_exits=0,deletes=0,restores=0;unsigned capacity=3;bool passenger=false,npc=false,stuck=false;
std::vector<uint32_t> released;
bool handler(uint32_t){return true;}template<class T>T invoke(uint32_t,int){return T(false);}
bool DoesCharExist(int p){return p==2;}uint32_t GetCharModel(int){return 123;}
extern bool alive;bool DoesVehicleExist(int c){return alive&&c==20;}uint32_t GetCarModel(int){return car_hash(1);}
bool IsCharInAnyCar(int p){return p==1?local!=0:p==2&&inside!=0;}
int StoreCarCharIsInNoSave(int p){return p==1?local:inside;}int GetDriverOfCar(int){return driver;}
uint32_t GetMaximumNumberOfPassengers(int){return capacity;}
bool IsCarPassengerSeatFree(int,unsigned s){return !(passenger&&s==0)&&!(npc&&s==1);}
int GetCharInCarPassengerSeat(int,unsigned s){return passenger&&s==0?1:33;}
void invoke(uint32_t,int*){assert(false);}
void invoke(uint32_t hash,int,int* out){assert(hash==0x22457083u);*out=driver;}
void invoke(uint32_t hash,int,uint32_t* out){assert(hash==0x554014F1u);*out=capacity;}
Vector3 GetCarCoordinates(int){return {10,20,3};}float GetCarHeading(int){return 4;}
void WarpCharFromCarToCoord(int p,Vector3){if(p==1){++local_exits;local=0;passenger=false;}else{++remote_exits;if(!stuck){inside=0;if(driver==2)driver=0;}}}
bool alive=true;void DeleteCar(int& v){++deletes;alive=false;v=0;}
void FreezeCarPosition(int,bool v){if(!v)++restores;}void SetCarCollision(int,bool){}void SetCarCanBeDamaged(int,bool){}
void MarkModelAsNoLongerNeeded(uint32_t m){released.push_back(m);}
}
int main(){
 const int me=1;bool car_natives=true,cars_ready=true;auto now=Clock::now();
''' + part('  struct Avatar {','  static MissionActorReplicas') + r'''
 Client client;auto& a=avatars[0];a.id=99;a.ped=2;a.model=123;a.car=20;a.car_kind=1;
 auto& peer=client.peers[0];peer.id=99;peer.goal={10,20,3,4,1,99,0};peer.seen=now;
''' + part('  auto ped_identity=','  if(cars_ready&&local_car){') + r'''
 int local_car=20;Pose own{};auto classify=[&]{own={};
''' + part('  if(cars_ready&&local_car){','  if(own.seat){') + r'''
 };
 n::local=20;n::passenger=true;n::driver=0;n::inside=0;classify();assert(!own.seat);
 n::driver=2;n::inside=20;classify();assert(own.seat==1&&own.owner==99);
 peer.seen=now-std::chrono::seconds(4);classify();assert(!own.seat);peer.seen=now;
 n::driver=33;classify();assert(!own.seat);
''' + part('  auto occupied_car=','  if(!scan_parked)') + part('  auto release_car=','  auto remove_blip=') + r'''
 n::driver=1;n::passenger=false;n::inside=0;release_car(a);assert(!n::local_exits&&!n::deletes&&n::restores==1&&!a.car);
 a.car=20;a.car_kind=1;a.car_serial=12;n::driver=0;n::local=0;n::capacity=9;release_car(a);assert(!n::deletes&&n::restores==2);
 a.car=20;a.car_kind=1;a.car_serial=12;n::capacity=3;n::npc=true;release_car(a);assert(!n::deletes&&n::restores==3);
 a.car=20;a.car_kind=1;a.car_serial=12;n::npc=false;n::driver=2;n::inside=20;n::stuck=true;release_car(a);assert(!n::deletes&&n::restores==4);
 a.car=20;a.car_kind=1;a.car_serial=12;n::driver=0;n::inside=0;n::stuck=false;release_car(a);release_car(a);assert(n::deletes==1&&!a.car);
 RemoteAvatarModels avatar_models;auto settle=[&](std::array<uint32_t,3> needed_ped_models){
 avatar_models.begin(1,2,3,[&](uint32_t h){n::MarkModelAsNoLongerNeeded(h);});
 for(size_t i=0;i<needed_ped_models.size();++i)if(needed_ped_models[i])avatar_models.need(i,needed_ped_models[i],[](uint32_t){});
''' + part('  avatar_models.finish','  if(!menu.active()&&std::none_of') + r'''
 };
 settle({9,9,10});settle({10,9,0});assert(n::released.empty());settle({10,0,0});assert(n::released==std::vector<uint32_t>{9});settle({});settle({});assert((n::released==std::vector<uint32_t>{9,10}));
 std::cout<<"Windows actual-frame driver attachment, stale donor, local takeover, unknown/occupied cleanup, pending model retirement PASS\n";
}
'''
with tempfile.TemporaryDirectory(prefix='ll-driver-',dir=os.environ.get('TMPDIR')) as tmp:
 p=Path(tmp);(p/'fixture.cpp').write_text(source);exe=p/'fixture';subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-Wall','-Wextra','-Werror','-isystem',str(ROOT/'game-adapters/liberty-pro-max'),str(p/'fixture.cpp'),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
