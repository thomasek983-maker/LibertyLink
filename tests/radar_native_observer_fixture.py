#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exercise actual pinned lifted hook bodies and existing Windows forwards with inert memory.
No native game calls, no pool offsets, no game executable, no save or network.
Invocation: python3 tests/radar_native_observer_fixture.py <pinned LPM> <pinned DanOSG>
"""
from pathlib import Path
import os,subprocess,tempfile,sys
root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'tools'))
import patch_liberty_pro_max as mac,patch_engine as win
from verify_upstream import verify
lpm,windows=map(Path,sys.argv[1:]);verify(lpm,'macos');verify(windows,'windows')
source=(root/'game-adapters/liberty-pro-max/llmp_native_frame.inc').read_text()
helper=source[source.index('struct LLMPRadarHookProbe '):source.index('// Private offline readiness observer')]
mac_generated=mac.transform((lpm/'src/trainer.cpp').read_text())
r,m,_,_=win.transform(*((windows/p).read_text() for p in ('src/sync/remote_players.cpp','src/dllmain.cpp','src/net/protocol.h','src/sync/remote_players.h')))
# Existing Mac replacements only; original always called once, no new lifted addresses.
wrappers=[]
for addr in ('00B59CC0','00B59CA0','00B59D20','00B58850'):
    begin=mac_generated.index('void f_'+addr+'(Ctx& c) {');end=mac_generated.index('\n}',begin)+2
    body=mac_generated[begin:end]
    assert body.count('f_'+addr+'_lifted(c);')==1 and body.index('LLMPRadarHookBegin')<body.index('_lifted(c);')<body.index('LLMPRadarHookEnd')
    wrappers.append(body)
# Windows keeps exact existing registration/gating, only existing post-call values forwarded.
for begin in ('if(coop::native_mission_actor_hooks_enabled())','if(coop::native_mission_actor_hooks_enabled()||coop::native_mission_route_enabled()||coop::native_mission_coordinates_enabled())','if(coop::native_mission_coordinates_enabled())'):
    assert begin in m
assert 'native_hooks::on(0x70CC1487' not in m and 'native_hooks::on(0x4F567FB' not in m and 'native_hooks::on(0x7C671162' not in m
w=[]
for fn in ('native_observe_mission_actor','native_forget_mission_actor','native_observe_mission_coordinate'):
    start=r.index('void '+fn+'(');end=r.index('\n',start)
    body=r[start:end];assert body.count('radar_native_observe_partial')==1;w.append(body)
cpp=r'''
#include "llmp_native_net.h"
#include <cassert>
#include <cstdio>
#include <map>
using namespace llmp_native;
struct Ctx{uint32_t esp=16;};static Ctx* g_c=nullptr;static void* g_proc=reinterpret_cast<void*>(1);
static std::map<uint32_t,uint8_t> mem;static uint32_t native_calls=0;static bool write_out=true;static uint32_t next_handle=91;
constexpr uint32_t kCurrentThread=0x40;
static void Wr32(uint32_t p,uint32_t v){for(int i=0;i<4;++i)mem[p+uint32_t(i)]=uint8_t(v>>(i*8));}
static bool LLMPGuestRead(uint32_t at,uint8_t* out,uint32_t n){if(!n||at>0xffffffffu-n+1)return false;for(uint32_t i=0;i<n;++i){auto it=mem.find(at+i);if(it==mem.end())return false;out[i]=it->second;}return true;}
static uint32_t Rd32(uint32_t p){uint8_t b[4]{};if(!LLMPGuestRead(p,b,4))return 0;return uint32_t(b[0])|(uint32_t(b[1])<<8)|(uint32_t(b[2])<<16)|(uint32_t(b[3])<<24);}
static const char* GPtr(uint32_t){return "fixture";}
static void fixture_call(Ctx& c,uint8_t argc,uint32_t handle_or_out){mem.clear();Wr32(c.esp+4,0x100);Wr32(0x104,argc);Wr32(0x108,0x200);for(uint8_t i=0;i<argc;++i)Wr32(0x200+i*4,1);Wr32(0x200+(argc-1)*4,handle_or_out);}
static void add_original(uint8_t i){++native_calls;const auto out=Rd32(0x200+4*i);Wr32(0x200+4*i,0);if(write_out&&out)Wr32(out,next_handle);}
static void f_00B59CC0_lifted(Ctx&){add_original(1);}static void f_00B59CA0_lifted(Ctx&){add_original(1);}
static void f_00B59D20_lifted(Ctx&){add_original(3);}static void f_00B58850_lifted(Ctx&){++native_calls;Wr32(0x200,0);}
'''+helper+'\n'+'\n'.join(wrappers)+'\n'+'\n'.join(w)+r'''
int main(){
 assert(radar_native_observer_enabled());Ctx c;
 // Exact generated wrappers capture args before original clobbers them and
 // output only after the original writes it, including own adapter calls.
 fixture_call(c,2,0x400);f_00B59CC0(c);assert(native_calls==1);auto s=radar_native_partial_stats();assert(s.adds==1&&s.observed_handles==1&&!s.complete&&!radar_native_partial_cut().valid());
 fixture_call(c,2,0x400);g_c=&c;f_00B59CA0(c);g_c=nullptr;s=radar_native_partial_stats();assert(native_calls==2&&s.adds==2&&s.reused==1&&s.adapter_calls==1&&s.observed_handles==1);
 fixture_call(c,4,0x404);next_handle=92;f_00B59D20(c);s=radar_native_partial_stats();assert(native_calls==3&&s.adds==3&&s.observed_handles==2);
 fixture_call(c,1,92);f_00B58850(c);s=radar_native_partial_stats();assert(native_calls==4&&s.removes==1&&s.observed_handles==1);
 // Missing context/output/invalid shape never reads a guessed pointer and
 // original still runs once. None can establish complete/owned birth proof.
 mem.clear();write_out=false;f_00B59CC0(c);assert(native_calls==5&&radar_native_partial_stats().unknown==1);
 fixture_call(c,2,0x404);f_00B59CA0(c);assert(native_calls==6&&radar_native_partial_stats().unknown==2);
 fixture_call(c,4,0x404);f_00B59CC0(c);assert(native_calls==7&&radar_native_partial_stats().unknown==3);write_out=true;
 // Exact existing Windows forwarders do not install extra detours or perform
 // new native reads and the same numerical foreign handle revokes proof.
 native_observe_mission_actor(1,77,91,"fixture",1);native_observe_mission_coordinate("fixture",92,1,2,3,1);native_forget_mission_actor(91);
 s=radar_native_partial_stats();assert(s.adds==5&&s.removes==2&&s.reused==2&&s.observed_handles==1&&!s.complete&&!radar_native_partial_cut().valid());
 for(uint32_t hash:{0x3E7D3074u,0x7C671162u,0x4CA708B9u}){const auto v=radar_native_spec(hash);assert(v&&v->add&&v->argc==4&&v->out_index==3);}
 for(uint32_t hash:{0x19A64C5Du,0x6D21564Du,0x70CC1487u,0x04F567FBu}){const auto v=radar_native_spec(hash);assert(v&&v->add&&v->argc==2&&v->out_index==1);}
 assert(radar_native_spec(0x7BBF3625u)&&!radar_native_spec(0x7BBF3625u)->add);
 for(uint32_t hash:{0x2C1B52CEu,0x21804D1Au,0x44B30452u,0x66385B6Cu,0x6F797AF3u})assert(!radar_native_spec(hash)); // known additional native families not covered by this hook subset
 RadarNativeBirthObserver obs;const RadarCoverageAttestation verified{true,true,true,true,true};const auto now=Clock::now();
 assert(!obs.begin_verified(1,10,{10},{true,true,false,true,true}));assert(!obs.cut().valid());
 assert(obs.begin_verified(1,10,{10},verified));const auto before=obs.cut();assert(before.valid()&&!before.own(10));
 assert(obs.verified(11,RadarBirthEffect::Born,11,RadarBirthOrigin::ExactRadarRequest));const auto after=obs.cut();assert(attached_radar_birth(before,after,11));
 assert(obs.verified(12,RadarBirthEffect::Replaced,11,RadarBirthOrigin::Foreign));const auto foreign=obs.cut();assert(foreign.valid()&&foreign.generation(11)!=after.generation(11)&&!foreign.own(11));
 assert(obs.verified(13,RadarBirthEffect::Removed,11,RadarBirthOrigin::Foreign));assert(!obs.cut().generation(11));
 const auto prior=obs.cut();assert(obs.verified(14,RadarBirthEffect::Born,11,RadarBirthOrigin::Foreign));assert(!attached_radar_birth(prior,obs.cut(),11));
 obs.partial(0x19A64C5Du,11,true);assert(!obs.cut().valid()&&!obs.verified(15,RadarBirthEffect::Removed,11,RadarBirthOrigin::Foreign));
 assert(!obs.begin_verified(1,20,{11},verified));assert(!obs.begin_verified(2,20,{11,11},verified));
 assert(obs.begin_verified(2,20,{11},verified));assert(!obs.verified(22,RadarBirthEffect::Removed,11,RadarBirthOrigin::Foreign));assert(!obs.cut().valid());
 assert(obs.begin_verified(3,30,{11},verified));assert(!obs.verified(31,RadarBirthEffect::Removed,12,RadarBirthOrigin::Foreign));assert(!obs.cut().valid());
 assert(!obs.begin_verified(4,40,std::vector<uint32_t>(4097,1),verified));
 assert(obs.begin_verified(4,40,{11},verified));assert(!obs.verified(41,RadarBirthEffect::Born,11,RadarBirthOrigin::ExactRadarRequest));assert(!obs.cut().valid());
 // Actual attached ledger: foreign new handle cannot authorize a returned
 // ADD, even with exact ped/style and complete inventory proof.
 RadarNativeBirthObserver mock;assert(mock.begin_verified(1,100,{},verified));AttachedPeerRadar radar;unsigned created=0,styled=0,removed=0;bool live=false;uint32_t h=501;
 auto read=[&](uint32_t,bool){AttachedRadarRead x;x.readable=true;x.exists=live;x.ped=77;x.type=4;x.display=2;x.colour=6;return x;};auto witness=[](AttachedRadarTarget){return true;};auto known=[](uint32_t){return false;};auto cut=[&](){return mock.cut();};auto style=[&](uint32_t,auto check){if(check())++styled;};auto remove=[&](uint32_t){++removed;};
 auto foreign_create=[&](AttachedRadarTarget){++created;live=true;assert(mock.verified(101,RadarBirthEffect::Born,h,RadarBirthOrigin::Foreign));return h;};
 radar.tick(0,{1,77},now,witness,foreign_create,read,style,remove,cut,known);assert(created==1&&!styled&&!removed);radar.request_clear();radar.tick(0,{},now,witness,foreign_create,read,style,remove,cut,known);assert(!styled&&!removed);
 // Verified own birth, then foreign replacement with identical raw/ped/type/
 // style. Generation/ownership alone must block remaining native writes.
 RadarNativeBirthObserver own;assert(own.begin_verified(1,200,{},verified));AttachedPeerRadar r2;live=false;auto owned_cut=[&](){return own.cut();};
 auto own_create=[&](AttachedRadarTarget){++created;live=true;assert(own.verified(201,RadarBirthEffect::Born,h,RadarBirthOrigin::ExactRadarRequest));return h;};
 r2.tick(0,{1,77},now,witness,own_create,read,style,remove,owned_cut,known);assert(styled==1&&!removed&&r2.tracks(h));
 assert(own.verified(202,RadarBirthEffect::Replaced,h,RadarBirthOrigin::Foreign));r2.request_clear();r2.tick(0,{},now,witness,own_create,read,style,remove,owned_cut,known);assert(styled==1&&!removed&&!r2.tracks(h));
 std::puts("Actual Mac pinned read-only wrappers + Windows existing callbacks; incomplete observer no ADD; exact owned birth, foreign same-handle invalidation, gap/malformed/scope/cap fail closed PASS");
}
'''
with tempfile.TemporaryDirectory() as d:
    p=Path(d)/'fixture.cpp';p.write_text(cpp);exe=Path(d)/'fixture'
    subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-pthread','-UNDEBUG','-I'+str(root/'game-adapters/liberty-pro-max'),str(p),'-o',str(exe)],check=True)
    env=os.environ.copy();env['LLMP_TEST_RADAR_OBSERVER']='1'
    for key in ('LLMP_NATIVE_HOST','LLMP_SYNC_MISSION_ACTORS','LLMP_SYNC_MISSION_ROUTE','LLMP_SYNC_MISSION_COORDINATES'):env.pop(key,None)
    subprocess.run([str(exe)],check=True,env=env)
