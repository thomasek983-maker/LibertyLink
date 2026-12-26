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
int remoteSeat=-1,passengerWarps=0,unsafePassengerWarps=0,unsafePedWrites=0,unsafePedDeletes=0,pedDeletes=0;
unsigned maxPassengers=3;
bool pedAlive=true,pedDeleteStuck=false,nativesReady=true,vehicleAlive=true,carDeleteStuck=false,carModelChanged=false;
bool deny=false,loaded=true,passenger=false,stuck=false,blockAfterDetach=false;
bool handler(unsigned){return nativesReady;}
bool DoesCharExist(int p){return p==2&&pedAlive;}
uint32_t GetCharModel(int){return 123;}
bool DoesVehicleExist(int c){return c==20&&vehicleAlive;}
uint32_t GetCarModel(int){return car_hash(carModelChanged?2:1);}
bool IsCharInAnyCar(int p){return p==1 ? local!=0 : p==2 && inside;}
int StoreCarCharIsInNoSave(int p){return p==1?local:inside;}
int GetDriverOfCar(int){return driver;}
uint32_t GetMaximumNumberOfPassengers(int){return maxPassengers;}
bool IsCarPassengerSeatFree(int c,unsigned seat){return (!passenger||seat!=1)&&!(inside==c&&driver!=2&&remoteSeat==int(seat));}
int GetCharInCarPassengerSeat(int c,unsigned seat){return inside==c&&driver!=2&&remoteSeat==int(seat)?2:passenger&&seat==1?33:0;}
Vector3 GetCarCoordinates(int){return {};}
void WarpCharFromCarToCoord(int p,Vector3){if(p==1){local=0;driver=0;return;}++detaches;if(!stuck){inside=0;remoteSeat=-1;if(driver==2)driver=0;if(blockAfterDetach)passenger=true;}}
void DeleteCar(int& c){++deletes;if(!carDeleteStuck)vehicleAlive=false;c=0;}
void DeleteChar(int& p){++pedDeletes;if(IsCharInAnyCar(p))++unsafePedDeletes;if(!pedDeleteStuck)pedAlive=false;p=0;}
void FreezeCarPosition(int,bool frozen){if(!frozen)++restores;}
void SetCarCollision(int,bool){}
void SetCarCanBeDamaged(int,bool){}
bool IsModelInCdimage(uint32_t){return true;}
std::vector<uint32_t> released;
void MarkModelAsNoLongerNeeded(uint32_t m){released.push_back(m);}
void RequestModel(uint32_t){}
bool HasModelLoaded(uint32_t){return loaded;}
void invoke(unsigned,int,float,float,float,int* out,bool){vehicleAlive=true;*out=20;}
void invoke(unsigned,int,float){}
void invoke(unsigned,int){}
void FreezeCharPosition(int,bool){}
void WarpCharIntoCar(int p,int c){++warps;if(!deny){driver=p;inside=c;remoteSeat=-1;}}
void WarpCharIntoCarAsPassenger(int p,int c,unsigned seat){++passengerWarps;if(IsCharInAnyCar(p))++unsafePassengerWarps;if(!deny){inside=c;remoteSeat=int(seat);}}
void SetCarCoordinatesNoOffset(int,Vector3){++writes;}
void SetCharCoordinatesNoOffset(int p,Vector3){if(IsCharInAnyCar(p))++unsafePedWrites;}
void SetCharHeading(int,float){}
void ClearCharTasks(int){}
}
int main(){
    int failures=0;
    auto check=[&](bool ok,const char* label){if(!ok){++failures;std::fprintf(stderr,"FAILED %s\n",label);}};
    const int me=1;const bool car_natives=true,cars_ready=true,blip_natives=true;
    auto now=Clock::now();
""" + block("  struct Avatar {", "  static MissionActorReplicas") + block(
        "  auto occupied_car=", "  if(!scan_parked)") + block(
        "  auto ours=[&](const Avatar", "  auto seat_of=") + block(
        "  auto release_car=", "  auto remove_blip=") + block(
        "  auto remove_blip=", "  std::array<uint32_t,3> needed_ped_models") + block(
        "  auto seat_of=", "  if(cars_ready&&local_car)") + r"""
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
    int initialDetaches=n::detaches;
    n::inside=20; // seat entry not yet confirmed as the owner driver
    now+=50ms;tick();
    check(n::warps==1&&n::detaches==initialDetaches,"bounded retry, no exit of pending driver entry");
    n::inside=0;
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
    // Real generated passenger path. A void warp is not a completed exit.
    struct ClientFixture { std::array<Remote,3> peers{}; uint64_t identity(){return 1;} } client;
    n::Vehicle local_car=20;Pose own{0,0,0,0,1,1,0};
    auto passenger_tick=[&]{
""" + block("  if(cars_ready){\n    for(size_t i=0;i<avatars.size();++i){", "    if(input::pressed(VK_F12") + r"""
    }
    };
    a={};a.id=99;a.ped=2;a.model=123;a.current={5,6,7,0};
    client.peers[0].id=99;client.peers[0].goal={5,6,7,0,1,1,1};
    n::driver=me;n::local=20;n::inside=17;n::stuck=true;n::remoteSeat=0;
    now+=300ms;passenger_tick();
    check(n::passengerWarps==0&&n::inside==17&&n::unsafePassengerWarps==0,"failed old seat exit cannot attach another passenger seat");
    n::inside=17;n::local=0;local_car=0;
    now+=300ms;passenger_tick();
    check(n::unsafePedWrites==0&&n::inside==17,"waiting passenger must not coordinate-write a still-seated ped");
    n::stuck=false;n::local=20;local_car=20;n::driver=me;
    now+=300ms;passenger_tick();
    check(n::passengerWarps==1&&n::inside==20&&n::remoteSeat==0&&!n::unsafePassengerWarps,
          "confirmed old seat exit allows one new passenger attachment");
    now+=50ms;passenger_tick();
    check(n::passengerWarps==1,"confirmed target seat is retained without another warp");
    client.peers[0].goal.seat=2; // target seat initially free, fills during detachment
    n::inside=17;n::remoteSeat=0;n::passenger=false;n::blockAfterDetach=true;
    now+=300ms;passenger_tick();
    check(n::passengerWarps==1&&n::passenger&&!n::inside&&!n::unsafePedWrites,
          "seat availability rechecked after successful exit");
    n::passenger=false;n::blockAfterDetach=false;client.peers[0].goal.seat=1;

    // The actual generated on-foot/safe representation path must also wait
    // before its coordinate write, not only the passenger loop.
    a={};a.id=99;a.ped=2;a.model=123;a.current={5,6,7,0};a.applied=now;
    Remote rFoot{};rFoot.goal={8,9,10,0};
    const bool safe_replica=true;
    auto foot_tick=[&]{const auto& r=rFoot;for(int once=0;once<1;++once){
""" + block("    float dt=std::chrono::duration<float>(now-a.applied).count();", "    if(r.goal.car&&!cars_ready){") + r"""
    }};
    n::inside=17;n::stuck=true;now+=300ms;foot_tick();
    check(!n::unsafePedWrites&&n::inside==17,"on-foot representation cannot coordinate-write old vehicle occupant");

    a={};a.id=99;a.ped=2;a.model=123;a.current={5,6,7,0};
    n::inside=17;n::stuck=true;n::pedAlive=true;
    now+=300ms;remove(a);
    check(n::unsafePedDeletes==0&&n::pedDeletes==0&&a.ped==2&&a.retiring,"peer departure must retain seated ped until exit readback");
    int exitCalls=n::detaches;
    now+=50ms;check(!remove(a)&&n::detaches==exitCalls&&n::pedDeletes==0,"retirement exit retry bounded");
    struct MenuFixture {bool active(){return false;}} menu;
    bool ever_joined=true;
    auto finish_frame=[&]{
""" + block("  // A menu leave may have interrupted", "\n}") + r"""
    };
    finish_frame();
    check(ever_joined,"menu leave retains outstanding retirement");
    n::stuck=false;now+=250ms;
    check(remove(a)&&n::pedDeletes==1&&n::unsafePedDeletes==0&&!a.ped,"retirement deletes only after positive detached readback");
    finish_frame();check(!ever_joined,"menu leave clears state only after cleanup");

    // A void delete can invalidate its argument before the handle is gone.
    // Keep the original record, never delete it twice or spawn a replacement.
    a={};a.id=99;a.ped=2;a.model=123;n::pedAlive=true;n::inside=0;n::pedDeleteStuck=true;
    now+=300ms;
    check(!remove(a)&&a.retire_delete_issued&&a.ped==2&&n::pedDeletes==2,"unconfirmed deletion keeps original handle");
    now+=300ms;check(!remove(a)&&n::pedDeletes==2,"unconfirmed deletion is never repeated");
    n::pedAlive=false;n::pedDeleteStuck=false;
    check(remove(a)&&!a.ped,"observed absence clears retired slot");

    // Pending entry may not yet appear in a seat query; do not independently
    // move, attach or delete the ped or its target car in that window.
    a={};a.id=99;a.ped=2;a.model=123;a.current={5,6,7,0};
    n::pedAlive=true;n::inside=0;n::local=20;local_car=20;n::driver=me;n::deny=true;
    int attachCalls=n::passengerWarps;
    now+=300ms;passenger_tick();
    check(n::passengerWarps==attachCalls+1&&!n::inside&&a.passenger_target==20,"pending passenger entry recorded");
    n::local=0;local_car=0;
    now+=50ms;passenger_tick();
    check(n::passengerWarps==attachCalls+1&&n::unsafePedWrites==0&&!a.seat_hold.waiting,"recent unconfirmed entry suppresses fallback move");
    check(!remove(a)&&n::pedDeletes==2,"leave cannot delete recent unconfirmed entry");
    // This fixture-only reset simulates the prior lifetime ended externally.
    a={};n::deny=false;n::inside=0;n::driver=0;
    a.id=99;a.ped=2;a.model=123;a.car=20;a.car_kind=1;
    auto& waiting=avatars[1];waiting.passenger_attempt=now;waiting.passenger_target=20;
    int carDeletes=n::deletes;
    check(!release_car(a)&&a.car==20&&n::deletes==carDeletes,"recent passenger entry pins target car teardown");
    now+=300ms;
    check(release_car(a)&&!a.car&&n::deletes==carDeletes+1,"empty vehicle retirement after pending window");
    waiting={};
    n::nativesReady=false;
    check(!remove(a)&&a.ped==2&&n::pedDeletes==2,"unavailable seat readback refuses deletion");
    n::nativesReady=true;
    check(remove(a)&&n::pedDeletes==3,"verified on-foot retirement recovers");
    n::inside=0;n::driver=0;n::maxPassengers=9;n::passenger=false;n::vehicleAlive=true;
    check(occupied_car(20),"unknown seats above wire limit cannot prove an empty car");
    n::maxPassengers=3;

    // Reproduce the void DeleteCar result that invalidates its out-argument
    // while the native object is still visible and its old script handle
    // continues to resolve. The same generated peer slot must not offer a
    // replacement vehicle or retry deletion in that interval.
    a={};a.id=99;a.ped=2;a.model=123;a.car=20;a.car_kind=1;a.car_serial=12;
    n::vehicleAlive=true;n::carDeleteStuck=true;n::local=0;n::driver=0;n::inside=0;
    carDeletes=n::deletes;now+=300ms;
    check(!release_car(a)&&a.car==20&&n::deletes==carDeletes+1,
          "uncertain car delete retains original handle");
    int usableFrames=0;
    auto can_process_avatar=[&]{for(int once=0;once<1;++once){
""" + block("    if(a.retiring&&!remove(a))continue;", "    const auto* meta=client.world_entity(r.id);") + r"""
      ++usableFrames;
    }};
    now+=300ms;can_process_avatar();
    check(usableFrames==0&&a.car==20&&n::deletes==carDeletes+1,
          "pending car retirement blocks replacement avatar frame and duplicate delete");
    check(a.car_retiring&&a.car_delete_issued&&a.car_serial==12,"pending serial and retirement intent preserved");
    // A changed pose cannot route the old avatar into a different passenger
    // seat while the previous driver car is still awaiting deletion.
    n::pedAlive=true;n::local=20;local_car=20;n::driver=me;n::inside=0;
    client.peers[0].id=99;client.peers[0].goal={5,6,7,0,1,1,1};
    int beforePassengerWarps=n::passengerWarps;
    passenger_tick();
    check(n::passengerWarps==beforePassengerWarps&&!a.passenger_target,"pending old car suppresses passenger attachment");
    n::local=0;local_car=0;
    // A same-model object resolving at the same handle is not evidence of
    // retirement. Keep it out of driver/seat operations.
    n::pedAlive=true;n::driver=2;n::inside=20;
    int beforeDetaches=n::detaches,beforeRestores=n::restores;
    check(!release_car(a)&&n::deletes==carDeletes+1&&n::detaches==beforeDetaches&&n::restores==beforeRestores&&
          !driver_attached(a),"uncertain car lifetime queried only, never drive or warp");
    check(!remote_on_foot(a,a.current)&&n::detaches==beforeDetaches,"pending car delete cannot detach its old ped");
    const auto beforePedDeletes=n::pedDeletes;
    check(!remove(a)&&a.retiring&&n::pedDeletes==beforePedDeletes,
          "peer departure waits for pending car deletion before ped deletion");
    ever_joined=true;finish_frame();check(ever_joined,"leave retains car deletion obligation");
    n::vehicleAlive=false;n::carDeleteStuck=false;n::driver=0;n::inside=0;
    check(release_car(a)&&!a.car&&!a.car_serial&&n::deletes==carDeletes+1,"observed car absence releases pending record");
    can_process_avatar();check(usableFrames==1&&n::pedDeletes==beforePedDeletes+1,
          "replacement allowed after observed car absence and ped retirement");
    // A reused handle with a different model is not our old car. Clear the
    // pending observation without another destructive native call.
    a={};a.id=99;a.ped=2;a.model=123;a.car=20;a.car_kind=1;
    n::pedAlive=true;n::vehicleAlive=true;n::carDeleteStuck=true;
    now+=300ms;carDeletes=n::deletes;
    check(!release_car(a)&&n::deletes==carDeletes+1,"second uncertain car retirement recorded");
    n::carModelChanged=true;
    check(release_car(a)&&!a.car&&n::deletes==carDeletes+1,"different model reuse clears without another delete");
    n::carModelChanged=false;n::carDeleteStuck=false;

    // A slow request must not pin unrelated models. Duplicated requests
    // remain live across peer-slot reorder and retire only once.
    std::array<uint32_t,3> pending_ped_models{};
    auto settle=[&](std::array<uint32_t,3> needed_ped_models){
""" + block("  for(auto it=pending_ped_models.begin()", "  if(!menu.active()") + r"""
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
