#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exact Mac/Windows remote driver mutation branches, mocked native reads."""
import os,pathlib,subprocess,tempfile,sys
R=pathlib.Path(__file__).resolve().parents[1]
common=r'''
#include "llmp_native_net.h"
#undef NDEBUG
#include <cassert>
using namespace llmp_native;using namespace std::chrono_literals;
struct Game {uint32_t seatDriver=0,car=0,localDriver=1,missing=0;bool seated=false,driverKnown=true,carKnown=true,owned=true,seatChange=false;unsigned releases=0,removes=0,warps=0,exits=0,moves=0,freezes=0,reads=0;}game;
struct Avatar{uint64_t id=99;uint32_t ped=2,car=20,car_kind=1;Pose current{5,6,7,0};DriverReplicaMount mount;};
static uint32_t read_driver(uint32_t car){if(game.seatChange&&++game.reads>1)return 33;return car==20?game.seatDriver:game.localDriver;}
static bool has(uint32_t h){return h!=game.missing;}
static uint32_t ped_car(uint32_t){return game.seated&&game.carKnown?game.car:0;}
static uint32_t seat_of(uint32_t c,uint32_t){return c==17?1u:0u;}
struct Intents{void mark(uint32_t,uint32_t,Clock::time_point){}}seat_intents;
'''
mac=r'''
int context=0,*g_c=&context;namespace natives{bool Find(int,uint32_t h){return has(h);}}
struct{uint32_t ped=1;}g;
constexpr uint32_t driver=0x22457083u,IS_CHAR_IN_ANY_CAR=0x71184DA3u,GET_CAR_CHAR_IS_USING=0x21CC647Fu,car_exists=0x67A42263u,freeze=1,WARP_CHAR_INTO_CAR=2,car_move=3,SET_CAR_HEADING=4;
uint32_t out[8]{};uint32_t Out(uint32_t i){return i;}uint32_t OutVal(uint32_t i){return out[i];}void Wr32(uint32_t i,uint32_t v){out[i]=v;}uint32_t Bits(float f){return fbits(f);}
bool B(uint32_t hash,std::initializer_list<uint32_t> vals){assert(has(hash));if(hash==IS_CHAR_IN_ANY_CAR)return game.seated;if(hash==car_exists)return *vals.begin()==20||*vals.begin()==17;return false;}
void N(uint32_t hash,std::initializer_list<uint32_t> vals){assert(has(hash));auto v=vals.begin();if(hash==driver){if(game.driverKnown)out[v[1]]=read_driver(v[0]);}else if(hash==GET_CAR_CHAR_IS_USING){if(game.carKnown)out[v[1]]=game.car;}else if(hash==WARP_CHAR_INTO_CAR)++game.warps;else if(hash==freeze)++game.freezes;else if(hash==car_move||hash==SET_CAR_HEADING)++game.moves;else assert(false);}
void exit_car(uint32_t,Pose){++game.exits;}
'''
win=r'''
namespace n{using Ped=int;using Vehicle=int;struct Vector3{float x,y,z;};bool handler(uint32_t h){return has(h);}bool DoesVehicleExist(Vehicle h){return h==20||h==17;}bool IsCharInAnyCar(Ped){return game.seated;}
int GetDriverOfCar(Vehicle h){return game.driverKnown?int(read_driver(h)):0;}int StoreCarCharIsInNoSave(Ped p){return ped_car(p);}
void invoke(uint32_t hash,Vehicle h,Ped* out){assert(has(hash));if(hash==0x22457083u){if(game.driverKnown)*out=int(read_driver(h));}else if(hash==0x21CC647Fu){if(game.carKnown)*out=int(game.car);}else assert(false);}
void WarpCharFromCarToCoord(Ped,Vector3){++game.exits;}void FreezeCharPosition(Ped,bool){++game.freezes;}void WarpCharIntoCar(Ped,Vehicle){++game.warps;}void SetCarCoordinatesNoOffset(Vehicle,Vector3){++game.moves;}void invoke(uint32_t,Vehicle,float){++game.moves;}}
constexpr int me=1;
'''
main=r'''
int main(){[[maybe_unused]] uint32_t local_car=17;[[maybe_unused]] Pose own{5,6,7,0,1,1,0};Avatar a;std::array<Avatar,1> avatars{{Avatar{77,3,17,1,{},{} }}};
 const auto car_ours=[&](const Avatar& v){return v.car&&game.owned;};const auto ours=car_ours;
 const auto release_car=[&](Avatar& v){++game.releases;v.car=0;return true;};const auto remove=[&](Avatar&){++game.removes;return true;};
 Remote r{};r.id=99;r.goal={5,6,7,0,1,99,0};auto now=Clock::now();
 auto drive=[&]{now+=500ms;r.seen=now;for(int once=0;once<1;++once){@BODY@}};
 auto reset=[&]{game={};a={};};
 auto quiet=[&]{return !game.releases&&!game.removes&&!game.warps&&!game.exits&&!game.moves&&!game.freezes&&a.car==20;};
 game.driverKnown=false;drive();assert(quiet());
 reset();game.seated=true;game.carKnown=false;drive();assert(quiet());
 reset();game.seated=true;game.car=0;drive();assert(quiet());
 reset();game.missing=0x22457083u;drive();assert(quiet());
 reset();game.missing=0x21CC647Fu;drive();assert(quiet());
 reset();game.seatChange=true;drive();assert(quiet());
 reset();drive();assert(game.warps==1&&game.freezes==1&&!game.releases&&!game.moves);
 reset();game.seated=true;game.car=20;game.seatDriver=2;drive();assert(game.moves==2&&!game.warps&&!game.exits&&!game.releases);
 reset();game.seatDriver=33;drive();assert(game.releases==1&&!game.warps&&!game.moves);
}
'''
def block(s,start):
 i=s.index('{',start);j=i+1;d=1
 while d:d+=(s[j]=='{')-(s[j]=='}');j+=1
 return s[start:j]
for label,rel,mock in [('Mac','game-adapters/liberty-pro-max/llmp_native_frame.inc',mac),('Windows','game-client/native_crossplay.inc',win)]:
 if len(sys.argv)>1 and label not in sys.argv[1:]:continue
 s=(R/rel).read_text();i=s.index('if(cars_ready&&driving(r.goal)&&fresh_remote_driver');i=s.index('if(car_ours(a)&&ours(a)){',i);body=block(s,i)
 with tempfile.TemporaryDirectory() as d:
  p=pathlib.Path(d)/'fixture.cpp';source=common+mock+main.replace('@BODY@',body)
  if label=='Windows':source=source.replace('uint32_t ped=2,car=20,car_kind=1;','int ped=2,car=20;uint32_t car_kind=1;').replace('uint32_t local_car=17','int local_car=17')
  p.write_text(source);exe=p.with_suffix('')
  subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-Wall','-Wextra','-Werror','-Wno-misleading-indentation','-Wno-unused-function','-I'+str(R/'game-adapters/liberty-pro-max'),str(p),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
 print(label,'actual remote driver unknown reads HOLD, verified mount/move/relinquish PASS')
