#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exercise actual Mac native ambient authority gates with real local ID tracker.
Only an unused loopback UDP socket and deterministic observations, no packets
sent, game process, population changes, density setters or native deletes.
"""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

ROOT=Path(__file__).resolve().parents[1]
def main():
    frame=(ROOT/"game-adapters/liberty-pro-max/llmp_native_frame.inc").read_text()
    def part(a,b):
        i=frame.index(a);return frame[i:frame.index(b,i)]
    scope_policy=""
    if "struct MacAmbientHostScope {" in frame:
        scope_policy=part("struct MacAmbientOverlap","void LLMPNativeFrame(")
    gate=part("const auto parked_story=client.story(now);","auto parked_appearance_read=")
    fallback=part("const bool ambient_authorized=","if(ambient_scan_due(")
    outgoing=part("std::vector<WorldEntity> outgoing;for(const auto& e:ambient_out)","client.send_world(outgoing,now);")
    cpp=r'''
#include "llmp_host_world.h"
#include <cassert>
#include <cstdio>
using namespace llmp_native;
using namespace std::chrono_literals;
static unsigned fake=0;static unsigned* g_c=&fake;
namespace natives{bool Find(unsigned&,uint32_t){return true;}}
constexpr uint32_t IS_CHAR_IN_ANY_CAR=0x71184DA3, car_exists=1,driver=2;
uint32_t Out(uint32_t x){return x;}uint32_t OutVal(uint32_t){return 0;}void Wr32(uint32_t,uint32_t){}
void N(uint32_t,std::initializer_list<uint32_t>){}bool B(uint32_t,std::initializer_list<uint32_t>){return false;}
uint32_t raw_seats(uint32_t){return 0;}bool seat_free(uint32_t,uint32_t){return true;}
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
 [[maybe_unused]] bool parked_natives=true,host_sample_ready=true,participation_ready=true,guest_cleanup_ready=true;[[maybe_unused]] unsigned guest_interior=0;HostWorldPublisher host_world;
 std::vector<WorldEntity> ambient_out;
 Clock::time_point last_ambient_scan{};
 TrafficObservations traffic_observations;
''' + (" MacAmbientHostScope ambient_host_scope;\n" if scope_policy else "") + r'''
 auto now=Clock::now();int failed=0;
 auto check=[&](bool ok,const char* why){if(!ok){++failed;std::fprintf(stderr,"FAILED %s\n",why);}};
 auto tick=[&](){
''' + (" MacAmbientHostScopeFrame ambient_host_frame{ambient_host_scope};\n" if scope_policy else "") + gate + r'''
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
''' + (" { MacAmbientHostScopeFrame skipped{ambient_host_scope}; }\n" if scope_policy else "") + r'''
 // An unobserved frame (e.g. loading, invalid local player) must break
 // continuity even if the same epoch is reported when gameplay resumes.
 now+=10ms;client.observed.seen=now;check(tick()&&ambient_out.empty(),"unobserved frame resets ambient cache");
 auto afterSkip=seed();check(afterSkip!=resumed,"unobserved frame cannot preserve ID");
 host_sample_ready=false;check(!tick()&&ambient_out.empty(),"no fresh overlap invalidates ambient metadata");host_sample_ready=true;
 now+=10ms;client.observed.seen=now;check(tick(),"overlap reacquired");auto overlapRestored=seed();check(overlapRestored!=afterSkip,"overlap discontinuity cannot reuse ids");
 guest_cleanup_ready=false;check(!tick()&&ambient_out.empty(),"unsafe local scene withdraws cache");guest_cleanup_ready=true;
 now+=10ms;client.observed.seen=now;check(tick(),"scene reacquired");seed();guest_interior=1;check(!tick()&&ambient_out.empty(),"interior does not publish exterior ambient");guest_interior=0;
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
 MacAmbientOverlap ambient_overlap;Pose own{100,100,5,0};Remote peer{};peer.id=newSelf+1;peer.goal={140,100,5,0};peer.seen=now;
 WorldEntity meta{};meta.id=meta.owner=peer.id;meta.kind=WorldPlayer;meta.op=WorldSpawn;meta.model=model_hash("m_y_multiplayer");meta.health=100;meta.x=140;meta.y=100;meta.z=5;meta.seen=now;
 ambient_overlap.consider(own,peer,&meta,now);check(ambient_overlap.count==1&&ambient_overlap.covers(own,{120,100,5,0})&&!ambient_overlap.covers(own,{60,100,5,0}),"overlap requires both nearby centres");
 // A current named guest driver is a valid sampled centre while driving;
 // a model-only, same-model old generation or stale car map is not.
 Remote driverPeer=peer;driverPeer.goal.car=1;driverPeer.goal.owner=peer.id;driverPeer.goal.vehicle=17;driverPeer.named_vehicle_seen=true;WorldEntity driverBody=meta;driverBody.state=64;add_driver_seat_map(driverBody,{1,17,3,0});
 Remote passenger=peer;passenger.id=peer.id+1;passenger.goal=driverPeer.goal;passenger.goal.seat=2;passenger.named_vehicle_seen=true;WorldEntity passengerBody=meta;passengerBody.id=passengerBody.owner=passenger.id;passengerBody.state=64;
 std::array<Remote,3> nearby{driverPeer,passenger,{}};auto metadata=[&](uint64_t id)->const WorldEntity*{return id==driverPeer.id?&driverBody:id==passenger.id?&passengerBody:nullptr;};
 auto overlap=[&](Pose host,const Remote& r,const WorldEntity* body,DriverSeatMap map=DriverSeatMap{}){MacAmbientOverlap o;o.consider(host,r,body,now,newSelf,map,nearby,metadata);return o.count!=0;};
 check(overlap(own,driverPeer,&driverBody),"fresh exact named in-car driver preserves overlap");check(overlap(own,passenger,&passengerBody),"fresh exact named passenger and donor preserves overlap");
 auto invalid=driverPeer;invalid.goal.vehicle=0;check(!overlap(own,invalid,&driverBody),"legacy or unnamed driver fails closed");invalid=driverPeer;invalid.goal.vehicle=18;check(!overlap(own,invalid,&driverBody),"same-model old seat-map generation rejected");
 invalid=passenger;invalid.goal.vehicle=18;check(!overlap(own,invalid,&passengerBody),"wrong passenger incarnation rejected");invalid=passenger;invalid.goal.x+=6;check(!overlap(own,invalid,&passengerBody),"misaligned passenger/driver pose rejected");
 auto altered=driverBody;altered.seen=now-601ms;check(!overlap(own,driverPeer,&altered),"stale driver metadata rejected");altered=driverBody;altered.state|=world_player_motion_stale;check(!overlap(own,driverPeer,&altered),"relay-marked stale motion rejected");altered=driverBody;altered.state|=128;check(!overlap(own,driverPeer,&altered),"dead driver rejected");altered=driverBody;altered.state&=~64;check(!overlap(own,driverPeer,&altered),"inconsistent foot body rejected");
 nearby[0].seen=now-601ms;check(!overlap(own,passenger,&passengerBody),"stale passenger donor rejected");nearby[0]=driverPeer;nearby[2]=passenger;nearby[2].id+=9;check(!overlap(own,passenger,&passengerBody),"duplicate fresh seat claim rejected");nearby[2]={};
 auto savedDriver=driverBody;driverBody.flags|=2;check(!overlap(own,passenger,&passengerBody),"blocked driver seat rejected");driverBody=savedDriver;
 Pose hostCar=driverPeer.goal;hostCar.owner=newSelf;Remote localPassenger=passenger;localPassenger.goal.owner=newSelf;check(overlap(hostCar,localPassenger,&passengerBody,{1,17,3,0}),"local current verified driver seat permits passenger overlap");check(!overlap(hostCar,localPassenger,&passengerBody),"missing local native seat proof rejected");check(!overlap(hostCar,localPassenger,&passengerBody,{1,18,3,0}),"wrong local generation rejected");hostCar.owner=0;check(overlap(hostCar,localPassenger,&passengerBody,{1,17,3,0}),"actual native local driver pose has owner unset before wire encoding");check(!overlap(hostCar,localPassenger,&passengerBody),"unset owner alone cannot prove a local donor");
 host_sample_ready=overlap(own,driverPeer,&driverBody);check(tick(),"Mac actual host scan remains authorized during proven driving");host_sample_ready=overlap(own,passenger,&passengerBody);check(tick(),"Mac actual host scan remains authorized during proven passenger ride");
 MacAmbientOverlap stale;peer.seen=now-601ms;stale.consider(own,peer,&meta,now);check(stale.count==0,"stale peer excluded");peer.seen=now;meta.state=world_player_motion_stale;stale.consider(own,peer,&meta,now);check(stale.count==0,"stale metadata excluded");meta.state=0;
 WorldEntity self{};self.model=123;WorldEntity e{};e.id=1;e.kind=WorldPed;e.op=WorldSpawn;e.x=120;e.y=100;e.z=5;WorldEntity far=e;far.id=2;far.x=60;WorldEntity gone=far;gone.id=3;gone.op=WorldDespawn;ambient_out={e,far,gone};
 auto publish=[&](){
''' + outgoing + r'''
 return outgoing;};const auto pub=publish();check(pub.size()==3&&pub[0].id==1&&pub[1].id==3&&pub[2].model==123,"only overlapping spawn, own player, and explicit tombstone sent");
 const auto oldPed=client.tracker.track_local_entity(WorldPed,10),oldCar=client.tracker.track_local_entity(WorldVehicle,10);bool scan_peds=true,scan_parked=true;unsigned host_world_scope=1;
''' + fallback + r'''
 check(ambient_out.empty()&&last_ambient_scan==Clock::time_point{}&&client.tracker.track_local_entity(WorldPed,10)!=oldPed&&client.tracker.track_local_entity(WorldVehicle,10)!=oldCar,"authoritative pool cut clears legacy ped/car IDs");
 menu.enabled=false;check(!tick(),"explicit leave never publishes ambient");
 return failed!=0;
}
'''
    with tempfile.TemporaryDirectory(dir=os.environ.get("TMPDIR")) as d:
        tmp=Path(d);source=tmp/"fixture.cpp";exe=tmp/"fixture";source.write_text(cpp,encoding="utf-8")
        subprocess.run([os.environ.get("CXX","c++"),"-std=c++20","-Wall","-Wextra","-Werror","-isystem",str(ROOT/"game-adapters/liberty-pro-max"),str(source),"-o",str(exe)],check=True)
        env={**os.environ,"LLMP_SYNC_AMBIENT_PEDS":"1"}
        subprocess.run([str(exe)],check=True,env=env)
    print("Mac host ambient authority continuity, real fresh serials and no foreign/native mutations passed")


if __name__=="__main__":
    main()
