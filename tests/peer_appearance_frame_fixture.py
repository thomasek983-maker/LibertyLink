#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compile the actual two peer-appearance native-frame slices with deterministic native readbacks.
No GTA, real native calls, network, saves or profiles; verifies dispatch and guards only.
"""
from pathlib import Path
import os,subprocess,tempfile
ROOT=Path(__file__).resolve().parents[1]
common=r'''
#include "llmp_native_net.h"
#include "llmp_host_world.h"
#include "llmp_zombie.h"
#include <cassert>
#include <iostream>
#include <map>
using namespace llmp_native;
struct Entity{uint32_t model;Pose pos;bool human=false,foot=true;};
static Pose location{10,20,3,4};
static std::map<uint32_t,Entity> live{{1,{101,location,true,true}},{2,{100,location,false,true}},{3,{101,location,false,true}}};
static unsigned created=0,deleted=0,requested=0,released=0,configured=0;
static uint32_t returned=0;static bool loaded=true,available=true,fail_retire=false,native_ready=true;
static std::vector<uint32_t> released_hashes;
static uint32_t spawn(uint32_t model){++created;if(returned>=8&&!live.count(returned))live.emplace(returned,Entity{model,location,false,true});return returned;}
static void erase_model(uint32_t h){++deleted;if(h!=2||!fail_retire)live.erase(h);}
static void release_model(uint32_t h){++released;released_hashes.push_back(h);}
struct FakeClient{uint64_t id=11,host=11;uint32_t epoch=7;uint64_t identity()const{return id;}struct Scope{uint64_t id;uint32_t epoch;};Scope story(Clock::time_point)const{return {host,epoch};}};
struct FakeMenu{bool enabled=true;bool active()const{return enabled;}};
'''
mac=r'''
struct AvatarPool{template<class R>bool unchanged(R,const EntityPoolCut&)const{return true;}};[[maybe_unused]] static AvatarPool avatar_ped_pool;
[[maybe_unused]] static EntityPoolCut avatar_ped_cut(){EntityPoolCut c;c.failure=PoolFailure::None;for(const auto& x:live)c.handles.push_back(x.first);return c;}
[[maybe_unused]] static bool LLMPGuestRead(uint32_t,uint8_t*,uint32_t){return false;}[[maybe_unused]] static Pose avatar_read_pose(uint32_t h){return live.at(h).pos;}[[maybe_unused]] static uint32_t avatar_read_model(uint32_t h){return live.at(h).model;}
struct Ctx{};Ctx ctx;Ctx* g_c=&ctx;namespace natives{int Find(Ctx&,uint32_t){return native_ready;}}
struct{uint32_t ped=1;}g;
constexpr uint32_t coords=0x2B5C06E6,exists=0x46531797,create=0x4A673763,erase=0x0E3B49BF,freeze=0x20266A86,collision=0x2A7413EB,block=0x76247429,is_ped=0x0E2438E5,get_model=0x0A3D60CE;
enum:uint32_t{IS_MODEL_IN_CDIMAGE=1, REQUEST_MODEL,HAS_MODEL_LOADED,MARK_MODEL_AS_NO_LONGER_NEEDED,SET_CHAR_INVINCIBLE,IS_CHAR_IN_ANY_CAR};
static std::array<uint32_t,8> outs{};uint32_t Out(int i){return unsigned(i);}uint32_t OutVal(int i){return outs[i];}void Wr32(uint32_t i,uint32_t v){outs[i]=v;}
uint32_t Bits(float f){return fbits(f);}float Float(uint32_t f){return unbits(f);}
uint32_t N(uint32_t h,std::initializer_list<uint32_t> v){auto a=std::vector<uint32_t>(v);if(h==coords){auto p=live.at(a[0]).pos;Wr32(a[1],Bits(p.x));Wr32(a[2],Bits(p.y));Wr32(a[3],Bits(p.z));}else if(h==get_model)Wr32(a[1],live.at(a[0]).model);else if(h==create){assert(a[1]!=protagonist_player_model);Wr32(a[5],spawn(a[1]));}else if(h==erase)erase_model(OutVal(a[0]));else if(h==REQUEST_MODEL)++requested;else if(h==MARK_MODEL_AS_NO_LONGER_NEEDED)release_model(a[0]);else if(h==block||h==freeze||h==collision||h==SET_CHAR_INVINCIBLE||h==0x4FB30DB6u||h==0x04CF0105u)++configured;else assert(false);return 0;}
bool B(uint32_t h,std::initializer_list<uint32_t> v){const auto a=*v.begin();if(h==exists)return live.count(a);if(h==0x37C85316u)return live.at(a).human;if(h==IS_CHAR_IN_ANY_CAR)return !live.at(a).foot;if(h==IS_MODEL_IN_CDIMAGE||h==is_ped)return available;if(h==HAS_MODEL_LOADED)return loaded;assert(false);return false;}
void WarnF(const char*,...){}
'''
win=r'''
struct AvatarPool{template<class R>bool unchanged(R,const EntityPoolCut&)const{return true;}};[[maybe_unused]] static AvatarPool avatar_ped_pool;
[[maybe_unused]] static EntityPoolCut avatar_ped_cut(){EntityPoolCut c;c.failure=PoolFailure::None;for(const auto& x:live)c.handles.push_back(x.first);return c;}
[[maybe_unused]] static bool windows_guest_read(uint32_t,uint8_t*,uint32_t){return false;}[[maybe_unused]] static Pose windows_ambient_sample_pose(int h,bool){return live.at(uint32_t(h)).pos;}
namespace fixture_log{template<class... A>void info(const char*,A...){}}
namespace n{
using Ped=int;using Vehicle=int;struct Vector3{float x,y,z;};
bool handler(uint32_t){return native_ready;}bool DoesCharExist(Ped h){return live.count(uint32_t(h));}uint32_t GetCharModel(Ped h){return live.at(uint32_t(h)).model;}bool IsCharInAnyCar(Ped h){return !live.at(uint32_t(h)).foot;}
bool IsModelInCdimage(uint32_t){return available;}bool IsThisModelAPed(uint32_t){return available;}bool HasModelLoaded(uint32_t){return loaded;}
void RequestModel(uint32_t){++requested;}void MarkModelAsNoLongerNeeded(uint32_t h){release_model(h);}void DeleteChar(Ped& h){erase_model(uint32_t(h));h=0;}
void SetBlockingOfNonTemporaryEvents(Ped,bool){++configured;}void FreezeCharPosition(Ped,bool){++configured;}void SetCharCollision(Ped,bool){++configured;}void SetCharInvincible(Ped,bool){++configured;}void SetCharDefaultComponentVariation(Ped){++configured;}
template<class T>T invoke(uint32_t h,Ped p){assert(h==0x37C85316u);return T(live.at(uint32_t(p)).human);}
void invoke(uint32_t h,Ped p,float* x,float* y,float* z){assert(h==0x2B5C06E6u);auto at=live.at(uint32_t(p)).pos;*x=at.x;*y=at.y;*z=at.z;}
void invoke(uint32_t h,int type,uint32_t model,float,float,float,Ped* result,bool network){assert(h==0x4A673763&&type==4&&!network);*result=Ped(spawn(model));}
}
'''
for platform,path,decl in [('Mac','game-adapters/liberty-pro-max/llmp_native_frame.inc',mac),('Windows','game-client/native_crossplay.inc',win)]:
 frame=(ROOT/path).read_text()
 def part(a,b):
  i=frame.index(a);return frame[i:frame.index(b,i)]
 actual_avatar=part('struct Avatar {','static MissionActorReplicas')
 actual_begin=part('const auto appearance_scope=client.story(now);','std::vector<uint32_t> car_needed;')
 actual_swap=part('const bool replacing=a.ped&&a.model!=remote_model;','if(!a.ped||!ours(a))continue;')
 if platform=='Windows':actual_swap=actual_swap.replace('log::info(', 'fixture_log::info(')
 actual_finish=part('avatar_models.finish(','if(!menu.active()&&std::none_of')
 model_line=part('const uint32_t remote_model=','\n')+'\n' if platform=='Mac' else part('const uint32_t remote_model=','float dx=')
 configured_count='6' if platform=='Mac' else '4'
 fallback_test=r'''
 connected=true;loaded=true;e.model=protagonist_player_model;available=false;returned=10;
 tick(17);assert(created==6&&a.ped==9); // no ordinary fallback is supported
 available=true;tick(18);assert(created==7&&a.ped==10&&a.model==model_hash("m_y_multiplayer")&&live.at(10).model!=protagonist_player_model);
 tick(19);assert(created==7&&a.ped==10); // same advertisement does not churn
 e.model=103;returned=11;tick(20);assert(created==8&&a.ped==11&&a.model==103); // explicit ordinary appearance remains exact
 ''' if platform=='Mac' else ''
 source=common+decl+r'''
int main(){
 FakeClient client;FakeMenu menu;bool connected=true;[[maybe_unused]] const int me=1;[[maybe_unused]] bool safe_replica=true,full_replica=false;
'''+actual_avatar+r'''
 (void)seat_intents;
 MissionActorReplicas objective_visuals;AmbientPedVisuals ambient_peds;RemoteAvatarModels avatar_models;
 auto& a=avatars[0];a.id=22;a.ped=2;a.model=100;a.current=location;
 avatars[1].id=33;avatars[1].ped=3;avatars[1].model=101;
 auto ours=[&](const Avatar& av){return !av.ped_retire.active&&!av.car_retire.active&&av.ped&&uint32_t(av.ped)!=1&&live.count(uint32_t(av.ped))&&live.at(uint32_t(av.ped)).model==av.model;};
 auto remove_blip=[](Avatar& av){av.blip=0;};
 Remote r{};r.id=22;r.goal=location;WorldEntity e{};e.id=e.owner=22;e.kind=WorldPlayer;e.op=WorldSpawn;e.model=101;e.x=10;e.y=20;e.z=3;const auto* meta=&e;const size_t i=0;
 const auto start=Clock::time_point{}+std::chrono::seconds(10);
 auto tick=[&](unsigned sec,bool fresh=true){auto now=start+std::chrono::seconds(sec);r.seen=now;e.seen=fresh?now:now-std::chrono::seconds(1);a.applied=now;
'''+actual_begin+r'''
 '''+model_line+actual_swap+actual_finish+r'''
 };
 a.car=20;tick(0);assert(created==0&&deleted==0&&a.ped==2);a.car=0;
 live[2].foot=false;tick(1);assert(created==0&&deleted==0&&a.ped==2);live[2].foot=true;
 r.goal.car=1;r.goal.owner=22;tick(2);assert(created==0&&a.ped==2);r.goal=location;
 tick(3,false);assert(created==0&&a.ped==2);
 available=false;tick(4);assert(!requested&&a.ped==2);available=true;
 native_ready=false;tick(5);assert(!requested&&a.ped==2);native_ready=true;
 loaded=false;tick(6);assert(requested==1&&!released&&a.ped==2);
 e.model=102;tick(7);assert(released_hashes.back()==101&&a.ped==2);e.model=101;loaded=true;
 returned=0;tick(8);assert(created==1&&deleted==0&&a.ped==2&&released_hashes.back()==101);
 returned=1;tick(9);assert(created==2&&deleted==0&&a.ped==2);
 returned=3;tick(10);assert(created==3&&deleted==0&&a.ped==2);
 returned=4;live.emplace(4,Entity{101,location,true,true});tick(11);assert(created==4&&deleted==0&&a.ped==2);
 returned=8;fail_retire=true;tick(12);assert(created==5&&deleted==2&&live.count(2)&&!live.count(8)&&a.ped==2);
 // Source loop will now poll the original pending ped delete, never reissue.
 assert(a.ped_retire.active&&a.ped_retire.issued);fail_retire=false;
 returned=9;tick(13);assert(created==5&&deleted==2&&a.ped==2); // pending old remains excluded
 live.erase(2);a={}; // same proved-Gone cleanup as enclosing remove path
 tick(14);assert(created==6&&deleted==2&&!live.count(2)&&live.count(9)&&a.ped==9&&a.model==101&&configured=='''+configured_count+r''');
 // Loss of session or epoch after an uncompleted appearance request releases
 // only its model reference, never a peer/vehicle/native entity via this path.
 e.model=103;loaded=false;tick(15);const auto before=released;client.epoch++;connected=false;tick(16);assert(released==before+1&&released_hashes.back()==103&&a.ped==9);
 '''+fallback_test+r'''
 std::cout<<"actual peer appearance create-first, no seat mutation, model request cleanup PASS\n";
}
'''
 with tempfile.TemporaryDirectory(prefix='ll-peer-appearance-',dir=os.environ.get('TMPDIR')) as tmp:
  d=Path(tmp);(d/'fixture.cpp').write_text(source);exe=d/'fixture'
  subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-Wall','-Wextra','-Werror','-Wno-missing-field-initializers','-isystem',str(ROOT/'game-adapters/liberty-pro-max'),str(d/'fixture.cpp'),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
 print(platform,'PASS')
