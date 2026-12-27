#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Actual native driver-seat publisher and ambient traffic capture; no game/network."""
from pathlib import Path
import os, subprocess, tempfile
ROOT=Path(__file__).resolve().parents[1]
common=r'''
#include "llmp_local_driver.h"
#include <cassert>
#include <iostream>
using namespace llmp_native;
static uint32_t capacity=3,car_handle=20,actual_driver=1,actual_model=car_hash(1),local_ped=1,missing=0;
static uint32_t occupied=0,passenger=30,driver_car=20;
static bool occupant_human=false,occupant_model_matches=true;
static bool capacity_unknown=false,driver_unknown=false,alive=true,remote_owned=false,seat_change_driver=false;
static unsigned seat_reads=0,passenger_reads=0,retired=0;
static uint32_t change_after_position=0;
static bool has(uint32_t h){return h!=missing;}
static bool seat_available(unsigned seat){++seat_reads;bool free=(occupied&(1u<<seat))==0;if(seat_change_driver)actual_driver=99;return free;}
static Pose read_position(){if(change_after_position==1)capacity=8;else if(change_after_position==2)actual_driver=99;else if(change_after_position==3)occupied=2;else if(change_after_position==4)actual_model=car_hash(2);return {10,20,3,4};}
struct Avatar{uint64_t id=0;uint32_t car=0,ped=0,model=0;ReplicaRetireOnce car_retire,ped_retire;};
static std::array<Avatar,3> avatars{};
struct MockMenu{bool active()const{return true;}} menu;
struct FakeParked{bool uses(uint32_t)const{return remote_owned;}} parked_visuals;
struct ClientMock{std::array<Remote,3> peers{};uint64_t identity()const{return 101;}void retire_local_entity(uint8_t kind,uint32_t h,std::vector<WorldEntity>&){assert(kind==WorldVehicle&&h==20);++retired;}} client;
'''
mac=r'''
struct Ctx{};Ctx ctx;Ctx* g_c=&ctx;namespace natives{bool Find(Ctx&,uint32_t h){return has(h);}}
struct{uint32_t ped=1;}g;
constexpr uint32_t car_exists=0x67A42263,car_model=0x5FF84497,driver=0x22457083,exists=0x46531797,IS_CHAR_IN_ANY_CAR=0x71184DA3,GET_CAR_CHAR_IS_USING=0x21CC647F,get_model=0x0A3D60CE;
static uint32_t out[8];uint32_t Out(int i){return unsigned(i);}uint32_t OutVal(int i){return out[i];}void Wr32(uint32_t i,uint32_t v){out[i]=v;}
uint32_t CurrentCar(){return car_handle;}
uint32_t get_car_model(uint32_t h){assert(h==20);return actual_model;}
Pose car_position(uint32_t h){assert(h==20);return read_position();}
uint32_t N(uint32_t h,std::initializer_list<uint32_t> args){
 assert(has(h));auto a=std::vector<uint32_t>(args);
 switch(h){case driver:assert(a[0]==20);if(!driver_unknown)Wr32(a[1],actual_driver);break;
 case 0x554014F1u:assert(a[0]==20);if(!capacity_unknown)Wr32(a[1],capacity);break;
 case 0x5E756B51u:assert(a[0]==20&&occupied&(1u<<a[1]));++passenger_reads;Wr32(a[2],passenger);break;
 case GET_CAR_CHAR_IS_USING:Wr32(a[1],driver_car);break;
 case get_model:assert(a[0]==30);Wr32(a[1],occupant_model_matches?123:124);break;
 default:assert(false);}
 return 0;
}
bool B(uint32_t h,std::initializer_list<uint32_t> args){
 assert(has(h));auto a=std::vector<uint32_t>(args);
 switch(h){case exists:return a[0]==2||a[0]==1||a[0]==30;case car_exists:return alive&&a[0]==20;
 case IS_CHAR_IN_ANY_CAR:return driver_car!=0;case 0x1BDA0DA5u:return seat_available(a[1]);
 case 0x6A6B4F18u:case 0x05801768u:return false;case 0x37C85316u:return a[0]==local_ped||(a[0]==30&&occupant_human);default:assert(false);return false;}
}
'''
win=r'''
namespace n {
using Ped=int;using Vehicle=int;struct Vector3{float x,y,z;};
bool handler(uint32_t h){return has(h);}
bool DoesVehicleExist(Vehicle h){return alive&&h==20;}
bool DoesCharExist(Ped h){return h==1||h==2||h==30;}
uint32_t GetCharModel(Ped h){assert(h==30);return occupant_model_matches?123:124;}
bool IsCharDead(Ped){return false;}
bool IsCharInAnyCar(Ped){return driver_car!=0;}
Vehicle StoreCarCharIsInNoSave(Ped){return Vehicle(driver_car);}
uint32_t GetCarModel(Vehicle h){assert(h==20);return actual_model;}
bool IsCarPassengerSeatFree(Vehicle h,unsigned seat){assert(h==20);return seat_available(seat);}
Ped GetCharInCarPassengerSeat(Vehicle h,unsigned seat){assert(h==20&&occupied&(1u<<seat));++passenger_reads;return Ped(passenger);}
int GetDriverOfCar(Vehicle){return driver_unknown?-1:Ped(actual_driver);}
template<class T>T invoke(uint32_t hash,Ped p){assert(hash==0x05801768u||hash==0x37C85316u);return T(hash==0x37C85316u&&(p==Ped(local_ped)||(p==30&&occupant_human)));}
void invoke(uint32_t hash,Vehicle h,uint32_t* v){assert(hash==0x554014F1u&&h==20);if(!capacity_unknown)*v=capacity;}
void invoke(uint32_t hash,Vehicle h,Ped* v){assert(hash==0x22457083u&&h==20);if(!driver_unknown)*v=Ped(actual_driver);}
Vector3 GetCarCoordinates(Vehicle h){assert(h==20);auto p=read_position();return {p.x,p.y,p.z};}
float GetCarHeading(Vehicle){return 4;}
void invoke(uint32_t hash,Vehicle h,float* x,float* y,float* z){assert(h==20&&hash==0x2D432EABu);auto p=read_position();*x=p.x;*y=p.y;*z=p.z;}
void invoke(uint32_t hash,Vehicle h,float* heading){assert(h==20&&hash==0x46803CFAu);*heading=4;}
}
'''
for platform,path,decl in [('Mac','game-adapters/liberty-pro-max/llmp_native_frame.inc',mac),('Windows','game-client/native_crossplay.inc',win)]:
 frame=(ROOT/path).read_text()
 def part(a,b):
  i=frame.index(a);return frame[i:frame.index(b,i)]
 actual_raw=part('auto raw_seats=','auto seat_of=') if platform=='Mac' else part('auto raw_seats=','auto seat_of=')
 # Actual seat_of path rejects unknown/oversized capacity rather than inspect/clamp.
 actual_seat=part('auto seat_of=','auto ped_car=') if platform=='Mac' else part('auto seat_of=','if(cars_ready&&local_car){')
 actual_ped_car=part('auto ped_car=','auto exit_car=') if platform=='Mac' else ''
 actual_publish=part('auto driver_seat_source=', ('MacAmbientOverlap' if platform=='Mac' else 'WindowsAmbientOverlap')+' ambient_overlap;')
 actual_occupied=part('auto occupied_car=','if(!scan_parked)')
 actual_traffic=part('auto traffic_source=','scanned_cars.push_back(candidate);')
 actual_guard=part('struct WindowsAmbientOverlap','// Windows LAN host ambient observations') if platform=='Windows' else ''
 win_guard_context=r'''
 WindowsAmbientOverlap ambient_overlap;ambient_overlap.count=1;ambient_overlap.peers[0]=own;
 auto known_ped=[&](uint32_t h){return std::any_of(avatars.begin(),avatars.end(),[&](const auto& a){return uint32_t(a.ped)==h;});};
 auto known_car=[](uint32_t){return false;};assert(!windows_ambient_car_candidate(candidate,me,candidate,known_car));
 ''' if platform=='Windows' else 'AmbientOverlap ambient_overlap;ambient_overlap.count=1;ambient_overlap.peers[0]=own;'
 win_ops=r'''
 bool local_driver_natives=true;
 LocalDriverOps driver_ops{
   [](uint32_t p){return n::IsCharInAnyCar(n::Ped(p));},
   [](uint32_t){return uint32_t(car_handle);},
   [](uint32_t c){return n::DoesVehicleExist(n::Vehicle(c));},
   [](uint32_t){return remote_owned;},
   [](uint32_t c){return uint32_t(n::GetDriverOfCar(n::Vehicle(c)));},
   [](uint32_t c){return n::GetCarModel(n::Vehicle(c));},
   [](uint32_t){return Pose{10,20,3,4};}
 };
''' if platform=='Windows' else ''
 source=common+decl+actual_guard+r'''
int main(){
 bool cars_ready=true;[[maybe_unused]] const int me=1;
 const '''+('uint32_t' if platform=='Mac' else 'n::Vehicle')+r''' local_car=20;
 Pose own{10,20,3,4,1};DriverSeatPublisher driver_seats;const auto now=Clock::now();
'''+win_ops+actual_raw+actual_seat+actual_ped_car+actual_occupied+r'''
 auto publish=[&](){seat_reads=passenger_reads=0;
'''+actual_publish+r'''
 return seats;};
 auto first=publish();assert(first.serial&&first.count==3&&!first.blocked&&seat_reads==3);
 occupied=2;auto blocked=publish();assert(blocked.serial==first.serial&&blocked.blocked==2&&passenger_reads==1);
 avatars[0].id=22;avatars[0].ped=30;avatars[0].model=123;auto& peer=client.peers[0];peer.id=22;peer.goal={10,20,3,4,1,101,2};peer.seen=now;
 auto relayed=publish();assert(relayed.serial==first.serial&&!relayed.blocked&&passenger_reads==1);
 peer.seen=now-std::chrono::seconds(1);assert(publish().blocked==2);peer.seen=now;
 occupant_human=true;assert(publish().blocked==2);occupant_human=false;
 occupant_model_matches=false;assert(publish().blocked==2);occupant_model_matches=true;
 missing=0x37C85316u;assert(publish().blocked==2);missing=0;
 avatars[0]={};
 capacity_unknown=true;assert(!publish().serial&&!seat_reads&&!passenger_reads);
 seat_reads=0;assert(!seat_of(local_car,30)&&!seat_reads);capacity_unknown=false;
 capacity=9;assert(!publish().serial&&!seat_reads);assert(!seat_of(local_car,30)&&!seat_reads);
 capacity=3;auto again=publish();assert(again.serial&&again.serial!=first.serial);
 capacity=2;auto resized=publish();assert(resized.serial&&resized.serial!=again.serial&&resized.count==2);
 capacity=0;occupied=0;auto zero=publish();assert(zero.serial&&zero.count==0&&!seat_reads);
 capacity=3;driver_unknown=true;assert(!publish().serial&&!seat_reads);driver_unknown=false;
 actual_driver=99;assert(!publish().serial&&!seat_reads);actual_driver=1;
 missing=0x1BDA0DA5u;assert(!publish().serial&&!seat_reads);missing=0;
 remote_owned=true;assert(!publish().serial&&!seat_reads);remote_owned=false;
 actual_model=car_hash(2);assert(!publish().serial&&!seat_reads);actual_model=car_hash(1);
 seat_change_driver=true;assert(!publish().serial&&seat_reads==3);seat_change_driver=false;actual_driver=1;
 auto resumed=publish();assert(resumed.serial&&resumed.serial!=again.serial);
 // Ambient moving traffic may be advertised only after whole capacity and
 // exact real civilian driver's seat/vehicle are rechecked after capture.
 own.car=0;bool moving_traffic=true;const '''+('uint32_t' if platform=='Mac' else 'n::Vehicle')+r''' candidate=20;uint32_t model=actual_model;
'''+win_guard_context+r'''
 auto scan=[&](){unsigned accepted=0;seat_reads=0;std::vector<WorldEntity> found;
 for(int i=0;i<1;++i){
'''+actual_traffic+r'''
 ++accepted;
 }return accepted;};
 actual_driver=2;driver_car=20;capacity=3;occupied=0;
 assert(scan()==1&&seat_reads==6);
 capacity_unknown=true;assert(scan()==0&&!seat_reads);capacity_unknown=false;
 capacity=9;assert(scan()==0&&!seat_reads);capacity=3;
 occupied=4;assert(scan()==0&&seat_reads==3);occupied=0;
 driver_unknown=true;assert(scan()==0&&!seat_reads);driver_unknown=false;
 driver_car=21;assert(scan()==0&&!seat_reads);driver_car=20;
 actual_driver=1;assert(scan()==0&&!seat_reads);actual_driver=2;
 missing=0x1BDA0DA5u;assert(scan()==0&&!seat_reads);missing=0;
 avatars[1].ped=2;assert(scan()==0&&!seat_reads);avatars[1]={};
 for(uint32_t mode=1;mode<=4;++mode){
  capacity=3;occupied=0;actual_driver=2;actual_model=model;change_after_position=mode;
  const auto before=retired;assert(scan()==0&&retired==before+1);
 }
 change_after_position=0;capacity=0;occupied=0;actual_model=model;actual_driver=2;assert(scan()==1&&!seat_reads);
 moving_traffic=false;actual_driver=0;capacity=3;assert(scan()==1&&seat_reads==6);
 capacity_unknown=true;assert(scan()==0&&!seat_reads);capacity_unknown=false;
 std::cout<<"actual driver seat publication + ambient whole capacity and live driver capture PASS\n";
}
'''
 with tempfile.TemporaryDirectory(prefix='ll-vehicle-capture-',dir=os.environ.get('TMPDIR')) as tmp:
  d=Path(tmp);(d/'fixture.cpp').write_text(source);exe=d/'fixture'
  subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-Wall','-Wextra','-Werror','-isystem',str(ROOT/'game-adapters/liberty-pro-max'),str(d/'fixture.cpp'),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
 print(platform,'PASS')
