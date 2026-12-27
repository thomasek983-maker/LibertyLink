#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Actual native clock/weather frame snippets with synthetic state changes only."""
import os, pathlib, subprocess, tempfile
root=pathlib.Path(__file__).resolve().parents[1]
common=r'''
#include "llmp_minigames.h"
#include <cassert>
#include <cstdlib>
#include <cstdio>
using namespace llmp_native;
struct Local {uint32_t ped=9,player=1;bool menu=false;int weather=-1;std::string loading;} g;
struct MenuMock{bool active(){return true;}bool open(){return false;}} menu,mini;
struct Trainer{bool shown=false;int weather=-1;} trainer;
bool trainer_toggle=false,f4=false,f3=false,participation_ready=true,guest_cleanup_ready=true;
uint32_t guest_interior=0,participation_player=1,player=1,me=9;
[[maybe_unused]] constexpr uint32_t interior_scene=0x01399789u,exists=0x46531797u,GET_PLAYER_CHAR=0x511454A9u;
static Clock::time_point now=Clock::now();
ModuleState modules{};
static int scenario=0,clocks=0,weathers=0,releases=0,sends=0,withdrawals=0;
static bool scene=false,cutscene=false;
static uint32_t live_ped=9;
struct ClientMock {
 uint64_t self=5;HostStoryState s{9,3,false,now};EnvironmentState e{9,3,7,true,21,30,4,now};
 bool connected(Clock::time_point){return true;}uint64_t identity(){return self;}
 HostStoryState story(Clock::time_point){return s;}ModuleState modules(Clock::time_point){return {};}
 bool story_transition_pending(){return false;}
 EnvironmentState environment(Clock::time_point){return e;}
 bool environment_due(Clock::time_point){return true;}
 void request_environment(Clock::time_point){}
 void withdraw_environment(Clock::time_point){++withdrawals;}
 void send_environment(bool,unsigned,unsigned,unsigned,Clock::time_point){++sends;}
} client;
void after_read(){if(scenario==1)scene=true;else if(scenario==2)++client.s.epoch;else if(scenario==3)client.e.present=false;else if(scenario==4)live_ped=13;else if(scenario==6)cutscene=true;else if(scenario==7)scene=true;}
void clock_write(){++clocks;if(scenario==5)scene=true;}
bool flag(uint32_t h){return h==interior_scene?scene:h==0x6C4568A7u?cutscene:h==exists||h==0x08274BA4u||h==0x30CD2F1Fu;}
'''
mac=r'''
struct Context{} context;Context* g_c=&context;
namespace natives{[[maybe_unused]] constexpr uint32_t kCutsceneRunning=1;bool Find(Context&,uint32_t){return true;}}
unsigned CallGuest(Context&,uint32_t,std::initializer_list<uint32_t>){return cutscene;}
uint32_t outputs[8]{};uint32_t Out(int i){return unsigned(i);}uint32_t OutVal(int i){return outputs[i];}void Wr32(uint32_t i,uint32_t v){outputs[i]=v;}
bool B(uint32_t h,std::initializer_list<uint32_t>){return flag(h);}
uint32_t N(uint32_t h,std::initializer_list<uint32_t> a){
 if(h==0x384B3876u){outputs[0]=10;outputs[1]=0;after_read();}
 else if(h==0x27E421EAu)outputs[2]=1;
 else if(h==0x52100540u)clock_write();
 else if(h==0x63737D31u)++weathers;
 else if(h==0x3A115D9Du)++releases;
 else if(h==0x62E319C6u)return 1;
 else if(h==GET_PLAYER_CHAR)outputs[*(a.begin()+1)]=live_ped;
 else if(h==0x028227F7u)outputs[*(a.begin()+1)]=0;
 return 0;
}
MiniAccess LLMPMiniAccess(bool){return scene?MiniAccess::Indoor:MiniAccess::Ready;}
'''
win=r'''
namespace n {
 using Ped=uint32_t;
 bool handler(uint32_t){return true;}
 template<class T> T invoke(uint32_t h,...){return T(flag(h));}
 void invoke(uint32_t h,unsigned* a,unsigned* b){if(h==0x384B3876u){*a=10;*b=0;after_read();}}
 void invoke(uint32_t h,unsigned* a){if(h==0x27E421EAu)*a=1;}
 void invoke(uint32_t h,unsigned,unsigned* a){if(h==0x028227F7u)*a=0;}
 void invoke(uint32_t h,unsigned,unsigned){if(h==0x52100540u)clock_write();}
 void invoke(uint32_t h,unsigned){if(h==0x63737D31u)++weathers;}
 void invoke(uint32_t h){if(h==0x3A115D9Du)++releases;}
 uint32_t GetPlayerId(){return 1;}uint32_t GetPlayerChar(uint32_t){return live_ped;}
 bool DoesCharExist(uint32_t p){return p==9;}bool IsPlayerPlaying(uint32_t){return true;}bool IsPlayerDead(uint32_t){return false;}bool IsCharDead(uint32_t){return false;}
}
MiniAccess LLMPMiniAccess(bool,n::Ped){return scene?MiniAccess::Indoor:MiniAccess::Ready;}
'''
end=r'''
}
int main(int argc,char** argv){
 assert(argc==2);scenario=std::atoi(argv[1]);setenv("LLMP_SYNC_ENVIRONMENT","1",1);setenv("LLMP_SYNC_WEATHER_TEST","1",1);
 if(scenario==7)client.self=9;
 frame();
 const bool expected=scenario==0?clocks==1&&weathers==1&&releases==1:scenario==5?clocks==1&&!weathers&&!releases:scenario==7?!sends&&withdrawals:!clocks&&!weathers&&!releases;
 std::printf("scenario=%d clocks=%d weather=%d release=%d sent=%d withdrawn=%d\n",scenario,clocks,weathers,releases,sends,withdrawals);
 return expected?0:1;
}
'''
for platform,rel,stub in [('Mac','game-adapters/liberty-pro-max/llmp_native_frame.inc',mac),('Win','game-client/native_crossplay.inc',win)]:
 text=(root/rel).read_text()
 block=text[text.index('static EnvironmentFollower environment_follower;'):text.index('const bool moving_traffic=',text.index('static EnvironmentFollower environment_follower;'))]
 with tempfile.TemporaryDirectory() as name:
  d=pathlib.Path(name);src=d/'fixture.cpp';exe=d/'fixture';src.write_text(common+stub+'void frame(){\n'+block+end)
  subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-Wall','-Wextra','-Werror','-isystem',str(root/'game-adapters/liberty-pro-max'),str(src),'-o',str(exe)],check=True)
  for scenario in range(8):
   r=subprocess.run([str(exe),str(scenario)],capture_output=True,text=True)
   print(platform,r.stdout.strip(),flush=True)
   if os.environ.get('LL_EXPECT_STALE_BUG')=='1':
    assert (r.returncode==0)==(scenario==0), (platform,scenario,r.returncode,r.stderr)
   else:assert r.returncode==0,(platform,scenario,r.returncode,r.stderr)
print('Exact native environment callback revalidation PASS')
