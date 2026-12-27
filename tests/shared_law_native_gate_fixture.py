#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Extract exact native law gates/callbacks, replace only game natives/state with fakes."""
import pathlib, subprocess, tempfile
ROOT=pathlib.Path(__file__).resolve().parents[1]
HEADER=r'''
#include <cassert>
#include <chrono>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <array>
#include <bit>
#include <cmath>
using Clock=std::chrono::steady_clock;
static constexpr uint32_t exists=0x46531797u,GET_PLAYER_CHAR=0x511454A9u,interior_scene=0x1234,coords=0x2B5C06E6u;
struct Menu {bool on=true,opened=false;bool active(){return on;}bool open(){return opened;}} menu,mini;
struct ModuleState{bool job=false;};static ModuleState modules{};bool environment_module_clear(ModuleState s){return !s.job;}
struct Story{uint64_t id=1;uint32_t epoch=1;bool active=false;Clock::time_point seen=Clock::now();};
struct CrimeReport{uint8_t level=3;};
struct Pose{float x=0,y=0,z=0,h=0;};bool valid(Pose p){return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z)&&std::isfinite(p.h);}
struct Remote{uint64_t id=0;Pose goal{};Clock::time_point seen{};};bool remote_pose_fresh(Clock::time_point seen,Clock::time_point now){return seen!=Clock::time_point{}&&now>=seen&&now-seen<=std::chrono::milliseconds(600);}
struct Client{std::array<Remote,4> peers{{Remote{1,{0,0,0,0},Clock::now()}}};unsigned reports=0;Story state;bool online=true;uint64_t who=2;bool connected(Clock::time_point){return online;}uint64_t identity(){return who;}Story story(Clock::time_point){return state;}ModuleState modules(Clock::time_point){return ::modules;}int crime_receipt(){return 0;}int take_crimes(){return 0;}void send_crime(CrimeReport,Clock::time_point){++reports;}void confirm_crime(CrimeReport,Clock::time_point){}} client;
struct G{uint32_t ped=9,player=0;std::string loading{};bool menu=false;}g;
struct Trainer{bool shown=false;}trainer;
struct Camera{bool active=false;bool local_scene(){return active;}} camera;
Camera& scene_camera_observation(){return camera;}
static bool participation_ready=true,guest_cleanup_ready=true,allowed=true,trainer_toggle=false,f3=false,f4=false,minigame=false,dead=false,control=true,fade=false,scene=false,mission=false,missing=false;
static uint32_t guest_interior=0,actual_interior=0,actual_ped=9,actual_player=0,level=2;static std::array<uint32_t,7> slots{};static float local_x=10,local_y=0,local_z=0;
static uint32_t player=0,me=9,participation_player=0;
static unsigned clears=0,raises=0,applies=0;static bool guest_mode=true,late_menu=false,late_star=false,late_fade=false,late_far=false,attempted=false;
bool minigame_active(){return minigame;}bool valid_wanted_level(uint32_t n){return n<=6;}
struct FakeG{}fake;FakeG* g_c=&fake;
namespace natives{bool Find(FakeG&,uint32_t){return !missing;}}
bool read_bool(uint32_t h){if(h==exists||h==0x08274BA4u)return true;if(h==0x12AE0E27u||h==0x6A6B4F18u)return dead;if(h==0x30CD2F1Fu)return control;if(h==0x2BC64736u)return mission;if(h==0x59EE3A11u||h==0x6C4568A7u)return fade;if(h==interior_scene)return scene;return false;}
bool B(uint32_t h,std::initializer_list<uint32_t>){return read_bool(h);}
uint32_t Out(uint32_t i){return i;}void Wr32(uint32_t i,uint32_t v){slots.at(i)=v;}uint32_t OutVal(uint32_t i){return slots.at(i);}float Float(uint32_t bits){return std::bit_cast<float>(bits);}
uint32_t N(uint32_t h,std::initializer_list<uint32_t> args){if(h==0x62E319C6u)return actual_player;if(h==GET_PLAYER_CHAR)slots.at(*(args.begin()+1))=actual_ped;else if(h==0x028227F7u)slots.at(*(args.begin()+1))=actual_interior;else if(h==0x12AA6D71u)slots.at(*(args.begin()+1))=level;else if(h==coords){slots.at(*(args.begin()+1))=std::bit_cast<uint32_t>(local_x);slots.at(*(args.begin()+2))=std::bit_cast<uint32_t>(local_y);slots.at(*(args.begin()+3))=std::bit_cast<uint32_t>(local_z);}else if(h==0x205622ACu)++clears;else if(h==0x60C80EC9u){++raises;if(late_fade)fade=true;}else if(h==0x705A6ED9u)++applies;return 0;}
namespace n {bool handler(uint32_t){return !missing;}uint32_t GetPlayerId(){return actual_player;}uint32_t GetPlayerChar(uint32_t){return actual_ped;}bool DoesCharExist(uint32_t){return true;}bool IsPlayerPlaying(uint32_t){return true;}bool IsPlayerDead(uint32_t){return dead;}bool IsCharDead(uint32_t){return dead;}template<class T,class... A>T invoke(uint32_t h,A...){return T(read_bool(h));}void invoke(uint32_t h,uint32_t,uint32_t* out){*out=h==0x028227F7u?actual_interior:level;}void invoke(uint32_t,uint32_t,float* x,float* y,float* z){*x=local_x;*y=local_y;*z=local_z;}template<class... A>void invoke(uint32_t h,A...){N(h,{});}}
struct GuestLaw {template<class Send,class Clear>void tick(bool law,uint64_t,Story,std::optional<uint8_t>,int,Clock::time_point,Send send,Clear c){if(!law||!guest_mode)return;if(late_far)local_x=151;send(CrimeReport{});if(late_menu)menu.opened=true;if(late_star)++level;attempted=c();}};
struct HostLaw {template<class Raise,class Confirm>void tick(bool law,uint64_t,Story,std::optional<uint8_t>,int,Clock::time_point,Raise r,Confirm){if(!law||guest_mode)return;if(late_menu)menu.opened=true;if(late_star)level=5;attempted=r(4);}};
void run(){GuestLaw guest_law;HostLaw host_law;const auto story=client.state;const auto now=Clock::now();
'''
BODY=r'''
}
int main(){
 run();assert(clears==1&&attempted&&client.reports==1);
 menu.opened=true;attempted=false;run();assert(clears==1&&!attempted);menu.opened=false;
 participation_ready=false;run();assert(clears==1);participation_ready=true;
 guest_cleanup_ready=false;run();assert(clears==1);guest_cleanup_ready=true;
 guest_interior=1;run();assert(clears==1);guest_interior=0;
 actual_interior=2;run();assert(clears==1);actual_interior=0;
 dead=true;run();assert(clears==1);dead=false;
 control=false;run();assert(clears==1);control=true;
 fade=true;run();assert(clears==1);fade=false;
 camera.active=true;run();assert(clears==1);camera.active=false;
 actual_ped=10;run();assert(clears==1);actual_ped=9;
 actual_player=1;run();assert(clears==1);actual_player=0;
 modules.job=true;run();assert(clears==1);modules.job=false;
 minigame=true;run();assert(clears==1);minigame=false;
 missing=true;run();assert(clears==1);missing=false;
 late_menu=true;run();assert(clears==1&&!attempted);late_menu=false;menu.opened=false;
 late_star=true;run();assert(clears==1&&!attempted);late_star=false;level=2;
 // The relay receipt may already have arrived, but the guest moved afterward.
 const auto prior=client.reports;late_far=true;run();assert(clears==1&&!attempted&&client.reports==prior);late_far=false;local_x=10;
 client.peers[0].seen=Clock::now()-std::chrono::seconds(1);run();assert(clears==1&&!attempted&&client.reports==prior);client.peers[0].seen=Clock::now();
 client.peers[0].id=77;run();assert(clears==1&&!attempted);client.peers[0].id=1;
 client.peers[1]=client.peers[0];run();assert(clears==1&&!attempted);client.peers[1]={};
 local_x=std::nanf("");run();assert(clears==1&&!attempted);local_x=0;local_z=151;run();assert(clears==1&&!attempted);local_z=0;
 local_x=150;run();assert(clears==2&&attempted);local_x=10;
 guest_mode=false;client.who=1;run();assert(raises==1&&applies==1&&attempted);
 late_menu=true;run();assert(raises==1&&!attempted);late_menu=false;menu.opened=false;
 late_star=true;run();assert(raises==1&&!attempted);late_star=false;level=2;
 late_fade=true;run();assert(raises==2&&applies==1&&attempted);late_fade=false;fade=false;
}
'''
for rel in ('game-adapters/liberty-pro-max/llmp_native_frame.inc','game-client/native_crossplay.inc'):
 s=(ROOT/rel).read_text();i=s.index('if(shared_law_enabled())');j=s.index('const uint32_t law_ped',i) if 'mac' not in rel and 'game-adapters' in rel else s.index('const auto law_ready=',i);k=s.index('client.confirm_crime(c,now);});',j)+len('client.confirm_crime(c,now);});');block=s[j:k]
 with tempfile.TemporaryDirectory(prefix='ll-law-frame-') as d:
  d=pathlib.Path(d);(d/'test.cpp').write_text(HEADER+block+BODY)
  subprocess.run(['c++','-std=c++20','-Wall','-Wextra','-Werror','-Wno-unused-variable','-Wno-misleading-indentation','-Wno-unused-function',str(d/'test.cpp'),'-o',str(d/'test')],check=True)
  subprocess.run([str(d/'test')],check=True)
 print(rel+': exact native gate, current state/recheck/attempted mutation PASS')
