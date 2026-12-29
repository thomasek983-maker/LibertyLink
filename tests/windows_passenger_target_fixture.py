#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compile the actual Windows passenger-target callback, not a second implementation."""
import pathlib, subprocess, tempfile, sys
R=pathlib.Path(__file__).resolve().parents[1]
src=pathlib.Path(sys.argv[1]) if len(sys.argv)>1 else R/'game-client/native_crossplay.inc'
s=src.read_text(encoding='utf-8')
i=s.index('auto target_for=[&]()->n::Vehicle{')
j=s.index('const auto target=target_for();',i)
callback=s[i:j]
k=s.rfind('for(size_t i=0;i<avatars.size();++i){',0,i)
l=s.index('const bool ride_pressed=',j)
frame=s[k:l]
code=r'''
#include "llmp_native_net.h"
#include "llmp_entity_pool.h"
#include <cstdio>
using namespace llmp_native;
using namespace std::chrono_literals;
namespace n {
using Vehicle=int;struct V {float x,y,z;};
static bool invalidated=false, invalidate_on_hold=false, occupied=false;static int passenger_car=0,warps=0,exits=0;
bool handler(uint32_t){return true;}
bool DoesVehicleExist(Vehicle h){return h==10||h==20;}
uint32_t GetCarModel(Vehicle){return car_hash(1);}
int GetDriverOfCar(Vehicle){return 1;}
bool IsCharInAnyCar(int p){return p==1||passenger_car!=0;}
Vehicle StoreCarCharIsInNoSave(int p){return p==1?10:passenger_car;}
bool IsCarPassengerSeatFree(int,uint32_t){return !occupied;}
void FreezeCharPosition(int,bool hold){if(!hold&&invalidate_on_hold)invalidated=true;}
void WarpCharIntoCarAsPassenger(int,int car,uint32_t){++warps;passenger_car=car;}
void WarpCharFromCarToCoord(int,V){++exits;passenger_car=0;}
void SetCharCoordinatesNoOffset(int,V){}
}
struct Avatar {uint64_t id=0;int car=0;uint32_t car_kind=1,car_serial=41;int ped=2;Pose current{};RemotePassengerHold seat_hold{};};
struct Fixture {
  Clock::time_point now=Clock::now();
  std::array<Avatar,3> avatars{{{2,0},{3,20},{}}};
  struct Client {std::array<Remote,3> peers{};std::array<WorldEntity,3> records{};uint64_t identity()const{return 1;}const WorldEntity* world_entity(uint64_t id)const{for(const auto& w:records)if(w.id==id)return &w;return nullptr;}} client;
  Avatar& a=avatars[0]; Remote& r=client.peers[0]; Remote& driver=client.peers[1];
  Pose own{1,2,3,4,1,0,0,41}; DriverSeatMap seats{1,41,3,0};
  int local_car=10,me=1;bool body=true,car=true,local=true,pool=true;uint32_t capacity=3;
  EntityPoolCut cut;ReplicaSeatIntents seat_intents;
  Fixture(){
    n::invalidated=n::invalidate_on_hold=n::occupied=false;n::passenger_car=n::warps=n::exits=0;
    r.id=2;r.goal={1,2,3,4,1,3,1,41};r.seen=now;r.named_vehicle_seen=true;
    driver.id=3;driver.goal={1,2,3,4,1,3,0,41};driver.seen=now;driver.named_vehicle_seen=true;
    for(size_t k=0;k<2;++k){auto& w=client.records[k];w.id=w.owner=client.peers[k].id;w.kind=WorldPlayer;w.op=WorldSpawn;w.model=0x879495e2u;w.x=1;w.y=2;w.z=3;w.health=100;w.state=64;w.seen=now;}
    add_driver_seat_map(client.records[1],seats);
    cut.failure=PoolFailure::None;cut.handles={10,20};
  }
  bool ours(const Avatar&)const{return true;}
  bool observe_peer_ped(Avatar&,const Remote&)const{return body&&!n::invalidated;}
  bool named_peer_car_covered(Avatar& d,const Remote& p)const{return car&&!n::invalidated&&d.id==p.id&&d.car_serial==p.goal.vehicle&&d.car_kind==p.goal.car&&AmbientOverlap::named_driver(p,client.world_entity(p.id),now);}
  bool driver_attached(const Avatar&)const{return true;}
  bool local_passenger_driver()const{return local;}
  const EntityPoolCut& peer_car_cut()const{return cut;}
  bool guest_vehicle_unchanged(const EntityPoolCut&)const{return pool;}
  uint32_t raw_seats(int)const{return capacity;}
  uint32_t max_seats(int)const{return capacity;}
  uint32_t seat_of(int v,int)const{return n::passenger_car==v?1:0;}
  void frame(){@FRAME@}
  int target(){
    @CALLBACK@
    return target_for();
  }
};
int main(){
 int failures=0,cases=0;
 auto check=[&](Fixture& f,int want,const char* label){++cases;int actual=f.target();if(actual!=want){++failures;std::printf("FAIL %s: %d != %d\n",label,actual,want);}};
 {Fixture f;check(f,20,"fresh exact remote");}
 {Fixture f;f.driver.goal.vehicle=42;f.avatars[1].car_serial=42;add_driver_seat_map(f.client.records[1],{1,42,3,0});check(f,0,"old A vs same model B");f.r.goal.vehicle=0;f.r.named_vehicle_seen=false;check(f,0,"legacy A vs B");}
 {Fixture f;f.r.goal.vehicle=0;check(f,0,"unknown serial");}
 {Fixture f;f.r.named_vehicle_seen=false;check(f,0,"legacy passenger");}
 {Fixture f;f.body=false;check(f,0,"lost ped birth/continuity");}
 {Fixture f;f.car=false;check(f,0,"lost car birth/continuity");}
 {Fixture f;f.capacity=2;check(f,0,"native capacity differs");}
 {Fixture f;f.client.records[1].seen=f.now-601ms;check(f,0,"stale driver metadata");}
 {Fixture f;add_driver_seat_map(f.client.records[1],{1,41,3,1});check(f,0,"advertised seat occupied");}
 {Fixture f;f.client.peers[2]=f.r;f.client.peers[2].id=4;check(f,0,"duplicate passenger claims");}
 {Fixture f;f.client.peers[2]=f.driver;check(f,0,"ambiguous donor");}
 {Fixture f;f.r.goal.owner=1;check(f,10,"fresh exact local");f.own.vehicle=42;f.seats.serial=42;check(f,0,"local changed serial");f.r.goal.vehicle=0;check(f,0,"local unknown serial");}
 {Fixture f;f.r.goal.owner=1;f.pool=false;check(f,0,"local changed pool");}
 {Fixture f;f.r.goal.owner=1;f.local=false;check(f,0,"local lost reciprocal driver");}
 auto mutation=[&](Fixture& f,int want_warp,int want_exit,const char* label){++cases;f.frame();if(n::warps!=want_warp||n::exits!=want_exit){++failures;std::printf("FAIL %s: warp %d exit %d\n",label,n::warps,n::exits);}};
 {Fixture f;mutation(f,1,0,"native mount exact identity");}
 {Fixture f;f.a.seat_hold.waiting=true;n::invalidate_on_hold=true;mutation(f,0,0,"lost lifetime during hold release");}
 {Fixture f;n::occupied=true;mutation(f,0,0,"native seat occupied");}
 {Fixture f;f.r.goal.vehicle=0;mutation(f,0,0,"unknown legacy no warp");}
 {Fixture f;n::passenger_car=10;f.r.goal.vehicle=0;mutation(f,0,0,"unknown legacy no exit");}
 std::printf("Windows exact target/frame: %d/%d passed\n",cases-failures,cases);return failures?1:0;
}
'''
with tempfile.TemporaryDirectory(prefix='ll-passenger-guard-') as d:
 d=pathlib.Path(d);cpp=d/'fixture.cpp';cpp.write_text(code.replace('@CALLBACK@',callback).replace('@FRAME@',frame),encoding='utf-8')
 if sys.platform=='win32':
  exe=d/'fixture.exe'
  subprocess.run(['cl','/nologo','/std:c++20','/EHsc','/DNOMINMAX','/DWIN32_LEAN_AND_MEAN','/permissive-','/I'+str(R/'game-adapters/liberty-pro-max'),'/Fe:'+str(exe),'/Fo:'+str(d/'fixture.obj'),str(cpp),'ws2_32.lib'],check=True,cwd=d)
 else:
  exe=d/'fixture'
  subprocess.run(['c++','-std=c++20','-I'+str(R/'game-adapters/liberty-pro-max'),str(cpp),'-o',str(exe)],check=True,cwd=d)
 raise SystemExit(subprocess.run([str(exe)],cwd=d).returncode)
