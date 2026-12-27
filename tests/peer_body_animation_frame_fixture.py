#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Actual peer-body frame slices with deterministic native readbacks, not live GTA."""
from pathlib import Path
import os, subprocess, tempfile
ROOT=Path(__file__).resolve().parents[1]
common=r'''
#include "llmp_native_net.h"
#include "llmp_host_world.h"
#include "llmp_host_car.h"
#include <cassert>
#include <iostream>
using namespace llmp_native;
using namespace std::chrono;
static bool down=false,getting_up=false,dead=false,seated=false,owner=true;
static uint32_t missing=0,equipped=0;static bool equip_fails=false,weapon_unknown=false,down_after_equipped=false;
static unsigned moved=0,aimed=0,cleared=0,corrected=0,headed=0,weapons=0,fired=0,healths=0,exited=0;
static uint32_t last_mode=0;
static Pose here{10,20,3,4};
static void reset_calls(){moved=aimed=cleared=corrected=headed=weapons=fired=healths=exited=last_mode=0;}
static bool quiet(){return !moved&&!aimed&&!cleared&&!corrected&&!headed&&!weapons&&!fired&&!healths&&!exited;}
static bool has(uint32_t h){return h!=missing;}
'''
mac=r'''
struct Ctx{};Ctx ctx;Ctx* g_c=&ctx;namespace natives{bool Find(Ctx&,uint32_t h){return has(h);}}
constexpr uint32_t coords=0x2B5C06E6,heading=0x46B5523B,move=0x57C758F0,IS_CHAR_IN_ANY_CAR=0x71184DA3;
static uint32_t out[8];uint32_t Out(int i){return unsigned(i);}uint32_t OutVal(int i){return out[i];}void Wr32(uint32_t i,uint32_t v){out[i]=v;}
uint32_t Bits(float f){return fbits(f);}float Float(uint32_t f){return unbits(f);}
bool B(uint32_t h,std::initializer_list<uint32_t> v){
 assert(has(h)&&*v.begin()==2);
 switch(h){case IS_CHAR_IN_ANY_CAR:return seated;case 0x3E251ADEu:return down;case 0x6A6B4F18u:return dead;case 0x4A906237u:return getting_up;default:assert(false);return false;}
}
uint32_t N(uint32_t h,std::initializer_list<uint32_t> args){
 assert(*args.begin()==2);auto a=std::vector<uint32_t>(args);
 switch(h){
 case coords:Wr32(a[1],Bits(here.x));Wr32(a[2],Bits(here.y));Wr32(a[3],Bits(here.z));break;
 case 0x19591255u:++moved;last_mode=a[4];assert(a[5]==700);break;
 case 0x0AA202B0u:++aimed;assert(a[4]==600);break;
 case 0x4AB470F3u:++cleared;break;
 case heading:++headed;break;case move:++corrected;break;
 case 0x6BA520F0u:++weapons;if(!equip_fails)equipped=0;break;
 case 0x03E90416u:++weapons;break;
 case 0x6CF44DD6u:++weapons;if(!equip_fails)equipped=a[1];break;
 case 0x5AB8289Fu:assert(has(h));if(!weapon_unknown)Wr32(a[1],equipped);if(down_after_equipped)down=true;break;
 case 0x25BB7D67u:++fired;break;case 0x575E2880u:++healths;break;
 default:assert(false);
 }
 return 0;
}
void exit_car(uint32_t h,Pose){assert(h==2);++exited;}
'''
win=r'''
namespace n{
using Ped=int;using Vehicle=int;struct Vector3{float x,y,z;};
enum class MoveState:unsigned{};
bool handler(uint32_t h){return has(h);}
bool IsCharInAnyCar(Ped h){assert(h==2&&has(0x71184DA3));return seated;}
bool IsPedRagdoll(Ped h){assert(h==2&&has(0x3E251ADE));return down;}
bool IsCharDead(Ped h){assert(h==2&&has(0x6A6B4F18));return dead;}
bool IsCharGettingUp(Ped h){assert(h==2&&has(0x4A906237));return getting_up;}
void TaskGoStraightToCoord(Ped h,Vector3,MoveState mode,uint32_t duration){assert(h==2&&duration==700);++moved;last_mode=unsigned(mode);}
void TaskAimGunAtCoord(Ped h,Vector3,uint32_t duration){assert(h==2&&duration==600);++aimed;}
void ClearCharTasks(Ped h){assert(h==2);++cleared;}
void SetCharHeading(Ped h,float){assert(h==2);++headed;}
void SetCharCoordinatesNoOffset(Ped h,Vector3){assert(h==2);++corrected;}
void RemoveAllCharWeapons(Ped h){assert(h==2);++weapons;if(!equip_fails)equipped=0;}
void GiveWeaponToChar(Ped h,uint32_t,uint32_t){assert(h==2);++weapons;}
void SetCurrentCharWeapon(Ped h,uint32_t id){assert(h==2);++weapons;if(!equip_fails)equipped=id;}
void FirePedWeapon(Ped h,Vector3){assert(h==2);++fired;}
void SetCharHealth(Ped h,uint16_t){assert(h==2);++healths;}
void WarpCharFromCarToCoord(Ped h,Vector3){assert(h==2);++exited;}
void invoke(uint32_t hash,Ped h,uint32_t* out){assert(hash==0x5AB8289F&&h==2&&has(hash));if(!weapon_unknown)*out=equipped;if(down_after_equipped)down=true;}
void invoke(uint32_t hash,Ped h,float* x,float* y,float* z){assert(hash==0x2B5C06E6&&h==2);*x=here.x;*y=here.y;*z=here.z;}
}
'''
for platform,path,decl in [('Mac','game-adapters/liberty-pro-max/llmp_native_frame.inc',mac),('Windows','game-client/native_crossplay.inc',win)]:
 frame=(ROOT/path).read_text()
 def part(a,b):
  i=frame.index(a);return frame[i:frame.index(b,i)]
 actual_avatar=part('struct Avatar {','\n').strip()
 actual_motion=part('const bool foot_state_readable=','if(cars_ready&&driving(r.goal)&&fresh_remote_driver')
 source=common+decl+actual_avatar+r'''
int main(){[[maybe_unused]] HostCarGrants host_car_grants;
 Avatar a{};a.ped=2;a.id=22;a.model=100;a.current=here;
 Remote r{};r.id=22;r.goal=here;
 WorldEntity e{};e.id=e.owner=22;e.kind=WorldPlayer;e.op=WorldSpawn;e.model=100;e.x=here.x;e.y=here.y;e.z=here.z;e.health=180;e.vx=3;
 const auto* meta=&e;bool cars_ready=false;const auto vehicle_here=[](uint32_t){return true;};
 [[maybe_unused]] bool safe_replica=false,full_replica=true;
 auto ours=[&](const Avatar& av){return owner&&av.ped==2&&!av.ped_retire.active&&!av.car_retire.active;};
 const auto start=Clock::time_point{}+seconds(10);
 auto tick=[&](unsigned ms,bool fresh=true){auto now=start+milliseconds(ms);r.seen=now;e.seen=fresh?now:now-seconds(1);reset_calls();
 for(int i=0;i<1;++i){
'''+actual_motion+r'''
 }
 };
 e.vx=1;tick(0);assert(moved==1&&last_mode==2&&healths==1&&!aimed);
 // Recovery readbacks veto every foot action even when the owner sends fresh run/fire.
 down=true;e.vx=3;e.animation=7;e.state=8;e.health=160;tick(50);assert(quiet());
 tick(1000);assert(quiet());
 down=false;getting_up=true;tick(1040);assert(quiet());
 getting_up=false;tick(1100);assert(quiet());tick(1300);assert(quiet());tick(1499);assert(quiet());
 e.state=0;tick(1500);assert(moved==1&&last_mode==3&&weapons==3&&equipped==7&&healths==1&&!fired);
 // The sender's observed ragdoll cannot cause movement or weapon/hit callbacks either.
 e.state=16|8;e.animation=9;here.x+=10;tick(1520);assert(cleared==1&&!corrected&&!headed&&!weapons&&!fired&&!healths);
 here=a.current;e.state=32;e.vx=0;e.animation=7;tick(1720);assert(aimed==1&&!moved);
 // Late metadata must not change weapons/health, replay aim or fire.
 e.animation=9;e.state=32|8;e.health=120;tick(1730,false);assert(cleared==1&&!aimed&&!weapons&&!fired&&!healths);
 e.state=32|8;e.x+=7;tick(1750);assert(!aimed&&!weapons&&!fired&&!healths);e.x=a.current.x;
 e.id=e.owner=33;e.vx=6;tick(1760);assert(!moved&&!aimed&&!weapons&&!fired&&!healths);e.id=e.owner=22;e.vx=0;
 equip_fails=true;tick(1770);assert(!aimed&&!fired&&weapons==3&&equipped==7);equip_fails=false;
 // A missing current-weapon native cannot prove aim, even with owner metadata.
 missing=0x5AB8289Fu;e.animation=10;tick(1780);assert(!aimed&&!fired&&!weapons);missing=0;
 weapon_unknown=true;e.animation=11;tick(1790);assert(!aimed&&!fired&&!weapons);weapon_unknown=false;
 e.animation=0xffffffffu;tick(1795);assert(!aimed&&!fired&&!weapons);e.animation=11;
 owner=false;tick(1796);assert(quiet());owner=true;
 missing=0x3E251ADEu;tick(1800);assert(quiet());missing=0;
 e.state=0;e.vx=5;tick(1810);assert(quiet());tick(2010);assert(quiet());tick(2209);assert(quiet());
 tick(2210,false);assert(!moved&&!aimed&&!weapons&&!fired&&!healths);
 tick(2410);assert(moved==1&&last_mode==4);
 down_after_equipped=true;e.animation=12;tick(2420);assert(!moved&&!aimed&&!cleared&&!corrected&&!headed&&!weapons&&!fired&&!healths);
 down_after_equipped=false;down=false;
 // Explicit dead and seated readback never get overridden by foot tasks or corrections.
 dead=true;tick(2430);assert(quiet());dead=false;
 seated=true;tick(2500);assert(quiet());seated=false;
 tick(2600);assert(quiet());tick(2800);assert(quiet());tick(3000);assert(moved==1);
 // If the optional getting-up native is unavailable, an observed downed pose
 // still requires 400 ms continuous standing; no unverified native read/write.
 missing=0x4A906237u;down=true;tick(3010);assert(quiet());down=false;
 tick(3100);assert(quiet());tick(3200);assert(quiet());
 down=true;tick(3300);assert(quiet());down=false;
 tick(3400);assert(quiet());tick(3600);assert(quiet());tick(3799);assert(quiet());
 e.vx=0;e.state=32;e.animation=0;tick(3800);assert(!aimed&&!moved&&cleared==1&&weapons==1);
 // An unavailable vehicle-state readback must never assume on-foot ownership.
 missing=0x71184DA3u;tick(3810);assert(quiet());missing=0;
 // Unsupported-car transform fallback remains possible on a recovered on-foot visual.
 r.goal.car=1;r.goal.owner=22;e.state=64;tick(3900);assert(quiet());
 // A suspended frame loop is not a continuous standing observation.
 tick(4400);assert(quiet());tick(4600);assert(quiet());tick(4800);assert(corrected==1&&headed==1&&!moved&&!aimed);
 // A driver whose car is still streaming, was not created or not mounted, and
 // a passenger without a seat, are followed as well; a downed body is not.
 cars_ready=true;tick(4910);assert(corrected==1&&headed==1&&!moved&&!aimed);
 r.goal.seat=2;tick(5020);assert(corrected==1&&headed==1&&!moved);r.goal.seat=0;
 seated=true;tick(5130);assert(!corrected&&!moved);seated=false;cars_ready=false;
 tick(5140);assert(quiet());tick(5340);assert(quiet());tick(5540);assert(corrected==1);
'''+(r'''
 // Windows safe transform-only path also waits for recovery and respects a
 // fresh owner downed state; it never becomes full/animated implicitly.
 r.goal.car=0;r.goal.owner=0;e.state=16;safe_replica=true;full_replica=false;
 tick(5800);assert(quiet());e.state=0;down=true;tick(5900);assert(quiet());down=false;
 tick(6000);assert(quiet());tick(6200);assert(quiet());tick(6400);assert(corrected==1&&headed==1&&!moved&&!aimed&&!weapons);
''' if platform=='Windows' else '')+r'''
 std::cout<<"actual peer animation recovery, fresh body and aim/weapon gate PASS\n";
}
'''
 with tempfile.TemporaryDirectory(prefix='ll-peer-recovery-',dir=os.environ.get('TMPDIR')) as tmp:
  d=Path(tmp);(d/'fixture.cpp').write_text(source);exe=d/'fixture'
  subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-Wall','-Wextra','-Werror','-isystem',str(ROOT/'game-adapters/liberty-pro-max'),str(d/'fixture.cpp'),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
 print(platform,'PASS')
