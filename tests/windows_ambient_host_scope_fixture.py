#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exercise actual generated Win32 ambient authority gates with real local ID tracker.
Only an unused loopback UDP socket and deterministic observations, no packets
sent, game process, population changes, density setters or native deletes.
"""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"tools"))
import patch_engine


def main(upstream):
    patch_engine.verify(upstream,"windows")
    frame,*_=patch_engine.transform(*((upstream/path).read_text(encoding="utf-8")
        for path in ("src/sync/remote_players.cpp","src/dllmain.cpp",
                     "src/net/protocol.h","src/sync/remote_players.h")))
    def part(a,b):
        i=frame.index(a);return frame[i:frame.index(b,i)]
    scope_policy=""
    if "struct WindowsAmbientHostScope {" in frame:
        scope_policy=part("struct WindowsAmbientHostScope {","// Generation-keyed Community remote presentation.")
    gate=part("const auto parked_story=client.story(now);","auto parked_appearance_read=")
    cpp=r'''
#include "llmp_native_net.h"
#include <cassert>
#include <cstdio>
using namespace llmp_native;
using namespace std::chrono_literals;
bool windows_ambient_car_readers_ready(){return true;}
bool windows_ambient_ped_readers_ready(){return true;}
namespace n{
using Vehicle=int;using Ped=int;
bool DoesVehicleExist(uint32_t){return false;}
bool handler(uint32_t){return true;}
template<class R=void,class... A>R invoke(uint32_t,A...){if constexpr(!std::is_void_v<R>)return R{};}
bool IsCarPassengerSeatFree(uint32_t,uint32_t){return false;}
}
''' + scope_policy + r'''
struct FakeClient{
 Client tracker;
 HostStoryState observed{};
 bool acknowledged=true,pending=false;
 uint64_t identity()const{return tracker.identity();}
 HostStoryState story(Clock::time_point)const{return observed;}
 bool connected(Clock::time_point)const{return acknowledged;}
 bool story_transition_pending()const{return pending;}
 void forget_local_entities(uint8_t kind){tracker.forget_local_entities(kind);}
};
struct FakeMenu{bool enabled=true;bool active()const{return enabled;}};
int main(){
 FakeClient client;FakeMenu menu;
 assert(client.tracker.open("127.0.0.1",37998));
 const auto me=client.identity();assert(me);
 bool parked_natives=true,full_replica=true,host_sample_ready=true;
 std::vector<WorldEntity> ambient_out;
 Clock::time_point last_ambient_scan{};
 TrafficObservations traffic_observations;
''' + (" WindowsAmbientHostScope ambient_host_scope;\n" if scope_policy else "") + r'''
 auto now=Clock::now();int failed=0;
 auto check=[&](bool ok,const char* why){if(!ok){++failed;std::fprintf(stderr,"FAILED %s\n",why);}};
 auto tick=[&](){
''' + (" WindowsAmbientHostScopeFrame ambient_host_frame{ambient_host_scope};\n" if scope_policy else "") + gate + r'''
 (void)occupied_car;return scan_peds&&scan_parked;
 };
 auto seed=[&](){
  const auto p=client.tracker.track_local_entity(WorldPed,10);
  const auto v=client.tracker.track_local_entity(WorldVehicle,10);
  assert(p&&v&&p!=v);
  WorldEntity ped{};ped.id=p;ped.owner=me;ped.kind=WorldPed;ped.op=WorldSpawn;ped.model=123;
  WorldEntity car{};car.id=v;car.owner=me;car.kind=WorldVehicle;car.op=WorldSpawn;car.model=model_hash("futo");
  client.tracker.remember_local_entity(WorldPed,10,ped);
  client.tracker.remember_local_entity(WorldVehicle,10,car);
  ambient_out={ped,car};last_ambient_scan=now;
  return std::array<uint64_t,2>{p,v};
 };
 client.observed={me,1,false,now};
 check(tick(),"fresh acknowledged host scope enables existing opt-ins");
 const auto old=seed();
 const auto object=client.tracker.track_local_entity(WorldObject,10);
 WorldEntity moving{};Pose position{1,2,3,0};
 check(!traffic_observations.observe(10,20,model_hash("futo"),position,now,moving),"first traffic observation only");
 now+=300ms;client.observed.seen=now;
 check(tick()&&ambient_out.size()==2&&last_ambient_scan!=Clock::time_point{},"same epoch heartbeat retains metadata");
 check(traffic_observations.observe(10,20,model_hash("futo"),{2,2,3,0},now,moving),"same epoch traffic history retained");
 now+=300ms;client.observed={me,3,false,now};
 check(tick(),"host permission remains true across skipped authority epoch");
 check(ambient_out.empty()&&last_ambient_scan==Clock::time_point{},"epoch jump invalidates outgoing cache and scan cadence");
 const auto fresh=seed();
 check(fresh[0]!=old[0]&&fresh[1]!=old[1]&&fresh[0]!=old[1]&&fresh[1]!=old[0]&&uint32_t(fresh[0])>uint32_t(old[0])&&uint32_t(fresh[1])>uint32_t(old[1]),"epoch jump reassigns monotonically fresh entity serials for same raw handles");
 check(client.tracker.track_local_entity(WorldObject,10)==object,"non-ambient metadata untouched");
 check(!traffic_observations.observe(10,20,model_hash("futo"),{3,2,3,0},now,moving),"old epoch traffic samples are not combined");
 now+=300ms;client.observed.seen=now;
 client.acknowledged=false;
 check(!tick()&&ambient_out.empty(),"unacknowledged connection cannot publish stale authority");
 client.acknowledged=true;now+=10ms;client.observed.seen=now;check(tick(),"new acknowledged scope permitted");auto reacquired=seed();
 check(reacquired!=fresh,"reacquired same epoch gets fresh serials");
 client.pending=true;now+=10ms;client.observed.seen=now;
 check(!tick()&&ambient_out.empty(),"pending story transition prevents ambient scan");
 client.pending=false;now+=10ms;client.observed.seen=now;check(tick(),"stable authority may scan");auto resumed=seed();
 check(resumed!=reacquired,"pending transition cannot preserve old IDs");
''' + (" { WindowsAmbientHostScopeFrame skipped{ambient_host_scope}; }\n" if scope_policy else "") + r'''
 // An unobserved frame (e.g. loading, invalid local player) must break
 // continuity even if the same epoch is reported when gameplay resumes.
 now+=10ms;client.observed.seen=now;check(tick()&&ambient_out.empty(),"unobserved frame resets ambient cache");
 auto afterSkip=seed();check(afterSkip!=resumed,"unobserved frame cannot preserve ID");
 now+=10ms;client.observed={me,0,false,now};check(!tick()&&ambient_out.empty(),"zero epoch authority unproven");
 client.observed={me,5,false,now-3s};check(!tick(),"expired host observation");
 client.observed={me,5,false,now+1ms};check(!tick(),"future host observation");
 client.observed={me,5,false,now};check(tick(),"fresh own-host observation");seed();
 client.observed={me+1,6,false,now};check(!tick()&&ambient_out.empty(),"foreign host never publishes local ambient");
 client.observed={me,7,true,now};check(!tick(),"active story host cannot publish ambient");
 client.observed={me,8,false,now};check(tick(),"last old transport scope");seed();
 client.tracker.disconnect();assert(client.tracker.open("127.0.0.1",37998));
 const auto newSelf=client.identity();assert(newSelf&&newSelf!=me);
 now+=10ms;client.observed={newSelf,1,false,now};
 check(tick()&&ambient_out.empty()&&last_ambient_scan==Clock::time_point{},"new host identity with permission still true clears old local output");
 menu.enabled=false;check(!tick(),"explicit leave never publishes ambient");
 return failed!=0;
}
'''
    with tempfile.TemporaryDirectory(dir=os.environ.get("TMPDIR")) as d:
        tmp=Path(d);source=tmp/"fixture.cpp";exe=tmp/"fixture";source.write_text(cpp,encoding="utf-8")
        subprocess.run([os.environ.get("CXX","c++"),"-std=c++20","-Wall","-Wextra","-Werror","-isystem",str(ROOT/"game-adapters/liberty-pro-max"),str(source),"-o",str(exe)],check=True)
        env={**os.environ,"LLMP_SYNC_AMBIENT_PEDS":"1"}
        subprocess.run([str(exe)],check=True,env=env)
    print("Generated Windows host ambient authority continuity, real fresh serials and no foreign/native mutations passed")


if __name__=="__main__":
    main(Path(sys.argv[1]))
