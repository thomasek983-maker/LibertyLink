#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compile the exact generated Win32 LAN remote appearance path; no GTA execution."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import patch_engine


def main(upstream):
    patch_engine.verify(upstream, "windows")
    frame, *_ = patch_engine.transform(*((upstream / path).read_text(encoding="utf-8")
        for path in ("src/sync/remote_players.cpp", "src/dllmain.cpp",
                     "src/net/protocol.h", "src/sync/remote_players.h")))
    def part(a, b):
        i = frame.index(a)
        return frame[i:frame.index(b, i)]
    # Audit the three non-player dispatches as well: no unsupported
    # protagonist model through local zombie, objective or ambient path.
    for entry, end in (
        ("[](uint32_t model,Pose p){if(!ordinary_ped_model_allowed(model))", "return static_cast<uint32_t>(ped);"),
        ("[&](const MissionActor& a,bool& requested,bool& invalid)->uint32_t{", "n::invoke(0x4A673763"),
        ("[&](const WorldEntity& e)->AmbientPedAllocation{", "n::invoke(0x4A673763"),
    ):
        assert "ordinary_ped_model_allowed(" in part(entry,end)
    actual_avatar = part("struct Avatar {", "static MissionActorReplicas")
    actual_begin = part("const auto appearance_scope=client.story(now);", "std::vector<uint32_t> car_needed;")
    actual_model = part("const uint32_t remote_model=", "float dx=r.goal.x-own.x")
    actual_swap = part("const bool replacing=a.ped&&a.model!=remote_model;", "if(!a.ped||!ours(a))continue;").replace("log::info(", "fixture_log::info(")
    actual_finish = part("avatar_models.finish(", "if(!menu.active()&&std::none_of")
    source = r'''
#include "llmp_native_net.h"
#include "llmp_host_world.h"
#include "llmp_zombie.h"
#include <cassert>
#include <cstdio>
#include <map>
using namespace llmp_native;
constexpr uint32_t hero=0x6f0783f5u,stock=0x879495e2u;
struct E{uint32_t model;Pose p;bool human=false;};
static Pose position{10,20,3,4};
static std::map<uint32_t,E> live{{1,{hero,position,true}}};
static std::vector<uint32_t> requests,creates,releases,defaultOutfits;
static uint32_t next=7;static bool stockAvailable=true,stockLoaded=true,defaultNative=true;
namespace fixture_log{template<class...A>void info(const char*,A...){}}
namespace n{
using Ped=int;using Vehicle=int;struct Vector3{float x,y,z;};
bool handler(uint32_t h){return h!=0x4FB30DB6u||defaultNative;}
bool DoesCharExist(Ped h){return live.count(uint32_t(h));}
uint32_t GetCharModel(Ped h){return live.at(uint32_t(h)).model;}
bool IsCharInAnyCar(Ped){return false;}
bool IsModelInCdimage(uint32_t h){return h!=stock||stockAvailable;}
bool IsThisModelAPed(uint32_t h){return h!=stock||stockAvailable;}
bool HasModelLoaded(uint32_t h){return h!=stock||stockLoaded;}
void RequestModel(uint32_t h){requests.push_back(h);}
void MarkModelAsNoLongerNeeded(uint32_t h){releases.push_back(h);}
void DeleteChar(Ped& h){live.erase(uint32_t(h));h=0;}
void SetBlockingOfNonTemporaryEvents(Ped,bool){}
void FreezeCharPosition(Ped,bool){}
void SetCharCollision(Ped,bool){}
void SetCharInvincible(Ped,bool){}
void SetCharDefaultComponentVariation(Ped h){assert(h!=1&&live.count(uint32_t(h)));defaultOutfits.push_back(uint32_t(h));}
template<class T>T invoke(uint32_t h,Ped p){assert(h==0x37C85316u);return T(live.at(uint32_t(p)).human);}
void invoke(uint32_t h,Ped p,float* x,float* y,float* z){assert(h==0x2B5C06E6u);auto at=live.at(uint32_t(p)).p;*x=at.x;*y=at.y;*z=at.z;}
void invoke(uint32_t h,int type,uint32_t model,float,float,float,Ped* result,bool network){
 assert(h==0x4A673763u&&type==4&&!network);creates.push_back(model);live.emplace(++next,E{model,position,false});*result=Ped(next);
}
}
struct FakeClient{uint64_t identity()const{return 11;}struct Scope{uint64_t id;uint32_t epoch;};Scope story(Clock::time_point)const{return{11,7};}};
struct FakeMenu{bool active()const{return true;}};
struct AvatarPool{template<class R>bool unchanged(R,const EntityPoolCut&)const{return true;}};[[maybe_unused]] static AvatarPool avatar_ped_pool;
[[maybe_unused]] static EntityPoolCut avatar_ped_cut(){EntityPoolCut c;c.failure=PoolFailure::None;for(const auto& x:live)c.handles.push_back(x.first);return c;}
[[maybe_unused]] static bool windows_guest_read(uint32_t,uint8_t*,uint32_t){return false;}[[maybe_unused]] static Pose windows_ambient_sample_pose(int,bool){return position;}
int main(){
 FakeClient client;FakeMenu menu;bool connected=true;const int me=1;bool safe_replica=true,full_replica=false;
''' + actual_avatar + r'''
 (void)seat_intents;
 MissionActorReplicas objective_visuals;AmbientPedVisuals ambient_peds;RemoteAvatarModels avatar_models;
 auto& a=avatars[0];
 auto ours=[&](const Avatar& av){return !av.ped_retire.active&&!av.car_retire.active&&av.ped&&av.ped!=me&&live.count(uint32_t(av.ped))&&live.at(uint32_t(av.ped)).model==av.model;};
 auto remove_blip=[](Avatar& av){av.blip=0;};
 Remote r{};r.id=22;r.goal=position;WorldEntity e{};e.id=e.owner=22;e.kind=WorldPlayer;e.op=WorldSpawn;e.model=hero;e.x=10;e.y=20;e.z=3;const auto* meta=&e;const size_t i=0;
 const auto start=Clock::time_point{}+std::chrono::seconds(10);
 auto tick=[&](unsigned sec){auto now=start+std::chrono::seconds(sec);r.seen=e.seen=now;a.applied=now;
''' + actual_begin + actual_model + actual_swap + actual_finish + r'''
 };
 assert(model_hash("player")==hero&&model_hash("m_y_multiplayer")==stock);
 stockAvailable=false;tick(0);
 if(!creates.empty()||!requests.empty()){std::fprintf(stderr,"FAILED unavailable ordinary fallback led to protagonist create/request: %08X\n",creates.empty()?requests.front():creates.front());return 1;}
 stockAvailable=true;defaultNative=false;tick(1);assert(creates.empty()&&requests.empty());
 defaultNative=true;stockLoaded=false;tick(2);
 assert(creates.empty()&&requests.back()==stock);
 stockLoaded=true;tick(3);
 assert(creates==std::vector<uint32_t>{stock}&&a.ped&&a.model==stock&&e.model==hero);
 auto first=a.ped;const auto requestCount=requests.size();
 assert(defaultOutfits==std::vector<uint32_t>{uint32_t(first)});
 tick(4);tick(5);assert(a.ped==first&&creates.size()==1&&requests.size()==requestCount);
 assert(live.at(1).model==hero&&live.at(1).human);
 e.model=100;tick(6);assert(creates.size()==2&&creates.back()==100&&a.model==100&&a.ped!=first);
 assert(defaultOutfits.size()==1);
 e.model=hero;tick(7);assert(creates.size()==3&&creates.back()==stock&&a.model==stock&&e.model==hero&&defaultOutfits.size()==2);tick(8);
 assert(creates.size()==3&&std::find(creates.begin(),creates.end(),hero)==creates.end()&&std::find(requests.begin(),requests.end(),hero)==requests.end());
 std::puts("Generated Windows source: protagonist never requested/spawned as ordinary ped; stock-only fallback, ordinary model preserved, no cyclic replacement");
}
'''
    with tempfile.TemporaryDirectory(dir=os.environ.get("TMPDIR")) as d:
        tmp=Path(d);p=tmp/"fixture.cpp";exe=tmp/"fixture"
        p.write_text(source,encoding="utf-8")
        subprocess.run([os.environ.get("CXX","c++"),"-std=c++20","-Wall","-Wextra","-Werror","-Wno-missing-field-initializers","-isystem",str(ROOT/"game-adapters/liberty-pro-max"),str(p),"-o",str(exe)],check=True)
        subprocess.run([str(exe)],check=True)


if __name__=="__main__":
    main(Path(sys.argv[1]))
