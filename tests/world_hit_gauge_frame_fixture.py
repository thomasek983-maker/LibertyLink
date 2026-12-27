#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Exact source-extracted native proof, target gauge and inspect callbacks.
# Only native outputs are mocked; no game, save data or network access.
import os,pathlib,subprocess,sys,tempfile
root=pathlib.Path(sys.argv[1]) if len(sys.argv)>1 and (pathlib.Path(sys.argv[1])/'game-client').is_dir() else pathlib.Path(__file__).resolve().parents[1];header=root/'game-adapters/liberty-pro-max'
def braces(text,start):
 i=text.index('{',start);d=1;j=i+1
 while d:
  d+=(text[j]=='{')-(text[j]=='}');j+=1
 return text[start:j]
for mac,path in ((True,'game-adapters/liberty-pro-max/llmp_native_frame.inc'),(False,'game-client/native_crossplay.inc')):
 s=(root/path).read_text();i=s.index('const auto guest_ped_proof=');proof=s[i:s.index('static GuestWorldHits',i)]
 j=s.index('const auto forget_world_hit=',i);forget=braces(s,j)+';';j=s.index('guest_world_hits.inspect(world_targets',j);inspect=s[j:s.index('},forget_world_hit);',j)+len('},forget_world_hit);')]
 k=s.index('if(placed&&world_targets)',j);gauge=braces(s,k)
 common=r'''
#include "llmp_native_net.h"
#include <cassert>
#include <cstdio>
#include <bit>
using namespace llmp_native;using namespace std::chrono_literals;
struct Mock{uint32_t handle=0x201,model=42,health=100,clamp=0;bool human=false,dead=false,seated=false,mission=false,known=false,ready=true,active=true,stable=true,write_effect=true,lose_after_write=false,mine=true,delete_effect=true;unsigned writes=0,deletes=0,forgets=0;Pose at{100,100,5,0};EntityPoolCut cut;};
Mock game;uint32_t out[7]{};
struct Other{bool uses_ped(uint32_t)const{return game.known;}bool owns(uint32_t)const{return game.known;}} objective_visuals, zombie;
Other& online_zombie_wave(){return zombie;}
struct Drivers{template<class... Ts>bool uses(Ts&&...)const{return false;}}traffic_drivers,traffic_passengers;int traffic_driver_ops=0,traffic_passenger_ops=0;
struct Avatar{uint32_t ped;};std::vector<Avatar> avatars;
struct Pool{template<class Read>bool unchanged(Read, const EntityPoolCut&)const{return game.stable;}} guest_ped_pool;
bool current_ped_model(uint32_t h,uint32_t m){return h==game.handle&&m==game.model&&!game.human;}
struct AmbientPeds{bool uses(uint32_t h)const{return h==game.handle;}}ambient_peds;
'''
 native=(r'''
struct G{uint32_t ped=0x101;}g;struct C{} c;C* g_c=&c;
namespace natives{bool Find(C&,uint32_t){return game.ready;}}
constexpr uint32_t coords=0x2B5C06E6u,IS_CHAR_IN_ANY_CAR=0x71184DA3u,erase=0x14A7B0F6u,exists=0x46531797u,get_model=0x0A3D60CEu,collision=0x2A7413EBu,SET_CHAR_INVINCIBLE=0x2A58578Bu;
bool LLMPGuestRead(uint32_t,uint8_t*,uint32_t){return false;}
uint32_t Out(int i){return i;}uint32_t OutVal(int i){return out[i];}void Wr32(uint32_t i,uint32_t v){out[i]=v;}float Float(uint32_t v){return std::bit_cast<float>(v);}
bool B(uint32_t id,std::initializer_list<uint32_t>){if(id==exists)return game.cut.contains(game.handle);if(id==0x37C85316u)return game.human;if(id==IS_CHAR_IN_ANY_CAR)return game.seated;if(id==0x6A6B4F18u)return game.dead;if(id==0x05801768u)return game.mission;if(id==0x1DD624A0u)return game.mine;return false;}
void N(uint32_t id,std::initializer_list<uint32_t> args){auto i=args.begin();if(id==coords){++i;out[*i++]=std::bit_cast<uint32_t>(game.at.x);out[*i++]=std::bit_cast<uint32_t>(game.at.y);out[*i]=std::bit_cast<uint32_t>(game.at.z);}else if(id==get_model){++i;out[*i]=game.model;}else if(id==0x4B6C2256u){++i;out[*i]=game.health;}else if(id==0x575E2880u){++i;++game.writes;if(game.write_effect)game.health=game.clamp?game.clamp:*i;if(game.lose_after_write)game.stable=false;}else if(id==0x0AB9317Bu){++game.forgets;}else if(id==erase){++game.deletes;if(game.delete_effect)game.cut.handles.erase(std::remove(game.cut.handles.begin(),game.cut.handles.end(),game.handle),game.cut.handles.end());}}
''' if mac else r'''
uint32_t me=0x101;bool windows_guest_read(uint32_t,uint8_t*,uint32_t){return false;}
namespace n{using Ped=int;struct Vector3{float x,y,z;};bool handler(uint32_t){return game.ready;}bool DoesCharExist(uint32_t h){return game.cut.contains(h);}bool IsCharInAnyCar(uint32_t){return game.seated;}bool IsCharDead(uint32_t){return game.dead;}template<class T>T invoke(uint32_t id,uint32_t){return T((id==0x05801768u&&game.mission)||(id==0x37C85316u&&game.human));}
void invoke(uint32_t,uint32_t,float* x,float* y,float* z){*x=game.at.x;*y=game.at.y;*z=game.at.z;}void invoke(uint32_t id,uint32_t,uint32_t* h){*h=id==0x0A3D60CEu?game.model:game.health;}void SetCharHealth(uint32_t,uint32_t v){++game.writes;if(game.write_effect)game.health=game.clamp?game.clamp:v;if(game.lose_after_write)game.stable=false;}void SetCharCollision(uint32_t,bool){}void SetCharInvincible(uint32_t,bool){}void ClearCharLastDamageEntity(uint32_t){++game.forgets;}bool HasCharBeenDamagedByChar(uint32_t,uint32_t){return game.mine;}void DeleteChar(Ped&){++game.deletes;if(game.delete_effect)game.cut.handles.erase(std::remove(game.cut.handles.begin(),game.cut.handles.end(),game.handle),game.cut.handles.end());}}
''')
 body=r'''
int main(){auto now=Clock::now();auto guest_ped_read_ready=[](){return game.ready;};auto guest_ped_cut=[](){return game.ready?game.cut:EntityPoolCut{};};
 game.cut.failure=PoolFailure::None;game.cut.pool=0x10000;game.cut.objects=0x20000;game.cut.flags=0x30000;game.cut.entry=0x100;game.cut.count=8;game.cut.handles={0x101,0x201};
'''+proof+r'''
 const uint32_t h=game.handle;WorldEntity e{};e.id=100;e.model=game.model;e.x=game.at.x;e.y=game.at.y;e.z=game.at.z;const bool placed=true,world_targets=true;
 auto before=game.cut;before.handles.pop_back();AmbientPedWitness witness;GuestWorldHits guest_world_hits;
 auto allocate=[&](){witness={};return witness.allocate(e.id,before,game.cut,read_guest_ped(h,e.model),game.at,now);};
 '''+forget+r'''
 auto apply=[&](){'''+gauge+r'''};auto inspect=[&](){'''+inspect+r'''};
 const HostStoryState authority{9,4,false,now};unsigned sends=0,damage=0;
 auto frame=[&](){now+=10ms;inspect();guest_world_hits.pump(5,authority,std::nullopt,now,[&](const WorldHit& event){++sends;damage=event.damage;});};
 assert(allocate());game.write_effect=false;apply();assert(game.writes==1&&game.health==100);frame();assert(!sends);
 game.write_effect=true;game.clamp=900;apply();assert(game.writes==2&&game.health==900);frame();assert(!sends);
 game.clamp=0;game.lose_after_write=true;apply();assert(game.writes==3&&game.health==1000&&!game.stable);game.stable=true;game.lose_after_write=false;game.health=100;frame();assert(!sends);
 assert(allocate());game.cut.handles.back()+=1;apply();assert(game.writes==3);game.cut.handles.back()-=1;frame();assert(!sends);
 assert(allocate());game.health=0xffffffffu;apply();assert(game.writes==3);game.health=100;frame();assert(!sends);
 assert(allocate());apply();assert(game.writes==4&&game.health==1000);frame();assert(!sends);
 game.health=950;frame();assert(sends==1&&damage==50);
 std::puts("Exact native hit gauge: failed restore, clamp, pool loss, reuse and invalid read produce no report; verified 1000->950 produces 50 PASS");}
'''
 with tempfile.TemporaryDirectory() as d:
  f=pathlib.Path(d)/(('mac' if mac else 'win')+'.cpp');f.write_text(common+native+body);binary=f.with_suffix('');compiler=os.getenv('CXX','clang++');flags=['-Wno-misleading-indentation'] if 'g++' in pathlib.Path(compiler).name else [];subprocess.run([compiler,'-std=c++20','-Wall','-Wextra','-Werror',*flags,'-I'+str(header),str(f),'-o',str(binary)],check=True);subprocess.run([binary],check=True)
