# SPDX-License-Identifier: GPL-3.0-only
"""Compile the generated Windows LAN driver/retirement path with scripted native outcomes."""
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
#include <cstdio>
using namespace llmp_native;
using namespace std::chrono_literals;
namespace logstub { void info(const char*){} }
namespace n {
using Ped=int; using Vehicle=int;
struct Vector3{ float x,y,z; };
int local=0,driver=0,warps=0,writes=0,deletes=0,detaches=0,inside=0,restores=0;
bool deny=false,loaded=true,passenger=false,stuck=false;
bool DoesCharExist(int p){return p==2;}
uint32_t GetCharModel(int){return 123;}
bool DoesVehicleExist(int c){return c==20;}
uint32_t GetCarModel(int){return car_hash(1);}
bool IsCharInAnyCar(int p){return p==1 ? local!=0 : p==2 && inside;}
int StoreCarCharIsInNoSave(int p){return p==1?local:inside;}
int GetDriverOfCar(int){return driver;}
uint32_t GetMaximumNumberOfPassengers(int){return 3;}
bool IsCarPassengerSeatFree(int,unsigned seat){return !passenger||seat!=1;}
Vector3 GetCarCoordinates(int){return {};}
void WarpCharFromCarToCoord(int p,Vector3){if(p==1){local=0;driver=0;return;}++detaches;if(!stuck){inside=0;if(driver==2)driver=0;}}
void DeleteCar(int& c){++deletes;c=0;}
void FreezeCarPosition(int,bool frozen){if(!frozen)++restores;}
void SetCarCollision(int,bool){}
void SetCarCanBeDamaged(int,bool){}
bool IsModelInCdimage(uint32_t){return true;}
std::vector<uint32_t> released;
void MarkModelAsNoLongerNeeded(uint32_t m){released.push_back(m);}
void RequestModel(uint32_t){}
bool HasModelLoaded(uint32_t){return loaded;}
void invoke(unsigned,int,float,float,float,int* out,bool){*out=20;}
void invoke(unsigned,int,float){}
void FreezeCharPosition(int,bool){}
void WarpCharIntoCar(int p,int c){++warps;if(!deny){driver=p;inside=c;}}
void SetCarCoordinatesNoOffset(int,Vector3){++writes;}
void SetCharCoordinatesNoOffset(int,Vector3){}
void SetCharHeading(int,float){}
void ClearCharTasks(int){}
}
int main(){
    int failures=0;
    auto check=[&](bool ok,const char* label){if(!ok){++failures;std::fprintf(stderr,"FAILED %s\n",label);}};
    const int me=1;const bool car_natives=true,cars_ready=true;
    auto now=Clock::now();
""" + block("  struct Avatar {", "  static MissionActorReplicas") + block(
        "  auto occupied_car=", "  if(!scan_parked)") + block(
        "  auto ours=[&](const Avatar", "  auto seat_of=") + block(
        "  auto release_car=", "  auto remove_blip=") + r"""
    (void)occupied_car;
    auto& a=avatars[0];a.ped=2;a.model=123;a.id=99;
    std::array<bool,12> car_requested{},car_needed{};
    Remote r{};r.goal={5,6,7,0,1,99,0};
    DriverSeatMap remote_seats{1,12,3,0};
    auto tick=[&]{for(int once=0;once<1;++once){
""" + block("    if(cars_ready&&driving(r.goal)){", "    if(!r.goal.car){").replace(
        "log::info(", "logstub::info(") + r"""
    }};
    n::deny=true;
    tick();
    check(n::warps==1 && n::writes==0,"failed driver warp cannot move empty car");
    now+=50ms;tick();
    check(n::warps==1,"bounded retry cadence");
    n::deny=false;now+=250ms;tick();
    check(n::driver==2 && n::warps==2 && n::writes==1,"recover missing driver without new replica");
    int prior=n::writes;
    n::driver=33;n::inside=0;now+=300ms;tick();
    check(n::writes==prior && n::driver==33,"never drive another occupant");
    release_car(a);
    check(!n::deletes,"never delete occupied foreign driver car");
    n::deletes=0;n::driver=0;n::inside=17;n::loaded=false;now+=300ms;tick();
    check(!n::inside && n::detaches==1,"detach previous passenger while driver model streams");
    n::loaded=true;now+=300ms;tick();
    check(n::driver==2 && a.car==20,"new driver after loading");
    n::passenger=true;
    release_car(a);
    check(!n::deletes && n::restores>0,"preserve occupied vehicle on disconnect");
    n::deletes=0;n::passenger=false;now+=300ms;tick();
    n::stuck=true;
    release_car(a);
    check(!n::deletes,"failed ejection cannot delete occupied vehicle");
    n::deletes=0;n::stuck=false;n::inside=0;n::driver=0;now+=300ms;tick();
    release_car(a);release_car(a);
    check(n::deletes==1 && !a.car && !a.car_serial,"empty cleanup exactly once");
    now+=300ms;tick();
    n::local=20;n::driver=me;n::inside=0;
    prior=n::writes;
    now+=300ms;tick();
    check(n::local==20 && n::driver==me && !a.car && n::writes==prior && n::deletes==1,
          "local takeover is not a passenger ejection");
    // A slow request must not pin unrelated models. Duplicated requests
    // remain live across peer-slot reorder and retire only once.
    std::array<uint32_t,3> pending_ped_models{};
    auto settle=[&](std::array<uint32_t,3> needed_ped_models){
""" + block("  for(auto it=pending_ped_models.begin()", "  if(!menu.active())ever_joined=false;") + r"""
    };
    settle({9,9,10});settle({10,9,0});
    check(n::released.empty(),"retain needed models across reorder");
    settle({10,0,0});
    check(n::released==std::vector<uint32_t>{9},"release last reference during other pending request");
    settle({});settle({});
    check(n::released==std::vector<uint32_t>{9,10},"release interrupted streaming on disconnect");
    return failures!=0;
}
"""
    with tempfile.TemporaryDirectory() as temp:
        cpp = Path(temp) / "generated.cpp"
        cpp.write_text(source, encoding="utf-8")
        exe = cpp.with_suffix(".exe")
        subprocess.run([os.getenv("CXX", "g++"), "-std=c++20", "-Wall", "-Wextra", "-Werror",
                        "-isystem", str(ROOT / "game-adapters/liberty-pro-max"), str(cpp), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
    print("Generated Windows LAN driver and retirement checks passed")


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve())
