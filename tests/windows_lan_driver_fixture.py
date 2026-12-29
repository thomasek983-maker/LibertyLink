#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Run the generated Windows LAN driver-mount and passenger-seat path against scripted natives.

Vehicle and ped retirement (stuck deletes, handle reuse, unknown occupancy) is
covered by replica_retirement_frame_fixture.py; this file covers mounting.
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import patch_engine


def main(repo):
    patch_engine.verify(repo, "windows")
    remote, *_ = patch_engine.transform(*((repo / path).read_text(encoding="utf-8")
        for path in ("src/sync/remote_players.cpp", "src/dllmain.cpp",
                     "src/net/protocol.h", "src/sync/remote_players.h")))
    remote = remote[remote.index("void llmp_native_tick() {"):]

    def block(start, end):
        first = remote.index(start)
        return remote[first:remote.index(end, first)]

    source = r"""
#include "llmp_native_net.h"
#include "llmp_host_car.h"
#include "llmp_host_world.h"
#include <cstdio>
using namespace llmp_native;
static bool upstream_players_enabled(){return false;}
using namespace std::chrono_literals;
namespace logstub { void info(const char*){} }
namespace n {
using Ped=int; using Vehicle=int;
struct Vector3{ float x,y,z; };
// Vehicles: 20 = scripted car (our replica or the local car), 17 = other car.
int localCar=0,pedCar=0,pedSeat=-1,driver=0,otherDriver=0,seatNpc=-1;
int driverWarps=0,passengerWarps=0,detaches=0,carWrites=0,pedWrites=0,unsafePedWrites=0,unsafeWarps=0,creates=0,deletes=0,pedDeletes=0,restores=0;
bool deny=false,loaded=true,stuck=false,vehicleAlive=true,pedAlive=true,carAllocated=false;
Pose createdPose{};
unsigned capacity=3;
int driverOf(int c){return c==20?driver:c==17?otherDriver:0;}
bool handler(unsigned){return true;}
bool DoesCharExist(int p){return p==1||(p==2&&pedAlive);}
uint32_t GetCharModel(int){return 123;}
bool DoesVehicleExist(int c){return (c==20&&vehicleAlive)||c==17;}
uint32_t GetCarModel(int){return car_hash(1);}
bool IsCharInAnyCar(int p){return p==1?localCar!=0:p==2&&pedCar!=0;}
int StoreCarCharIsInNoSave(int p){return p==1?localCar:pedCar;}
int GetDriverOfCar(int c){return driverOf(c);}
bool IsCarPassengerSeatFree(int c,unsigned s){return !(seatNpc==int(s)&&c==20)&&!(pedCar==c&&pedSeat==int(s));}
int GetCharInCarPassengerSeat(int c,unsigned s){return pedCar==c&&pedSeat==int(s)?2:c==20&&seatNpc==int(s)?33:0;}
void WarpCharFromCarToCoord(int p,Vector3){if(p!=2)return;++detaches;if(!stuck){if(driver==2)driver=0;pedCar=0;pedSeat=-1;}}
void WarpCharIntoCar(int p,int c){++driverWarps;if(IsCharInAnyCar(p)||driverOf(c))++unsafeWarps;if(!deny){driver=p;pedCar=c;pedSeat=-1;}}
void WarpCharIntoCarAsPassenger(int p,int c,unsigned s){++passengerWarps;if(IsCharInAnyCar(p)||!IsCarPassengerSeatFree(c,s))++unsafeWarps;if(!deny){pedCar=c;pedSeat=int(s);}}
void SetCarCoordinatesNoOffset(int,Vector3){++carWrites;}
void SetCharCoordinatesNoOffset(int p,Vector3){++pedWrites;if(IsCharInAnyCar(p))++unsafePedWrites;}
void FreezeCharPosition(int,bool){}
void FreezeCarPosition(int,bool frozen){if(!frozen)++restores;}
void SetCarCollision(int,bool){}
void SetCarCanBeDamaged(int,bool){}
bool IsModelInCdimage(uint32_t){return true;}
void RequestModel(uint32_t){}
bool HasModelLoaded(uint32_t){return loaded;}
void DeleteCar(int& c){++deletes;vehicleAlive=false;carAllocated=false;c=0;}
void DeleteChar(int& p){++pedDeletes;pedAlive=false;p=0;}
template<class T> T invoke(unsigned,int p){return T(p==1);}
void invoke(unsigned,uint32_t,float x,float y,float z,int* out,bool){++creates;vehicleAlive=true;carAllocated=true;createdPose={x,y,z,0};*out=20;}
void invoke(unsigned hash,int c,int* out){if(hash==0x22457083u)*out=driverOf(c);else if(hash==0x21CC647Fu)*out=StoreCarCharIsInNoSave(c);}
void invoke(unsigned hash,int,uint32_t* out){if(hash==0x554014F1u)*out=capacity;}
void invoke(unsigned,int,float){}
void invoke(unsigned,uint32_t){}
void invoke(unsigned,int*){}
}
int main(){
    int failures=0;
    auto check=[&](bool ok,const char* label){if(!ok){++failures;std::fprintf(stderr,"FAILED %s\n",label);}};
    const int me=1;const bool cars_ready=true,car_natives=true,blip_natives=true;
    auto now=Clock::time_point{}+100s;
    struct ClientFixture{std::array<Remote,3> peers{};uint64_t identity()const{return 7;}} client;
    n::Vehicle local_car=0;Pose own{};
    const auto guest_vehicle_cut=[](){
      EntityPoolCut c;c.failure=PoolFailure::None;c.pool=100;c.objects=200;c.flags=300;c.count=4;c.entry=256;c.handles={17};
      if(n::vehicleAlive&&n::carAllocated)c.handles.push_back(20);
      return c;
    };
    const auto guest_vehicle_unchanged=[&](const EntityPoolCut& old){
      const auto current=guest_vehicle_cut();return current.complete()&&EntityPoolReader::identity(old)==EntityPoolReader::identity(current)&&old.handles==current.handles;
    };
    const auto parked_vehicle_position=[](uint32_t h){return h==20?n::createdPose:Pose{};};
""" + block("  struct Avatar {", "  static MissionActorReplicas") + r"""
    AmbientVehicleVisuals parked_visuals;HostCarGrants host_car_grants;
    std::vector<uint32_t> car_needed;const auto need_car=[&](uint32_t h){car_needed.push_back(h);};const auto vehicle_here=[](uint32_t){return true;};
    DriverSeatMap remote_seats{};remote_seats.serial=12;remote_seats.kind=1;
""" + block("  auto ped_identity=", "  if(cars_ready&&local_car){") + block(
        "  auto occupied_car=", "  if(!scan_parked)") + block(
        "  auto release_car=", "  const auto appearance_scope=client.story(now);") + r"""
    auto& a=avatars[0];
    // The complete generated body of the driving branch for one peer slot.
    auto drive=[&]{auto& r=client.peers[0];const size_t i=0;(void)i;r.seen=now;for(int once=0;once<1;++once){
""" + block("    if(cars_ready&&driving(r.goal)&&fresh_remote_driver", "  if(peer_hud&&tag_native").rstrip()[:-1].replace(
        "log::info(", "logstub::info(") + r"""
    }};
    auto ride=[&]{client.peers[0].seen=now;client.peers[1].seen=now;
""" + block("  if(cars_ready){\n    for(size_t i=0;i<avatars.size();++i){\n      auto& a=avatars[i]", "    const bool ride_pressed=") + r"""
    }};
    auto reset=[&](Pose goal){
        for(auto& q:avatars)q={};
        seat_intents={};
        client.peers={};client.peers[0].id=99;client.peers[0].goal=goal;
        a.id=99;a.ped=2;a.model=123;a.current={5,6,7,0};
        n::localCar=n::pedCar=n::driver=n::otherDriver=0;n::pedSeat=n::seatNpc=-1;n::vehicleAlive=n::pedAlive=n::loaded=true;
        n::deny=n::stuck=n::carAllocated=false;n::createdPose={};n::capacity=3;local_car=0;own={};now+=10s;
    };
    const Pose driving_goal{5,6,7,0,1,99,0};

    // --- driver replica -----------------------------------------------------
    reset(driving_goal);n::loaded=false;drive();
    check(!a.car&&!n::creates&&car_needed.size()==1,"streaming model is retained and creates nothing");
    n::loaded=true;n::deny=true;now+=16ms;drive();
    check(a.car==20&&n::creates==1&&n::driverWarps==1&&!n::carWrites,"failed driver warp cannot move the empty car");
    check(a.car_birth.held()&&a.car_birth.member(99,20,car_hash(1),a.car_serial,guest_vehicle_cut(),now),"exact native-created car witnessed from before/after pool and pose");
    now+=50ms;drive();
    check(n::driverWarps==1&&!n::carWrites,"mount retry is bounded");
    n::deny=false;now+=300ms;drive();now+=16ms;drive();
    check(n::driver==2&&n::driverWarps==2&&n::creates==1&&n::carWrites==1,"missing driver recovers without a new vehicle, then follows");
    // Another occupant in the driver seat: relinquish, never evict or delete.
    const int moved=n::carWrites,removed=n::deletes;
    n::driver=33;n::pedCar=0;now+=600ms;drive();
    check(n::driver==33&&n::carWrites==moved&&n::deletes==removed&&!a.car,"foreign driver keeps the car; replica relinquished");
    // An old, untracked seat is never exited forcibly.
    reset(driving_goal);a.car=20;a.car_kind=1;a.car_serial=12;n::pedCar=17;n::pedSeat=0;int exits=n::detaches,warps=n::driverWarps;
    drive();check(n::detaches==exits&&n::driverWarps==warps,"ped in an untracked car is neither ejected nor warped");
    // Tracked passenger seat (another peer's proven replica): exit first, mount on a later frame.
    n::otherDriver=3;n::pedCar=20;n::pedSeat=1;now+=600ms;drive();
    check(n::detaches==exits+1&&n::driverWarps==warps,"tracked passenger exits before mounting");
    now+=16ms;drive();check(n::driverWarps==warps,"exit and mount are never issued together");
    now+=300ms;drive();check(n::driverWarps==warps+1&&n::driver==2,"driver mounted after observed exit");
    // A stale sender stops all vehicle work.
    const int writes=n::carWrites;client.peers[0].seen=now;now+=10s;
    {auto& r=client.peers[0];check(!fresh_remote_driver(r,a.id,1,now),"stale peer is not a driver");}
    check(n::carWrites==writes,"no write for a stale driver");

    // --- passenger seat in the local driver's car ----------------------------
    const Pose passenger_goal{5,6,7,0,1,7,1};
    auto reset_ride=[&]{reset(passenger_goal);local_car=20;n::localCar=20;n::driver=me;own={0,0,0,0,1,7,0};own.car=1;own.owner=client.identity();};
    reset_ride();int seated=n::passengerWarps;exits=n::detaches;ride();
    check(n::passengerWarps==seated+1&&n::pedCar==20&&n::pedSeat==0,"passenger enters the requested free seat");
    now+=50ms;ride();check(n::passengerWarps==seated+1,"confirmed seat is retained without another warp");
    reset_ride();n::seatNpc=0;seated=n::passengerWarps;ride();
    check(n::passengerWarps==seated&&!n::pedCar,"occupied seat is never taken");
    reset_ride();n::deny=true;seated=n::passengerWarps;ride();int moves=n::pedWrites;
    now+=50ms;ride();
    check(n::passengerWarps==seated+1&&n::pedWrites==moves,"unconfirmed entry suppresses retry and fallback move");
    check(!remove(a)&&!n::pedDeletes,"unconfirmed entry pins the ped");
    // Wrong seat of the tracked local car: exit, observe, then enter.
    reset_ride();n::pedCar=20;n::pedSeat=2;n::stuck=true;exits=n::detaches;seated=n::passengerWarps;ride();
    check(n::detaches==exits+1&&n::passengerWarps==seated,"old seat must be left first");
    now+=600ms;ride();check(n::passengerWarps==seated&&n::pedSeat==2,"failed exit cannot attach another seat");
    n::stuck=false;now+=600ms;ride();check(n::passengerWarps==seated&&!n::pedCar,"exit and entry are separate frames");
    n::seatNpc=0;now+=600ms;ride();check(n::passengerWarps==seated,"seat availability rechecked after the exit");
    n::seatNpc=-1;now+=600ms;ride();check(n::passengerWarps==seated+1&&n::pedSeat==0,"one entry after confirmed exit");
    // Unknown previous car: left alone, no coordinate write into a seated ped.
    reset_ride();n::pedCar=17;n::pedSeat=0;exits=n::detaches;moves=n::pedWrites;ride();
    check(n::detaches==exits&&n::pedWrites==moves,"unknown car occupant untouched");
    // The local player is no longer driving: hold the ped, attach nothing.
    reset_ride();n::driver=0;seated=n::passengerWarps;ride();
    check(n::passengerWarps==seated&&a.seat_hold.waiting,"no seat without a proven driver");
    // Capacity that cannot be read bounds every seat.
    reset_ride();n::capacity=9;seated=n::passengerWarps;ride();
    check(n::passengerWarps==seated,"unknown capacity offers no seat");
    check(occupied_car(20),"unknown capacity cannot prove an empty car");

    // A native returning an already allocated raw handle cannot establish birth.
    reset(driving_goal);n::carAllocated=true;n::deny=true;drive();
    check(a.car==20&&!a.car_birth.held(),"preexisting pool handle never earns an allocation birth witness");
    check(!n::unsafePedWrites,"never coordinate-write a seated ped");
    check(!n::unsafeWarps,"never warp a seated ped or into an occupied seat");
    return failures!=0;
}
"""
    with tempfile.TemporaryDirectory() as temp:
        cpp = Path(temp) / "generated.cpp"
        cpp.write_text(source, encoding="utf-8")
        exe = cpp.with_suffix(".exe")
        subprocess.run([os.getenv("CXX", "g++"), "-std=c++20", "-Wall", "-Wextra", "-Werror", "-Wno-unused-but-set-variable", "-Wno-unused-variable",
                        "-isystem", str(ROOT / "game-adapters/liberty-pro-max"), str(cpp), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
    print("Generated Windows LAN driver and passenger seat checks passed")


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve())
