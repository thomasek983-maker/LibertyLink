#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Exact native read/classification excerpts with mocked game calls. No game.
import os,pathlib,subprocess,tempfile
R=pathlib.Path(__file__).resolve().parents[1]
M=(R/'game-adapters/liberty-pro-max/llmp_native_frame.inc').read_text()
W=(R/'game-client/native_crossplay.inc').read_text()
def extract(s, a, b, start=0):
 return s[s.index(a,start):s.index(b,s.index(a,start))]
def brace(s,a,start=0):
 i=s.index(a,start);j=s.index('{',i)+1;d=1
 while d:d+=(s[j]=='{')-(s[j]=='}');j+=1
 return s[i:j]
COMMON=r'''
#include "llmp_host_world.h"
#undef NDEBUG
#include <cassert>
#include <bit>
using namespace llmp_native;
struct Avatar{uint64_t id;uint32_t ped,car;};std::array<Avatar,1> avatars{{{2,11,21}}};
struct Game{uint32_t ped=10,driver=10,player=5,car=20;bool exists=true,ready=true,in_car=true,vanish=false;unsigned coord=3,reads=0;Pose at{100,200,30,0};}game;
uint32_t local_car=20;Pose own{100,200,30,0,1};bool peer_ped_covered(uint32_t){return false;}bool peer_car_covered(uint32_t){return false;}
'''
MAC=r'''
struct G{uint32_t ped=10;}g; int context=0,*g_c=&context;constexpr uint32_t participation_player=5;
constexpr uint32_t exists=1,car_exists=2,coords=3,car_coords=4,GET_CHAR_HEADING=5,car_heading=6,IS_CHAR_IN_ANY_CAR=7,GET_PLAYER_CHAR=8,driver=9;
uint32_t out[8]{};uint32_t Out(uint32_t i){return i;}uint32_t OutVal(uint32_t i){return out[i];}void Wr32(uint32_t i,uint32_t v){out[i]=v;}float Float(uint32_t u){return std::bit_cast<float>(u);}
namespace natives{bool Find(int,uint32_t){return game.ready;}}
bool present(){++game.reads;return game.exists&&(!game.vanish||game.reads<2);}
bool B(uint32_t h,std::initializer_list<uint32_t>){if(h==exists||h==car_exists)return present();if(h==IS_CHAR_IN_ANY_CAR)return game.in_car;return false;}
uint32_t N(uint32_t h,std::initializer_list<uint32_t> a){auto v=a.begin();if(h==0x62E319C6u)return game.player;if(h==GET_PLAYER_CHAR)out[v[1]]=game.ped;else if(h==driver)out[v[1]]=game.driver;else if(h==coords||h==car_coords){float p[]={game.at.x,game.at.y,game.at.z};for(unsigned i=0;i<game.coord;++i)out[v[i+1]]=std::bit_cast<uint32_t>(p[i]);}else if(h==GET_CHAR_HEADING||h==car_heading)out[v[1]]=0;return 0;}
uint32_t CurrentCar(){return game.car;}bool known_car(uint32_t h){return h==21;}
'''
WIN=r'''
constexpr int me=10, player=5;
bool present(){++game.reads;return game.exists&&(!game.vanish||game.reads<2);}
namespace n {using Ped=int;using Vehicle=int;bool handler(uint32_t){return game.ready;}int GetPlayerId(){return int(game.player);}int GetPlayerChar(int){return int(game.ped);}bool DoesCharExist(Ped){return present();}bool DoesVehicleExist(Vehicle){return present();}bool IsCharInAnyCar(Ped){return game.in_car;}Vehicle StoreCarCharIsInNoSave(Ped){return int(game.car);}
void invoke(uint32_t,Vehicle,Ped* d){*d=int(game.driver);}void invoke(uint32_t,int,float* x,float* y,float* z){float* a[]={x,y,z};float p[]={game.at.x,game.at.y,game.at.z};for(unsigned i=0;i<game.coord;++i)*a[i]=p[i];}void invoke(uint32_t,int,float* h){*h=0;}}
bool windows_ambient_ped_readers_ready(){return game.ready;}bool windows_ambient_car_readers_ready(){return game.ready;}bool known_car(uint32_t h){return h==21;}
template<class K>bool windows_ambient_car_candidate(n::Vehicle,n::Ped,n::Vehicle,K){return false;}
'''
MAIN=r'''
int main(){auto now=Clock::now();
 @POSE@
 auto classify=[&](uint8_t kind,uint32_t h)->HostRead{if(kind==WorldPed){@PED@ return HostRead::Excluded;} @CAR@ return HostRead::Excluded;};
 auto omission=[&](uint8_t kind,uint32_t h){WorldEntity e{};const auto verdict=HostRead::Excluded;@EXCLUDED@ return e.seen==now;};
 game={};assert(classify(WorldPed,10)==HostRead::LocalPlayer);game.ped=11;assert(classify(WorldPed,10)==HostRead::Unreadable);
 game={};assert(classify(WorldVehicle,20)==HostRead::LocalPlayer);game.car=22;assert(classify(WorldVehicle,20)==HostRead::Excluded);game.car=20;game.driver=12;assert(classify(WorldVehicle,20)==HostRead::Excluded);
 // Raw stale replica references must not hide an ordinary live member.
 game={};assert(classify(WorldPed,11)==HostRead::Excluded);assert(classify(WorldVehicle,21)==HostRead::Excluded);
 for(auto kind:{WorldPed,WorldVehicle}){game={};assert(omission(kind,11));game={};game.at={0,0,0,0};assert(omission(kind,11));game={};game.at.x=100000.f;assert(!omission(kind,11));game={};game.coord=0;assert(!omission(kind,11));game={};game.coord=2;assert(!omission(kind,11));game={};game.exists=false;assert(!omission(kind,11));game={};game.vanish=true;assert(!omission(kind,11));}
}
'''
def go(label,s,mock,ped,car,pose):
 i=s.index('const auto result=host_world.publish');j=s.index('}();if(verdict==HostRead::Excluded)',i)
 excluded=brace(s,'if(verdict==HostRead::Excluded)',j)
 code=COMMON+mock+MAIN.replace('@PED@',ped).replace('@CAR@',car).replace('@POSE@',pose).replace('@EXCLUDED@',excluded)
 with tempfile.TemporaryDirectory() as d:
  p=pathlib.Path(d)/'fixture.cpp';p.write_text(code);exe=p.with_suffix('')
  subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-I'+str(R/'game-adapters/liberty-pro-max'),str(p),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
 print(label,'current local identity, stale replica, complete/missing/partial/finite poison/existence readback PASS')
i=M.index('const auto result=host_world.publish');j=W.index('const auto result=host_world.publish')
go('Mac',M,MAC,extract(M,'if(h==g.ped','const bool vitality=',i),extract(M,'// The player\'s own current car','const auto seats=occupancy(h)',i),extract(M,'auto read_pose=','// Tri-state:',0))
wpose=brace(W,'static llmp_native::Pose windows_ambient_sample_pose').replace('static llmp_native::Pose windows_ambient_sample_pose(int handle,bool vehicle){','auto windows_ambient_sample_pose=[&](int handle,bool vehicle)->llmp_native::Pose{')+';'
go('Windows',W,WIN,extract(W,'const n::Ped ped=n::Ped(h);','const bool vitality=',j),extract(W,'const n::Vehicle car=n::Vehicle(h);','const auto seats=occupancy(car)',j),wpose)
