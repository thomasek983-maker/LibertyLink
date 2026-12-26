#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Extract exact Mac and Windows F3 zombie native frame; deterministic mock natives, no game."""
from pathlib import Path
import os, subprocess, tempfile
root=Path(__file__).resolve().parents[1]
common=r'''
#include "llmp_minigames.h"
#include <cassert>
#include <map>
using namespace llmp_native;
struct Entity{uint32_t model;Pose pos;bool dead=false;};
std::map<uint32_t,Entity> entities{{1,{0x1234,{500,500,20,0}}}};
uint32_t next=100,missing=0,bad_pos=0;
bool loading=false;
unsigned erase_count=0,attack_count=0,arm_count=0;
uint32_t spawn(uint32_t model,Pose p){const auto h=next++;entities[h]={model,p};return h;}
void erase(uint32_t h){assert(h!=1&&entities.erase(h)==1);++erase_count;}
void attack(uint32_t h,uint32_t target){assert(h!=1&&target==1&&entities.count(h));++attack_count;}
'''
mac=r'''
struct Ctx{};Ctx ctx;Ctx* g_c=&ctx;namespace natives{bool Find(Ctx&,uint32_t h){return h!=missing;}}
struct{uint32_t ped=1;}g;
void LLMPCheckpointFrame(bool,Clock::time_point){}
MiniAccess LLMPMiniAccess(bool network){return network?MiniAccess::Network:MiniAccess::Ready;}
uint32_t out[8]{};uint32_t Out(int i){return unsigned(i);}uint32_t OutVal(int i){return out[i];}void Wr32(uint32_t i,uint32_t v){out[i]=v;}
uint32_t Bits(float f){return fbits(f);}float Float(uint32_t f){return unbits(f);}
bool B(uint32_t h,std::initializer_list<uint32_t> v){auto a=std::vector<uint32_t>(v);
 if(h==0x59EE3A11u)return loading;
 if(h==0x46531797u)return entities.count(a[0]);
 if(h==0x6A6B4F18u)return entities.at(a[0]).dead;
 if(h==0x71184DA3u)return false;
 if(h==0x771C2838u||h==0x0E2438E5u||h==0x4E61480Au)return true;
 if(h==0x5D877285u){for(int i=0;i<3;i++)Wr32(a[4+i],a[i]);return true;}
 assert(false);return false;}
uint32_t N(uint32_t h,std::initializer_list<uint32_t> v){auto a=std::vector<uint32_t>(v);
 if(h==0x2B5C06E6u){if(a[0]!=bad_pos){auto p=entities.at(a[0]).pos;Wr32(a[1],Bits(p.x));Wr32(a[2],Bits(p.y));Wr32(a[3],Bits(p.z));}}
 else if(h==0x0A3D60CEu)Wr32(a[1],entities.at(a[0]).model);
 else if(h==0x4A673763u)Wr32(a[5],spawn(a[1],{Float(a[2]),Float(a[3]),Float(a[4]),0}));
 else if(h==0x0E3B49BFu)erase(OutVal(a[0]));
 else if(h==0x1F157FD3u)attack(a[0],a[1]);
 else if(h==0x76247429u||h==0x6BA520F0u||h==0x575E2880u)++arm_count;
 else assert(h==0x502B5185u||h==0x00FA0E33u);return 0;}
void frame();
'''
win=r'''
namespace n{
using Ped=uint32_t;constexpr int kPedTypeCivMale=4;
bool handler(uint32_t h){return h!=missing;}
template<class R>R invoke(uint32_t h){assert(h==0x59EE3A11u||h==0x5DE43980u||h==0x4ECE1AD2u);return h==0x59EE3A11u&&loading;}
void invoke(uint32_t h,Ped p,float*x,float*y,float*z){assert(h==0x2B5C06E6u);if(p!=bad_pos){const auto v=entities.at(p).pos;*x=v.x;*y=v.y;*z=v.z;}}
template<class R>R invoke(uint32_t h,float x,float y,float z,bool,float*ox,float*oy,float*oz){assert(h==0x5D877285u);*ox=x;*oy=y;*oz=z;return true;}
void invoke(uint32_t h,int,uint32_t model,float x,float y,float z,Ped*p,bool){assert(h==0x4A673763u);*p=spawn(model,{x,y,z,0});}
void invoke(uint32_t h,Ped p,Ped t){assert(h==0x1F157FD3u);attack(p,t);}
bool DoesCharExist(Ped p){return entities.count(p);}
uint32_t GetCharModel(Ped p){return entities.at(p).model;}
bool IsCharDead(Ped p){return entities.at(p).dead;}
bool IsModelInCdimage(uint32_t){return true;}bool IsThisModelAPed(uint32_t){return true;}
void RequestModel(uint32_t){}bool HasModelLoaded(uint32_t){return true;}void MarkModelAsNoLongerNeeded(uint32_t){}
void SetBlockingOfNonTemporaryEvents(Ped,bool){++arm_count;}void RemoveAllCharWeapons(Ped){++arm_count;}void SetCharHealth(Ped,int){++arm_count;}
void DeleteChar(Ped& p){erase(p);p=0;}bool IsCharInAnyCar(Ped){return false;}
}
void LLMPCheckpointFrame(bool,n::Ped,Clock::time_point){}
MiniAccess LLMPMiniAccess(bool network,n::Ped){return network?MiniAccess::Network:MiniAccess::Ready;}
void frame();
'''
main=r'''
int main(){
 set_zombie_mode(true);frame();assert(entities.count(100)&&arm_count==3&&attack_count==1);
 loading=true;frame();assert(entities.count(100)&&erase_count==0);loading=false;
 // Same model, position and handle may now be a foreign game entity; no cleanup.
 frame();assert(entities.count(100)&&erase_count==0&&!zombie_mode_on()&&zombie_kill_count()==0);
 set_zombie_mode(true);frame();assert(entities.count(101)&&arm_count==6&&attack_count==2);
 // The native leaves its out arguments untouched: no attack, kill or erase.
 bad_pos=101;entities[101].dead=true;
 std::this_thread::sleep_for(std::chrono::milliseconds(205));frame();
 assert(entities.count(101)&&erase_count==0&&attack_count==2&&!zombie_mode_on()&&zombie_kill_count()==0);
 bad_pos=0;set_zombie_mode(true);frame();assert(entities.count(102));set_zombie_mode(false);frame();
 assert(!entities.count(102)&&entities.count(100)&&entities.count(101)&&erase_count==1);
}
'''
with tempfile.TemporaryDirectory() as work:
    work=Path(work)
    for name,prefix,rel,anchor,call in [
        ('mac',mac,'game-adapters/liberty-pro-max/llmp_native_frame.inc','void LLMPZombieFrame(','LLMPZombieFrame(false);'),
        ('windows',win,'game-client/native_crossplay.inc','static void LLMPZombieFrame(','LLMPZombieFrame(false,1,Clock::now());')]:
        source=(root/rel).read_text(); start=source.index(anchor); end=source.index('\n}',start)+2
        f=work/(name+'.cpp'); f.write_text('#include <thread>\n'+common+prefix+source[start:end]+'\nvoid frame(){'+call+'}\n'+main)
        exe=work/name
        subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-Wall','-Wextra','-Werror','-Wno-misleading-indentation','-Wno-unused-parameter','-Wno-unused-variable','-I',str(root/'game-adapters/liberty-pro-max'),str(f),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
        print(name+' actual zombie frame lifecycle fixture PASS')
