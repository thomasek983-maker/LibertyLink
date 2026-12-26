#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Actual first F3 radar frame on Mac/Win with deterministic mocked natives.
No game, real native calls, sockets or profiles. Proves dispatch/ownership only.
"""
from pathlib import Path
import os,subprocess,tempfile
root=Path(__file__).resolve().parents[1]
common=r'''
#include "llmp_minigames.h"
#include <cassert>
#include <map>
#include <iostream>
using namespace llmp_native;
static std::map<uint32_t,RaceMarkerRead> blips;
static uint32_t missing=0,allocated=0,fail_read=0;
static unsigned creates=0,styles=0,moves=0,removes=0,draws=0;
static bool fail_create=false,bad_style=false;
static uint32_t create(ModulePoint p){++creates;if(fail_create)return 0;uint32_t h=100+creates;allocated=h;blips[h]={true,true,4,0,0,p};return h;}
static void style_display(uint32_t h,uint32_t d){++styles;blips.at(h).display=bad_style?0:d;}
static void style_colour(uint32_t h,int c){++styles;blips.at(h).colour=c;}
static void remove(uint32_t h){++removes;assert(blips.erase(h)==1);}
static void move(uint32_t h,ModulePoint p){++moves;blips.at(h).point=p;}
'''
mac=r'''
struct Ctx{};Ctx ctx;Ctx* g_c=&ctx;namespace natives{bool Find(Ctx&,uint32_t h){return h!=missing;}}
static uint32_t outs[8]{};uint32_t Out(int i){return unsigned(i);}uint32_t OutVal(int i){return outs[i];}void Wr32(uint32_t i,uint32_t v){outs[i]=v;}
uint32_t Bits(float f){return fbits(f);}float Float(uint32_t f){return unbits(f);}
bool B(uint32_t h,std::initializer_list<uint32_t> v){if(h==0x590A6FF4u)return blips.count(*v.begin());if(h==0x59EE3A11u)return false;assert(false);return false;}
uint32_t N(uint32_t h,std::initializer_list<uint32_t> v){auto a=std::vector<uint32_t>(v);
 if(h==checkpoint_draw_native){++draws;return 0;}
 if(h==0x3E7D3074u){Wr32(a[3],create({Float(a[0]),Float(a[1]),Float(a[2])}));return 0;}
 const auto id=a[0];auto& r=blips.at(id);
 if(h==0x6A9E5CE5u)return r.type;
 if(h==0x1B731C3Fu)return r.display;
 if(h==0x59B425DAu){Wr32(a[1],uint32_t(r.colour));return 0;}
 if(h==0x4C1E75DBu){if(id!=fail_read){Wr32(a[1],Bits(r.point.x));Wr32(a[1]+1,Bits(r.point.y));Wr32(a[1]+2,Bits(r.point.z));}return 0;}
 if(h==0x3ACC1794u)style_display(id,a[1]);else if(h==0x2ED90276u){++styles;}else if(h==0x1D8800E3u)style_colour(id,int(a[1]));
 else if(h==0x3D91564Eu)move(id,{Float(a[1]),Float(a[2]),Float(a[3])});else if(h==0x7BBF3625u)remove(id);else assert(false);
 return 0;
}
'''
win=r'''
namespace n {
struct Vector3{float x,y,z;};
bool handler(uint32_t h){return h!=missing;}
template<class R>R invoke(uint32_t h){assert(h==0x59EE3A11u||h==0x5DE43980u||h==0x4ECE1AD2u);return false;}
template<class R=void>R invoke(uint32_t h,uint32_t id){
 if constexpr(std::is_same_v<R,bool>){assert(h==0x590A6FF4u);return blips.count(id)!=0;}
 else if constexpr(std::is_same_v<R,uint32_t>){if(h==0x6A9E5CE5u)return blips.at(id).type;assert(h==0x1B731C3Fu);return blips.at(id).display;}
 else {assert(h==0x7BBF3625u);remove(id);}
}
void invoke(uint32_t h,uint32_t id,int* out){assert(h==0x59B425DAu);*out=blips.at(id).colour;}
void invoke(uint32_t h,uint32_t id,Vector3* out){assert(h==0x4C1E75DBu);if(id!=fail_read){auto p=blips.at(id).point;*out={p.x,p.y,p.z};}}
void invoke(uint32_t h,uint32_t id,int v){if(h==0x3ACC1794u)style_display(id,v);else {assert(h==0x1D8800E3u);style_colour(id,v);}}
void invoke(uint32_t h,uint32_t,bool){assert(h==0x2ED90276u);++styles;}
void invoke(uint32_t h,float x,float y,float z,int* out){assert(h==0x3E7D3074u);*out=int(create({x,y,z}));}
void invoke(uint32_t h,uint32_t id,float x,float y,float z){assert(h==0x3D91564Eu);move(id,{x,y,z});}
void invoke(uint32_t h,float,float,float,float,unsigned,unsigned,unsigned){assert(h==checkpoint_draw_native);++draws;}
}
'''
main=r'''
int main(){
 ModuleState s{};s.host=11;s.epoch=7;s.supported=s.enabled=module_supported;s.revision=1;s.race_active=true;s.joined=true;s.point_kind=1;s.point={100,200,30};
 const auto start=Clock::time_point{}+std::chrono::seconds(10);
 auto tick=[&](unsigned ms,bool allowed=true){auto now=start+std::chrono::milliseconds(ms);s.seen=now;LLMPRaceMarkerFrame(s,allowed,now);};
 // Missing optional readback: real world cue still drawn, no allocation.
 missing=0x6A9E5CE5u;tick(0);assert(draws==1&&creates==0&&styles==0);missing=0;
 fail_create=true;tick(1);assert(creates==1&&styles==0);fail_create=false;tick(100);assert(creates==1);
 tick(501);assert(creates==2&&styles==3&&online_race_marker().engaged());const auto original=allocated;
 s.point.x=150;tick(510);tick(520);assert(moves==1&&blips.at(original).point.x==150);
 fail_read=original;s.point.x=190;tick(530);assert(moves==1&&removes==0&&creates==2);
 fail_read=0;tick(540);tick(550);assert(moves==2);
 // Reused handle has matching coordinate but unrelated type, must not mutate.
 blips[original].type=7;s.point.x=250;tick(560);assert(moves==2&&removes==0&&creates==2);
 tick(1060);assert(creates==3&&blips.count(original));auto second=allocated;
 // Mismatched colour also survives cleanup.
 blips[second].colour=2;tick(1070,false);assert(removes==0&&blips.count(second));
 // Fresh matching marker is removed normally, stale pending move also verified.
 tick(1080);auto third=allocated;s.point.x=300;tick(1090);tick(1100,false);assert(removes==1&&!blips.count(third)&&blips.count(original)&&blips.count(second));
 // Uncertain post-create style cannot trigger repeated allocation or unsafe remove.
 bad_style=true;tick(1200);const auto created_before=creates;tick(2400);assert(creates==created_before);
 tick(2500,false);assert(removes==1);
 // Lost native APIs do not perform blind removal even after suspend.
 bad_style=false;tick(2600);auto fourth=allocated;missing=0x4C1E75DBu;tick(2610,false);assert(blips.count(fourth)&&removes==1);
 missing=0;tick(2620,false);assert(!blips.count(fourth)&&removes==2);
 std::cout<<"F3 actual frame ownership/readback fixture PASS\n";
}
'''
with tempfile.TemporaryDirectory() as work:
    work=Path(work)
    for name,prefix,rel,anchor in [
        ("mac",mac,"game-adapters/liberty-pro-max/llmp_native_frame.inc","void LLMPRaceMarkerFrame("),
        ("windows",win,"game-client/native_crossplay.inc","static void LLMPRaceMarkerFrame(")]:
        source=(root/rel).read_text()
        start=source.index(anchor)
        end=source.index("\n}",start)+2
        f=work/(name+".cpp")
        f.write_text(common+prefix+source[start:end]+main)
        exe=work/name
        subprocess.run([os.environ.get("CXX","c++"),"-std=c++20","-Wall","-Wextra","-Werror","-I",str(root/"game-adapters/liberty-pro-max"),str(f),"-o",str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
