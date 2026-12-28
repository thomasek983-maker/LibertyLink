#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Actual Mac remote-driver allocation block; fake callbacks, no native game.
New allocation must remain blocked even with valid-looking pre/post cuts;
existing witnessed handle and granted handover remain independent."""
from pathlib import Path
import os,subprocess,tempfile
root=Path(os.environ.get('LLMP_FIXTURE_ROOT',Path(__file__).resolve().parents[1]))
p=root/'game-adapters/liberty-pro-max/llmp_native_frame.inc'
s=p.read_text();i=s.index('if(!a.car&&!host_car_grants.holds(r.id)',s.index('if(cars_ready&&driving(r.goal)&&fresh_remote_driver'));j=s.index('        if(car_ours(a)&&ours(a)){',i);actual=s[i:j]
cpp=r'''
#include "llmp_host_world.h"
#include <cassert>
#include <cstdio>
using namespace llmp_native;
constexpr uint32_t REQUEST_MODEL=1,HAS_MODEL_LOADED=2,CREATE_CAR=3,car_exists=4,car_freeze=5,car_collision=6,SET_CAR_CAN_BE_DAMAGED=7,freeze=8;
static uint32_t native_out=0, creates=0,writes=0,requested=0;
void Wr32(uint32_t,uint32_t v){native_out=v;}uint32_t Out(int i){return i;}uint32_t OutVal(int){return native_out;}uint32_t Bits(float f){return fbits(f);}
void N(uint32_t op,std::initializer_list<uint32_t>){if(op==CREATE_CAR){++creates;native_out=1;}else if(op==REQUEST_MODEL)++requested;else ++writes;}
bool B(uint32_t,std::initializer_list<uint32_t>){return true;}void WarnF(const char*,...){}
struct A{uint64_t id=45;uint32_t ped=9,car=0,car_kind=0,car_serial=0;Pose current{100,101,6,0};HostPeerBirth car_birth;DriverReplicaMount mount;};
int main(){const auto now=Clock::now();std::array<A,1> avatars{};auto& a=avatars[0]; Remote r{};r.id=45;r.goal={100,101,6,0,1,45,0,7};const uint32_t hash=car_hash(r.goal.car);const uint32_t local_car=0;
 struct {bool held=false;bool holds(uint64_t){return held;}} host_car_grants;struct {bool uses(uint32_t){return false;}} parked_visuals;
 auto vehicle_here=[](uint32_t){return true;};auto need_car=[](uint32_t){};const auto car_ours=[&](const A&q){return q.car!=0;};auto get_car_model=[&](uint32_t){return hash;};
 EntityPoolCut before{},after{};before.failure=after.failure=PoolFailure::None;before.pool=after.pool=0x10000;before.objects=after.objects=0x20000;before.flags=after.flags=0x30000;before.count=after.count=2;before.entry=after.entry=0x100;before.used=0;before.slots={0x80,0x80};after.used=1;after.slots={1,0x80};after.handles={1};
 const auto post=after;const auto pre=before;int cuts=0;bool unchanged=true;
 auto guest_vehicle_cut=[&](){return ++cuts==1?before:after;};auto guest_vehicle_unchanged=[&](const EntityPoolCut&){return unchanged;};auto parked_vehicle_position=[&](uint32_t){return a.current;};DriverSeatMap remote_seats{1,7,3,0};
 auto test=[&](){
''' + actual +r'''
 };
 auto show=[&](const char* name){std::printf("%s: create=%u mutation=%u birth=%d bound=%u\n",name,creates,writes,int(a.car_birth.held()),a.car);};
 unsigned wrong=0;auto reset=[&](){a=A{};before=pre;after=post;cuts=0;unchanged=true;creates=writes=requested=0;host_car_grants.held=false;};
 auto blocked=[&](){if(creates||writes||requested||a.car||a.car_birth.held())++wrong;};
 reset();before.failure=PoolFailure::Memory;test();show("unreadable pool pre-cut");blocked();
 reset();before.count=1;before.used=1;before.handles={1};after.count=1;test();show("full pool/returned existing handle");blocked();
 reset();unchanged=false;test();show("post-cut changed");blocked();
 reset();test();show("valid new allocation control");blocked();
 reset();a.car=1;assert(a.car_birth.birth(r.id,1,hash,7,before,after,a.current,a.current,now));test();show("valid existing witnessed car untouched");if(creates||writes||requested||!a.car_birth.held()||a.car!=1)++wrong;
 reset();host_car_grants.held=true;test();show("existing host grant left for separate handover");blocked();
 return wrong?1:0;
}
'''
with tempfile.TemporaryDirectory(prefix='remote-driver-crash-gate-') as path:
 d=Path(path); source=d/'actual.cpp'; exe=d/'actual';source.write_text(cpp)
 subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-I',str(root/'game-adapters/liberty-pro-max'),str(source),'-o',str(exe)],check=True)
 raise SystemExit(subprocess.run([str(exe)]).returncode)
