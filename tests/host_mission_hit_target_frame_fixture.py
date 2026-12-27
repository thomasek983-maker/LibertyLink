#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compile both actual host LLS9 frame handlers; synthetic engine witnesses only."""
from pathlib import Path
import os,subprocess,tempfile
ROOT=Path(__file__).resolve().parents[1]
common=r'''
#include "llmp_native_net.h"
#include <cassert>
#include <cstdio>
using namespace llmp_native;
static constexpr uint32_t ped=50,model=0x44,blip=14,hostped=1;static uint32_t actual_model=model,health=100;
static Pose pos{10,20,3,0};static bool visible=true,exists_now=true,unknown=false,wrong_after_read=false,wrong_after_apply=false,dead=false,seated=false,wrong_ref=false,player_ped=false;static unsigned reads=0,applies=0;
static MissionHitEffect effect=MissionHitEffect::NoAttempt;
static void record(const char* label){for(auto x:{MissionHitEffect::NoAttempt,MissionHitEffect::ObservedDecrease,MissionHitEffect::NoObservedDecrease,MissionHitEffect::ReadbackUnavailable})if(std::string_view(label)==mission_hit_effect_label(x))effect=x;}
static uint32_t readhealth(){++reads;auto v=health;if(wrong_after_read){actual_model=0x99;wrong_after_read=false;}return v;}
static void applydamage(uint32_t d){++applies;health-=d;if(wrong_after_apply){actual_model=0x99;wrong_after_apply=false;}}
struct RefObs{MissionActorRef reference(uint32_t serial,uint8_t candidate,Clock::time_point){if(wrong_ref)return {};MissionActorRef r{};r.serial=serial;r.candidate=candidate;r.entity=ped;r.blip=blip;r.kind=ActorPed;return r;}};
struct MissionObs{uint8_t candidate(bool,Clock::time_point){return 1;}};
struct FakeClient{HostStoryState scope{};MissionActorSnapshot snapshot{};MissionHit hit{};std::array<Remote,1>peers{};WorldEntity meta{};
 HostStoryState story(Clock::time_point){return scope;}uint64_t identity(){return 99;}uint32_t route_candidate_revision(uint8_t,Clock::time_point){return 4;}
 MissionActorSnapshot verified_mission_actors(Clock::time_point){return snapshot;}
 const WorldEntity* world_entity(uint64_t){return &meta;}
 template<class Apply>void pump_mission_hits(Clock::time_point,Apply apply,bool verified){assert(verified);apply(hit);}
};
'''
mac=r'''
struct Context{};Context ctx;Context* g_c=&ctx;namespace natives{bool Find(Context&,uint32_t){return true;}}
static struct{uint32_t ped=hostped;}g;
constexpr uint32_t coords=0x2B5C06E6u,IS_CHAR_IN_ANY_CAR=0x71184DA3u;
static uint32_t out[8]{};uint32_t Out(int i){return i;}uint32_t OutVal(int i){return out[i];}void Wr32(uint32_t i,uint32_t v){out[i]=v;}float Float(uint32_t u){return unbits(u);}
bool B(uint32_t h,std::initializer_list<uint32_t>a){if(h==0x590A6FF4u)return visible;if(h==0x05801768u)return true;if(h==0x37C85316u)return player_ped;if(h==IS_CHAR_IN_ANY_CAR)return *a.begin()==ped&&seated;if(h==0x6A6B4F18u)return dead;if(h==0x2BC64736u)return true;assert(false);return false;}
uint32_t N(uint32_t h,std::initializer_list<uint32_t>args){std::vector<uint32_t>a(args);switch(h){case 0x5FD47B45u:return ped;case 0x1B731C3Fu:return visible?2:0;case 0x59B425DAu:out[a[1]]=1;return 0;case coords:if(!unknown){out[a[1]]=fbits(pos.x);out[a[2]]=fbits(pos.y);out[a[3]]=fbits(pos.z);}return 0;case 0x4B6C2256u:out[a[1]]=readhealth();return 0;case 0x6045426Eu:assert(a[0]==ped&&a[2]==1);applydamage(a[1]);return 0;}assert(false);return 0;}
void WarnF(const char*,const char* label){record(label);}
'''
win=r'''
static uint32_t me=hostped;
namespace n {struct Vector3{float x,y,z;};bool handler(uint32_t){return true;}bool IsCharInAnyCar(uint32_t h){return h==ped&&seated;}bool IsCharDead(uint32_t){return dead;}
template<class R>R invoke(uint32_t h){assert(h==0x2BC64736u);return R(true);}
template<class R>R invoke(uint32_t h,uint32_t){if(h==0x590A6FF4u)return R(visible);if(h==0x5FD47B45u)return R(ped);if(h==0x1B731C3Fu)return R(visible?2:0);if(h==0x05801768u)return R(true);if(h==0x37C85316u)return R(player_ped);assert(false);return R{};}
void invoke(uint32_t h,uint32_t,int* v){assert(h==0x59B425DAu);*v=1;}void invoke(uint32_t h,uint32_t who,float* x,float* y,float* z){assert(h==0x2B5C06E6u&&who==ped);if(!unknown){*x=pos.x;*y=pos.y;*z=pos.z;}}
void invoke(uint32_t h,uint32_t who,uint32_t* v){assert(h==0x4B6C2256u&&who==ped);*v=readhealth();}void invoke(uint32_t h,uint32_t who,uint32_t d,bool b){assert(h==0x6045426Eu&&who==ped&&b);applydamage(d);}}
namespace log {void info(const char*,const char* label){record(label);}}
'''
main=r'''
int main(){using namespace std::chrono;setenv("LLMP_SYNC_MISSION_COMBAT","1",1);auto now=Clock::now();FakeClient client;
 client.scope.id=99;client.scope.epoch=8;client.scope.active=true;client.scope.seen=now;
 client.hit={22,99,8,7,5,20,1,now,4};MissionActor a{};a.serial=5;a.model=model;a.kind=ActorPed;a.flags=ActorAlive|ActorVisual|ActorCombat;a.candidate=1;a.health=100;a.pose=pos;
 client.snapshot.id=99;client.snapshot.epoch=8;client.snapshot.candidate_revision=4;client.snapshot.revision=1;client.snapshot.seen=now;client.snapshot.actors={a};
 auto& peer=client.peers[0];peer.id=22;peer.goal=pos;peer.seen=now;client.meta.id=client.meta.owner=22;client.meta.seen=now;client.meta.kind=WorldPlayer;client.meta.health=100;
 struct Menu{bool active(){return true;}}menu;bool combat_participation_ready=true;RefObs refs;MissionObs mission;auto mission_actor_observation=[&]()->RefObs&{return refs;};auto mission_observation=[&]()->MissionObs&{return mission;};
 // The actual existing identity callback is covered separately by adapter-specific
 // replica fixture; here model and last position are engine readback witnesses.
 auto actor_ped_identity=[](uint32_t h,uint32_t m,Pose expected,bool known){return known&&h==ped&&exists_now&&!unknown&&m==actual_model&&mission_replica_position_matches(expected,pos);};
 auto step=[&]{effect=MissionHitEffect::NoAttempt;
'''
end=r'''
 };
 step();assert(applies==1&&health==80&&effect==MissionHitEffect::ObservedDecrease);
 player_ped=true;step();assert(applies==1);player_ped=false;actual_model=0x99;step();assert(applies==1);actual_model=model;pos.x=500;step();assert(applies==1);pos=a.pose;
 wrong_ref=true;step();assert(applies==1);wrong_ref=false;unknown=true;step();assert(applies==1);unknown=false;visible=false;step();assert(applies==1);visible=true;
 ++client.snapshot.candidate_revision;step();assert(applies==1);--client.snapshot.candidate_revision;
 wrong_after_read=true;step();assert(applies==1&&effect==MissionHitEffect::NoAttempt);actual_model=model;
 wrong_after_apply=true;step();assert(applies==2&&health==60&&effect==MissionHitEffect::ReadbackUnavailable);actual_model=model;
 step();assert(applies==3&&health==40&&effect==MissionHitEffect::ObservedDecrease);
 std::puts("actual host mission target bind, same-model position reuse, pre/post readback guard PASS");
}
'''
for label,file,decl in [('Mac','game-adapters/liberty-pro-max/llmp_native_frame.inc',mac),('Windows','game-client/native_crossplay.inc',win)]:
 frame=(ROOT/file).read_text();i=frame.index('if(mission_combat_enabled()&&menu.active())client.pump_mission_hits');j=frame.index('},true);',i)+len('},true);');actual=frame[i:j]
 with tempfile.TemporaryDirectory() as d:
  p=Path(d)/'fixture.cpp';p.write_text((common+decl+main+actual+end).replace('namespace log','namespace fixture_log').replace('log::info(','fixture_log::info('));exe=Path(d)/'fixture';subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-Wall','-Wextra','-Werror','-isystem',str(ROOT/'game-adapters/liberty-pro-max'),str(p),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
 print(label,'PASS')
