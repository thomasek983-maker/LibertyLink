#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the exact platform pool-proof callback, with fake memory, not GTA."""
import pathlib, subprocess, tempfile
ROOT=pathlib.Path(__file__).resolve().parents[1]
HEADER=r'''
#include "llmp_host_world.h"
#include <cassert>
#include <map>
using namespace llmp_native;using namespace std::chrono_literals;
static constexpr uint32_t exists=1,local_ped=0x101,driver_ped=0x202;
static uint32_t pool=0x20000,objects=0x30000,flags=0x40000;
static bool readable=true,occupied=false;
static uint32_t pmodel=0x20000;
static unsigned created=0,prepared=0,dropped=0;
static struct{uint32_t ped=local_ped;}g;
static uint32_t me=local_ped;
static bool B(uint32_t,std::initializer_list<uint32_t> args){auto h=*args.begin();return h==local_ped||(h==driver_ped&&occupied);}
namespace n {using Ped=uint32_t;bool DoesCharExist(Ped h){return B(exists,{h});}}
static EntityPoolAddresses windows_entity_pools(){return entity_pools_1080;}
static bool LLMPGuestRead(uint32_t a,void* out,uint32_t z){
 if(!readable)return false;
 if(a==flags&&z==3){uint8_t b[]={0x80,1,uint8_t(occupied?2:0x80)};std::memcpy(out,b,3);return true;}
 if(z!=4)return false;uint32_t v=0;
 if(a==entity_pools_1080.peds)v=pool;
 else if(a==pool)v=objects;else if(a==pool+4)v=flags;else if(a==pool+8)v=3;else if(a==pool+12)v=0x100;else if(a==pool+20)v=occupied?2:1;else return false;
 uint8_t b[]={uint8_t(v),uint8_t(v>>8),uint8_t(v>>16),uint8_t(v>>24)};std::memcpy(out,b,4);return true;
}
static bool windows_guest_read(uint32_t a,void* out,uint32_t z){return LLMPGuestRead(a,out,z);}
struct Driver {bool natives(){return true;}uint64_t scope(uint32_t car){return car+1000;}bool streaming(uint32_t){return false;}uint32_t model(uint32_t,uint32_t p){return p==driver_ped&&occupied?pmodel:0;}void prepare(uint32_t p){assert(p==driver_ped&&occupied);++prepared;}void drop(uint32_t p){assert(p==driver_ped&&occupied);++dropped;occupied=false;}};
int main(){Driver driver;TrafficDrivers state;auto t=Clock::now();auto occupant=[](uint32_t)->std::optional<uint32_t>{return occupied?driver_ped:0;};auto make=[](uint32_t,uint32_t m){occupied=true;pmodel=m;++created;return driver_ped;};
'''
BODY=r'''
 using SeatFn=decltype(occupant);using MakeFn=decltype(make);using ProofFn=decltype(proof);struct Ops:Driver {SeatFn& seat_;MakeFn& make_;ProofFn& proof_;std::optional<uint32_t> driver(uint32_t c){return seat_(c);}uint32_t make(uint32_t c,uint32_t m){return make_(c,m);}EntityPoolLayout proof(uint32_t p){return proof_(p);}} ops{{},occupant,make,proof};
 const HostSeat rider{1001,1,pmodel,0},empty{1001,0,0,0};
 state.seat(1,rider,t,ops);assert(created==1&&prepared==1&&state.is(1,driver_ped,t+10ms,ops));
 // The pool changes but a foreign ped has precisely the old handle/model/seat.
 objects+=0x100;state.seat(1,empty,t+20ms,ops);assert(occupied&&dropped==0&&!state.is(1,driver_ped,t+30ms,ops));
 state.seat(1,rider,t+3s,ops);assert(created==1);
 // New eligible car + confirmed birth is still allowed, then safe release.
 occupied=false;const HostSeat rider2{1002,1,pmodel,0};state.seat(2,rider2,t+4s,ops);assert(created==2&&prepared==2);state.leave(2,t+4010ms,ops);assert(dropped==1&&!occupied);
 // With a temporarily unreadable target witness, birth is abandoned without retry.
 readable=false;state.seat(3,HostSeat{1003,1,pmodel,0},t+5s,ops);assert(created==3&&prepared==2&&occupied);occupied=false;readable=true;state.seat(3,HostSeat{1003,1,pmodel,0},t+8s,ops);assert(created==3);
}
'''
for rel in ('game-adapters/liberty-pro-max/llmp_native_frame.inc','game-client/native_crossplay.inc'):
 s=(ROOT/rel).read_text();i=s.index(' traffic_driver_ops{');j=s.index('->EntityPoolLayout{',i);start=s.rfind('[',i,j);end=s.index('}};',j)+1;callback=s[start:end];assert 'driver_birth_cut' in callback and 'pool.unchanged' in callback
 with tempfile.TemporaryDirectory(prefix='ll-driver-pool-') as d:
  d=pathlib.Path(d);(d/'test.cpp').write_text(HEADER+'auto proof='+callback+';\n'+BODY)
  subprocess.run(['c++','-std=c++20','-Wall','-Wextra','-Werror','-Wno-unused-function','-Wno-unused-variable','-Wno-misleading-indentation','-I',str(ROOT/'game-adapters/liberty-pro-max'),str(d/'test.cpp'),'-o',str(d/'test')],check=True)
  subprocess.run([str(d/'test')],check=True)
 print(rel+': actual proof callback pool replacement + safe release + uncertain creation PASS')
