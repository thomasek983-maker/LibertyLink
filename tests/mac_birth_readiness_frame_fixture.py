#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exact extracted Mac readiness observer; fake read-only natives, no game."""
from pathlib import Path
import os,subprocess,tempfile
R=Path(__file__).resolve().parents[1]
s=(R/'game-adapters/liberty-pro-max/llmp_native_frame.inc').read_text()
a=s.index('// Private offline readiness observer');b=s.index('// These are wire/authority checks',a)
cpp=r'''
#include "llmp_native_net.h"
#include "llmp_mac_birth_readiness_config.h"
#include <cassert>
#include <iostream>
#include <map>
using namespace llmp_native;
struct Ctx{};Ctx ctx;Ctx* g_c=&ctx;
struct {uint32_t ped=42,player=3;bool menu=false;std::string loading;} g;
uint32_t g_base=0x50000;
constexpr uint32_t GET_PLAYER_CHAR=0x511454A9u;
enum class Mock {OK,MissingHandler,NoCollisionHandler,NoScene,Paused,PlayerSentinel,TargetSentinel,ViewportSentinel,ProjectionSentinel,UnknownWitness,ForeignWitness,FullPool,ChangedPool,ChangedViewport,ChangedThread,Unloaded,Unlisted};
Mock scenario=Mock::OK;bool scratch_ok=true,scratch_writable=true;int lookups=0,calls=0,thread_reads=0,viewport_reads=0;std::set<uint32_t> found;
namespace natives{bool Find(Ctx&,uint32_t h){++lookups;found.insert(h);return !(scenario==Mock::MissingHandler&&h==0x2F1D6843u)&&!(scenario==Mock::NoCollisionHandler&&h==0x7C3939E7u);}}
enum class Prot:uint8_t{R=1,RW=3};struct {struct {bool IsCommitted(uint32_t)const{return true;}Prot QueryProt(uint32_t)const{return scratch_writable?Prot::RW:Prot::R;}} mem;} process;auto* g_proc=&process;
uint32_t outs[8]{};uint32_t Out(int j){return g_base+0xa0+4*unsigned(j);}uint32_t OutVal(int j){return outs[j];}void Wr32(uint32_t p,uint32_t v){assert(p>=Out(0)&&p<=Out(7));outs[(p-Out(0))/4]=v;}
uint32_t Bits(float f){return fbits(f);}float Float(uint32_t v){return unbits(v);}uint32_t ModelHash(const char* x){return model_hash(x);}
namespace llmp_native {enum class MiniAccess:uint8_t{Ready,Unavailable};}
MiniAccess LLMPMiniAccess(bool network){assert(!network);return scenario==Mock::NoScene?MiniAccess::Unavailable:MiniAccess::Ready;}
void WarnF(const char*,...){}
std::map<uint32_t,uint8_t> mem;
void word(uint32_t p,uint32_t n){for(int i=0;i<4;i++)mem[p+i]=uint8_t(n>>(8*i));}
void reset(Mock m){scenario=m;lookups=calls=thread_reads=viewport_reads=0;found.clear();mem.clear();g_base=0x50000;scratch_ok=scratch_writable=true;g={42,3,false,{}};
 word(entity_pools_1080.vehicles,0x10000);word(0x10000,0x20000);word(0x10004,0x30000);word(0x10008,8);word(0x1000c,0x100);word(0x10014,m==Mock::FullPool?6:2);
 for(uint32_t i=0;i<8;i++)mem[0x30000+i]=0x80;
 mem[0x30001]=1;mem[0x30002]=2;if(m==Mock::FullPool)for(uint32_t i=3;i<7;i++)mem[0x30000+i]=uint8_t(i);
}
bool LLMPGuestRead(uint32_t p,uint8_t* dst,uint32_t n){if(p==Out(0)&&n==32){if(!scratch_ok)return false;std::fill(dst,dst+n,0);return true;}for(uint32_t i=0;i<n;++i){auto it=mem.find(p+i);if(it==mem.end())return false;dst[i]=it->second;}return true;}
std::optional<std::pair<uint32_t,uint32_t>> local_player(){return std::pair{g.player,g.ped};}
std::optional<uint32_t> thread(){++thread_reads;return scenario==Mock::ChangedThread&&thread_reads>1?0x1234001u:0x1234000u;}
uint32_t N(uint32_t h,std::initializer_list<uint32_t> args){++calls;std::vector<uint32_t> a(args);
 switch(h){
  case GET_PLAYER_CHAR:assert(a.size()==2&&a[0]==g.player);if(scenario!=Mock::PlayerSentinel)Wr32(a[1],g.ped);break;
  case 0x2B5C06E6u:assert(a.size()==4&&a[0]==g.ped);Wr32(a[1],Bits(10));Wr32(a[2],Bits(20));Wr32(a[3],Bits(5));break;
  case 0x737F24F9u:assert(a.size()==7&&a[0]==g.ped&&Float(a[1])==0&&Float(a[2])==5&&Float(a[3])==0);if(scenario!=Mock::TargetSentinel){Wr32(a[4],Bits(10));Wr32(a[5],Bits(25));Wr32(a[6],Bits(5));}break;
  case 0x57F7558Bu:assert(a.size()==1);if(scenario!=Mock::ViewportSentinel)Wr32(a[0],scenario==Mock::ChangedViewport&&++viewport_reads>1?24:23);break;
  case 0x0A7E36E5u:assert(a.size()==7&&Float(a[3])==60);if(scenario!=Mock::UnknownWitness)Wr32(a[6],scenario==Mock::ForeignWitness?0x999:0x101);break;
  case 0x5FF84497u:assert(a.size()==2&&a[0]==0x101);Wr32(a[1],ModelHash("sentinel"));if(scenario==Mock::ChangedPool)mem[0x30002]=3;break;
  default:assert(false&&"Unapproved or mutating native dispatched");
 }return 0;
}
bool B(uint32_t h,std::initializer_list<uint32_t> args){++calls;std::vector<uint32_t> a(args);
 switch(h){
  case 0x6C4568A7u:assert(a.empty());return scenario==Mock::Paused;
  case 0x5DE43980u:case 0x4ECE1AD2u:case 0x01399789u:case 0x61DA102Eu:assert(a.empty());return false;
  case 0x08274BA4u:case 0x30CD2F1Fu:assert(a.size()==1&&a[0]==g.player);return true;
  case 0x12AE0E27u:assert(a.size()==1&&a[0]==g.player);return false;
  case 0x71184DA3u:case 0x46531797u:assert(a.size()==1&&a[0]==g.ped);return h==0x46531797u;
  case 0x5D2B2A9Au:assert(a.size()==1);return a[0]==23||a[0]==24;
  case 0x287A49A5u:assert(a.size()==6&&Float(a[0])==10&&Float(a[1])==25&&Float(a[2])==5&&a[3]==23);if(scenario!=Mock::ProjectionSentinel){Wr32(a[4],Bits(.5));Wr32(a[5],Bits(.5));}return true;
  case 0x67A42263u:assert(a.size()==1);return true;
  case 0x771C2838u:case 0x6EA92FD5u:case 0x4E61480Au:assert(a.size()==1&&a[0]==ModelHash("admiral"));return !(scenario==Mock::Unlisted&&h==0x771C2838u)&&!(scenario==Mock::Unloaded&&h==0x4E61480Au);
  default:assert(false&&"Unapproved or mutating bool native dispatched");return false;
 }
}
'''+s[a:b]+r'''
int main(){using S=MacBirthReadiness::Stage;reset(Mock::OK);
#if !defined(LLMP_PRIVATE_MAC_BIRTH_READINESS) || LLMP_PRIVATE_MAC_BIRTH_READINESS != 1
 setenv("LLMP_TEST_MAC_BIRTH_READINESS","1",1);assert(LLMPMacBirthReadinessObserve(thread,local_player).stage==S::Disabled&&!calls&&!lookups&&!thread_reads);std::cout<<"Production compile: readiness flag inert PASS\n";return 0;
#else
 unsetenv("LLMP_TEST_MAC_BIRTH_READINESS");assert(LLMPMacBirthReadinessObserve(thread,local_player).stage==S::Disabled&&!calls&&!lookups&&!thread_reads);
 setenv("LLMP_TEST_MAC_BIRTH_READINESS","1",1);setenv("GTAIV_SAVE_SYNC","1",1);assert(LLMPMacBirthReadinessObserve(thread,local_player).stage==S::ProfileFlags&&!calls&&!lookups&&!thread_reads);
 setenv("GTAIV_SAVE_SYNC","0",1);setenv("GTAIV_ACHIEVEMENTS","0",1);setenv("GTAIV_STEAM_ACHIEVEMENTS","0",1);unsetenv("XDG_DATA_HOME");assert(LLMPMacBirthReadinessObserve(thread,local_player).stage==S::ProfileFlags&&!calls&&!lookups&&!thread_reads);setenv("XDG_DATA_HOME","/isolated/test-only",1);setenv("LLMP_NATIVE_HOST","127.0.0.1",1);assert(LLMPMacBirthReadinessObserve(thread,local_player).stage==S::ProfileFlags&&!calls&&!lookups&&!thread_reads);unsetenv("LLMP_NATIVE_HOST");
 setenv("LLMP_AUTO_JOIN","1",1);assert(LLMPMacBirthReadinessObserve(thread,local_player).stage==S::ProfileFlags&&!calls&&!lookups&&!thread_reads);unsetenv("LLMP_AUTO_JOIN");
 for(const char* key:{"LLMP_COMMUNITY_ISOLATED_ROOT","LLMP_COMMUNITY_PROFILE_PROBE","LLMP_TEST_RADAR_OBSERVER","GTAIV_TRAINER"}){setenv(key,"",1);assert(LLMPMacBirthReadinessObserve(thread,local_player).stage==S::ProfileFlags&&!calls&&!lookups&&!thread_reads);unsetenv(key);}
 reset(Mock::OK);scratch_writable=false;assert(LLMPMacBirthReadinessObserve(thread,local_player).stage==S::Context&&!calls&&!lookups&&!thread_reads);
 reset(Mock::OK);scratch_ok=false;assert(LLMPMacBirthReadinessObserve(thread,local_player).stage==S::Context&&!calls&&!lookups);
 for(const auto& [m,stage]:std::vector<std::pair<Mock,S>>{{Mock::MissingHandler,S::Handlers},{Mock::NoScene,S::Scene},{Mock::Paused,S::Scene},{Mock::PlayerSentinel,S::Player},{Mock::TargetSentinel,S::Target},{Mock::ViewportSentinel,S::Viewport},{Mock::ProjectionSentinel,S::Viewport},{Mock::UnknownWitness,S::PoolWitness},{Mock::ForeignWitness,S::PoolCut},{Mock::FullPool,S::PoolHeadroom},{Mock::ChangedPool,S::PoolCut},{Mock::ChangedViewport,S::Changed},{Mock::ChangedThread,S::Changed},{Mock::Unloaded,S::ModelUnloaded},{Mock::Unlisted,S::ModelUnavailable},{Mock::NoCollisionHandler,S::ObservedOnly},{Mock::OK,S::ObservedOnly}}){reset(m);auto result=LLMPMacBirthReadinessObserve(thread,local_player);assert(result.stage==stage&&!result.allocation_authorized);if(m==Mock::NoCollisionHandler)assert(!result.collision_lookup);if(m==Mock::OK){assert(result.allocator_lookup&&result.collision_lookup&&result.viewport&&result.pool&&result.model&&result.loaded);assert(found.count(0x2F1D6843u)&&found.count(0x502B5185u)&&found.count(0x00FA0E33u)&&found.count(0x7C3939E7u)&&!found.count(0xDDC60C11u));}}
 std::cout<<"Actual offline Mac birth readiness callback: explicit flag, save/online refusals, scratch sentinel, local offset/active game viewport, witnessed pool/headroom, changed cut/thread/viewport, stock model loaded: PASS. No CREATE_CAR, model request, collision getter, warp, delete, or mutation dispatched.\n";
#endif
}
'''
cpp=cpp.replace('#include <map>','#include <map>\n#include <set>')
with tempfile.TemporaryDirectory() as d:
 p=Path(d)/'fixture.cpp';p.write_text(cpp);exe=p.with_suffix('')
 for flags in ([],['-DLLMP_PRIVATE_MAC_BIRTH_READINESS=1']):
  subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-Wall','-Wextra','-Werror',*flags,'-isystem',str(R/'game-adapters/liberty-pro-max'),str(p),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
