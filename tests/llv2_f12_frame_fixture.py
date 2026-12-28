#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Actual Mac/Win F12 blocks extracted against strict fake native calls."""
from pathlib import Path
import tempfile,subprocess,os
root=Path(__file__).resolve().parents[1]
common=r'''
#include "llmp_native_net.h"
#include <cassert>
#include <cstdio>
using namespace llmp_native;
struct Avatar{uint64_t id=42;uint32_t car=20,ped=2,car_kind=5,car_serial=41;};
static Avatar av;
static std::array<Avatar,1> avatars{av};
static WorldEntity seats;
static unsigned warps=0,lastseat=99;
static Clock::time_point now=Clock::now();
struct ClientMock{
 std::array<Remote,1> peers{};
 HostStoryState state{};
 const WorldEntity* world_entity(uint64_t id){assert(id==42);return &seats;}
 HostStoryState story(Clock::time_point){return state;}
} client;
struct Menu{bool open(){return false;}} menu;
struct SeatIntents{void mark(uint32_t car,uint32_t ped,Clock::time_point){assert(car==20&&ped==1);}} seat_intents;
bool car_ours(const Avatar& q){return q.car==20;}
bool ours(const Avatar& q){return q.ped==2;}
unsigned max_seats(uint32_t h){assert(h==20);return 3;}
void warp(unsigned seat){++warps;lastseat=seat;}
'''
mac=r'''
struct{uint32_t ped=1;}g;
uint32_t out=0;uint32_t Out(int){return 0;}uint32_t OutVal(int){return out;}void Wr32(uint32_t,uint32_t v){out=v;}
constexpr uint32_t driver=0x22457083;
void N(uint32_t h,std::initializer_list<uint32_t> vals){auto v=std::vector<uint32_t>(vals);if(h==driver){assert(v[0]==20);out=2;}else{assert(h==0x172376FE&&v[0]==1&&v[1]==20);warp(v[2]);}}
bool seat_free(uint32_t h,uint32_t){assert(h==20);return true;}
uint32_t ped_car(uint32_t p){assert(p==2);return 20;}
Pose car_position(uint32_t h){assert(h==20);return {10,10,10,0};}
bool Pressed(int){return true;}void exit_car(uint32_t,Pose){assert(false);}
void WarnF(const char*){}
'''
win=r'''
static uint32_t me=1;
static bool menu_reentry=false; // the frame's re-entry flag, sampled before
static bool physical_f12=true; // eagerly sampled edge, before native checks
static struct{uintptr_t window=1;} trainer_edges;
static uintptr_t LLMPTrainerFocusedWindow(){return 1;}
namespace log{void info(const char*){}}
namespace n {
struct V{float x,y,z;};
uint32_t GetDriverOfCar(uint32_t h){assert(h==20);return 2;}
bool IsCharInAnyCar(uint32_t p){assert(p==2);return true;}
uint32_t StoreCarCharIsInNoSave(uint32_t p){assert(p==2);return 20;}
V GetCarCoordinates(uint32_t h){assert(h==20);return {10,10,10};}
bool IsCarPassengerSeatFree(uint32_t h,uint32_t){assert(h==20);return true;}
void WarpCharIntoCarAsPassenger(uint32_t p,uint32_t h,uint32_t seat){assert(p==1&&h==20);warp(seat);}
void WarpCharFromCarToCoord(uint32_t,V){assert(false);}
}
'''
cases=r'''
int main(){
 bool connected=true;uint32_t local_car=0;Pose own{10,10,10,0};
 auto frame=[&](){
ACTUAL
 };
 auto run=[&](uint32_t model,uint32_t serial,uint32_t replica,uint32_t mapserial,bool mission,bool prior_named=false){
  avatars[0].car_kind=model;avatars[0].car_serial=replica;
  auto& r=client.peers[0];r={};r.id=42;r.seen=now;r.named_vehicle_seen=prior_named;r.goal={10,10,10,0,model,42,0,serial};
  seats={};seats.id=seats.owner=42;seats.kind=WorldPlayer;seats.op=WorldSpawn;seats.seen=now;
  if(mapserial)add_driver_seat_map(seats,{model,mapserial,3,1});
  client.state={};client.state.id=42;client.state.active=mission;warps=0;lastseat=99;frame();
 };
 const uint32_t unlisted=0x9b909c94u;
 run(unlisted,42,42,42,false);assert(warps==1&&lastseat==1);
 run(unlisted,42,42,42,true);assert(warps==1&&lastseat==1);
 for(uint32_t model:{5u,unlisted}){
  run(model,42,41,41,false);assert(!warps);
  run(model,42,42,41,false);assert(!warps);
  run(model,42,42,0,false);assert(!warps);
 }
 run(5,0,41,0,false,true);assert(!warps);
 run(5,0,0,0,false);assert(warps==1&&lastseat==0); // legacy roaming
 run(5,0,0,0,true);assert(!warps);
REENTRY puts("actual F12 donor generation and exact blocked seat PASS");
}
'''
for label,path,decl in [('Mac','game-adapters/liberty-pro-max/llmp_native_frame.inc',mac),('Win','game-client/native_crossplay.inc',win)]:
  src=(root/path).read_text();i=src.index('const bool ride_pressed=');e=src.index('// LLV1 host:',i);code=src[i:e]
  with tempfile.TemporaryDirectory(prefix='llv2-f12-',dir=os.environ.get('TMPDIR')) as tmp:
    f=Path(tmp)/'test.cpp';f.write_text((common+decl+cases.replace('ACTUAL',code).replace('REENTRY',' menu_reentry=true;physical_f12=false;run(unlisted,42,42,42,false);assert(!warps);menu_reentry=false;physical_f12=true;run(unlisted,42,42,42,false);assert(warps==1);\n' if label=='Win' else '')).replace('namespace log','namespace fixture_log').replace('log::info(','fixture_log::info('));exe=Path(tmp)/'test'
    subprocess.run([os.environ.get('CXX','/usr/bin/clang++'),'-std=c++20','-Wall','-Wextra','-Werror','-isystem',str(root/'game-adapters/liberty-pro-max'),str(f),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
    print(label,'PASS')
