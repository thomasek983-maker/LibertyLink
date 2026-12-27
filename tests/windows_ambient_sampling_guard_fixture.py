#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exercise actual generated Windows legacy sampling with fake native readbacks.
Never exercises real game calls, LLW2 publication, density or deletion.
"""
from pathlib import Path
import os,subprocess,sys,tempfile
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"tools"))
import patch_engine

def main(upstream):
    patch_engine.verify(upstream,"windows")
    frame,*_=patch_engine.transform(*((upstream/path).read_text(encoding="utf-8") for path in (
        "src/sync/remote_players.cpp","src/dllmain.cpp","src/net/protocol.h","src/sync/remote_players.h")))
    def part(a,b):
        i=frame.index(a);return frame[i:frame.index(b,i)]
    helper=part("struct WindowsAmbientOverlap","// Generation-keyed Community remote presentation.") if "struct WindowsAmbientOverlap" in frame else ""
    context=part("WindowsAmbientOverlap ambient_overlap;","const auto parked_story=client.story(now);") if helper else ""
    scan=part("if(ambient_scan_due(ambient_authorized,last_ambient_scan,now)){","std::vector<WorldEntity> outgoing=ambient_out;")
    scan=scan.replace("log::info(","fixture_log::info(")
    cpp=r'''
#include "llmp_native_net.h"
#include "llmp_traffic_passengers.h"
#include "llmp_zombie.h"
#include <cassert>
#include <cstdio>
#include <map>
using namespace llmp_native;
using namespace std::chrono_literals;
namespace fixture_log{template<class... Args>void info(const char*,Args...){}}
static int missing=0, pedQueries=0, carQueries=0;
struct Entity{uint32_t model=0;Pose p={};bool mission=false,human=false,dead=false,seated=false;unsigned reads=0;bool change=false;unsigned modelReads=0;bool changeModel=false;};
static std::map<int,Entity> peds,cars;
static std::vector<int> pedList,carList;static TrafficDrivers traffic_drivers;static TrafficPassengers traffic_passengers;static struct{bool natives(){return true;}uint64_t scope(uint32_t){return 0;}bool streaming(uint32_t){return false;}uint32_t model(uint32_t,uint32_t){return 0;}std::optional<uint32_t> occupant(uint32_t,uint8_t){return std::nullopt;}uint32_t make(uint32_t,uint8_t,uint32_t){assert(false);return 0;}EntityPoolLayout proof(uint32_t){return {};}void prepare(uint32_t){assert(false);}void drop(uint32_t){assert(false);}} traffic_passenger_ops;static struct{bool natives()const{return true;}uint64_t scope(uint32_t)const{return 0;}std::optional<uint32_t> driver(uint32_t)const{return std::nullopt;}bool streaming(uint32_t)const{return false;}uint32_t make(uint32_t,uint32_t)const{assert(false);return 0;}uint32_t model(uint32_t,uint32_t)const{return 0;}EntityPoolLayout proof(uint32_t)const{return {};}void prepare(uint32_t)const{assert(false);}void drop(uint32_t)const{assert(false);}} traffic_driver_ops;
namespace n {
using Ped=int;using Vehicle=int;struct Vector3{float x,y,z;};
bool handler(uint32_t h){return h!=uint32_t(missing);}
bool DoesCharExist(Ped p){return peds.count(p);}
bool IsCharDead(Ped p){return peds.at(p).dead;}
bool IsCharInAnyCar(Ped p){return peds.at(p).seated;}
Vehicle StoreCarCharIsInNoSave(Ped p){return peds.at(p).seated?2:0;}
bool DoesVehicleExist(Vehicle c){return cars.count(c);}
uint32_t GetCharModel(Ped p){auto& e=peds.at(p);if(++e.modelReads>1&&e.changeModel)return e.model+1;return e.model;}
uint32_t GetCarModel(Vehicle c){auto& e=cars.at(c);if(++e.modelReads>1&&e.changeModel)return e.model+1;return e.model;}
Vector3 GetCharCoordinates(Ped p){auto& e=peds.at(p);++e.reads;if(e.change&&e.reads>1)e.p.x=200;return {e.p.x,e.p.y,e.p.z};}
Vector3 GetCharVelocity(Ped){return {};}
float GetCharHeading(Ped p){return peds.at(p).p.h;}
Vector3 GetCarCoordinates(Vehicle c){auto& e=cars.at(c);++e.reads;if(e.change&&e.reads>1)e.p.x=200;return {e.p.x,e.p.y,e.p.z};}
float GetCarHeading(Vehicle c){return cars.at(c).p.h;}
bool IsCarPassengerSeatFree(Vehicle,unsigned){return true;}
template<class R>R invoke(uint32_t h,Ped p){
 if(h==0x05801768u)return R(peds.at(p).mission);
 if(h==0x37C85316u)return R(peds.at(p).human);
 if(h==0x7A422E14u)return R(cars.at(p).mission);
 if(h==0x2AAB340Au)return R(cars.at(p).dead);
 assert(false);return R{};
}
template<class R>R invoke(uint32_t h,float,float,float,float,bool,bool,Ped* out){
 assert(h==0x0F4B0239u);++pedQueries;*out=pedQueries<=int(pedList.size())?pedList[size_t(pedQueries-1)]:0;return R(*out!=0);
}
void invoke(uint32_t h,float,float,float,float,unsigned,bool,Vehicle* out){
 assert(h==0x0A7E36E5u);++carQueries;*out=carQueries<=int(carList.size())?carList[size_t(carQueries-1)]:0;
}
void invoke(uint32_t h,Ped p,float* x,float* y,float* z){
 auto w=h==0x2B5C06E6u?GetCharCoordinates(p):h==0x2D432EABu?GetCarCoordinates(p):GetCharVelocity(p);*x=w.x;*y=w.y;*z=w.z;
}
void invoke(uint32_t h,Ped p,float* out){*out=h==0x057A3AC7u?GetCharHeading(p):GetCarHeading(p);}
void invoke(uint32_t h,Vehicle,int* out){assert(h==0x22457083u);*out=0;}
}
''' + helper + r'''
struct FixtureClient{
 bool acknowledged=true;
 Client tracker;std::vector<WorldEntity> world_entities;std::array<Remote,3> peers{};
 uint64_t identity()const{return tracker.identity();}
 bool connected(Clock::time_point)const{return acknowledged;}
 HostStoryState story(Clock::time_point now)const{return {identity(),1,false,now};}
 const WorldEntity* world_entity(uint64_t id)const{for(const auto& e:world_entities)if(e.id==id)return &e;return nullptr;}
 void begin_world_scan(){tracker.begin_world_scan();}
 uint64_t track_local_entity(uint8_t kind,uint32_t handle){return tracker.track_local_entity(kind,handle);}
 void remember_local_entity(uint8_t kind,uint32_t h,const WorldEntity& e){tracker.remember_local_entity(kind,h,e);}
 void retire_local_entity(uint8_t kind,uint32_t h,std::vector<WorldEntity>& out){tracker.retire_local_entity(kind,h,out);}
 std::vector<WorldEntity> end_world_scan(){return tracker.end_world_scan();}
 bool parked_appearance_capable(Clock::time_point)const{return false;}
};
enum class MiniAccess { Ready, Indoor, Unavailable };
static MiniAccess fixture_access=MiniAccess::Ready;
MiniAccess LLMPMiniAccess(bool,n::Ped){return fixture_access;}
struct Menu{bool enabled=true;bool active()const{return enabled;}};
struct Objective{bool uses_ped(uint32_t h)const{return h==4;}bool uses_vehicle(uint32_t h)const{return h==14;}};
struct KnownPed{bool uses(uint32_t h)const{return h==5;}};
struct KnownCar{bool uses(uint32_t h)const{return h==15;}};
int main(){
 FixtureClient client;assert(client.tracker.open("127.0.0.1",37998));
 const int me=1,local_car=2;Pose own{0,0,3,0};auto now=Clock::now();Clock::time_point last_ambient_scan{};
 bool scan_peds=true,scan_parked=true,moving_traffic=false,ambient_authorized=true;
 std::vector<WorldEntity> ambient_out;
 Objective objective_visuals;KnownPed ambient_peds;KnownCar parked_visuals;
 struct Avatar{int ped,car;};std::array<Avatar,3> avatars{{{6,16},{0,0},{0,0}}};
 TrafficObservations traffic_observations;
 auto raw_seats=[](n::Vehicle){return 3u;};
 auto occupied_car=[](uint32_t){return false;};
 auto parked_appearance_read=[](uint32_t)->ParkedAppearanceRead{return {};};
 const auto model=model_hash("m_y_bronx_01"),carModel=model_hash("futo");
 peds={{1,{protagonist_avatar_model,own,false,true}},{2,{model,{2,0,3,0},true}},{3,{model,{3,0,3,0},false,true}},
       {4,{model,{4,0,3,0}}},{5,{model,{5,0,3,0}}},{6,{model,{6,0,3,0}}},{7,{model,{7,0,3,0},false,false,false,false,0,true}},
       {8,{model,{85,0,3,0}}},{9,{model,{9,0,3,0}}}};
 cars={{12,{carModel,{2,0,3,0},true}},{13,{carModel,{3,0,3,0},false,false,false,false,0,true}},
       {14,{carModel,{4,0,3,0}}},{15,{carModel,{5,0,3,0}}},{16,{carModel,{6,0,3,0}}},{17,{carModel,{85,0,3,0}}},{18,{carModel,{9,0,3,0}}}};
 pedList={1,2,3,4,5,6,7,8,9};carList={12,13,14,15,16,17,18};
 Remote peer{};peer.id=123456;peer.goal={10,0,3,0};peer.seen=now;client.peers[0]=peer;
 WorldEntity body{};body.id=body.owner=peer.id;body.kind=WorldPlayer;body.op=WorldSpawn;body.model=model;body.x=10;body.z=3;body.health=100;body.seen=now;
 client.world_entities={body};
''' + ('''
 Menu menu;bool parked_natives=true,full_replica=true,participation_ready=true;DriverSeatMap seats{};
 auto sample_context=[&](){
 ''' + context + r'''
  return std::make_pair(ambient_overlap,host_sample_ready);
 };
 auto [ambient_overlap,context_ok]=sample_context();assert(context_ok&&ambient_overlap.count==1);
 // Exercise the actual Windows frame context while the guest drives/boards.
 auto savedPeer=peer;auto savedBody=body;
 peer.goal.car=1;peer.goal.owner=peer.id;peer.goal.vehicle=17;peer.named_vehicle_seen=true;body.state=64;add_driver_seat_map(body,{1,17,3,0});client.peers[0]=peer;client.world_entities={body};assert(sample_context().second);
 client.peers[0].goal.vehicle=18;assert(!sample_context().second);client.peers[0]=peer;
 Remote passenger=peer;passenger.id+=1;passenger.goal.seat=2;WorldEntity passengerBody=body;passengerBody.id=passengerBody.owner=passenger.id;passengerBody.state=64;passengerBody.flags=0;passengerBody.target=0;client.peers[1]=passenger;client.world_entities={body,passengerBody};assert(sample_context().first.count==2);
 client.peers[1].goal.vehicle=18;assert(sample_context().first.count==1);
 auto savedOwn=own;own=peer.goal;own.owner=0;seats={1,17,3,0};passenger.goal.owner=client.identity();client.peers[0]=passenger;client.peers[1]={};client.world_entities={passengerBody};assert(sample_context().second);seats.serial=18;assert(!sample_context().second);seats={};own=savedOwn;
 client.peers[1]={};peer=savedPeer;body=savedBody;client.peers[0]=peer;client.world_entities={body};

 fixture_access=MiniAccess::Indoor;assert(!sample_context().second);fixture_access=MiniAccess::Ready;
 participation_ready=false;assert(!sample_context().second);participation_ready=true;
 scene_camera_observation().scripted("test",true);assert(!sample_context().second);scene_camera_observation().scripted("test",false);
 client.acknowledged=false;assert(!sample_context().second);client.acknowledged=true;
 menu.enabled=false;assert(!sample_context().second);menu.enabled=true;
''' if helper else "") + r'''
 auto tick=[&](){
 pedQueries=carQueries=0;
''' + scan + r'''
 };
 tick();
 unsigned pedCount=0,carCount=0;
 for(const auto& e:ambient_out){if(e.kind==WorldPed&&e.op!=WorldDespawn)++pedCount;if(e.kind==WorldVehicle&&e.op!=WorldDespawn)++carCount;}
 if(pedCount!=1||carCount!=1){std::fprintf(stderr,"FAILED protected/unverified/out-of-overlap candidates published: peds=%u cars=%u\n",pedCount,carCount);return 1;}
 assert(pedQueries<=9&&carQueries<=9);
 assert(std::count_if(ambient_out.begin(),ambient_out.end(),[](const WorldEntity& e){return e.x==9&&e.kind==WorldPed;})==1);
 assert(std::count_if(ambient_out.begin(),ambient_out.end(),[](const WorldEntity& e){return e.x==9&&e.kind==WorldVehicle;})==1);
''' + (r'''
 // Missing mission classification native must reject all candidate peds.
 auto known=[](uint32_t){return false;};missing=0x05801768u;
 assert(!windows_ambient_ped_candidate(9,me,true,known));missing=0x37C85316u;
 assert(!windows_ambient_ped_candidate(9,me,true,known));missing=0;
 assert(windows_ambient_ped_candidate(9,me,true,known));
 // Foreign/unknown participant metadata and loss of a fresh peer cannot
 // establish this limited overlap. Still never a complete enumeration.
 WindowsAmbientOverlap stale;auto delayed=peer;delayed.seen=now-1s;stale.consider(own,delayed,&body,now);assert(!stale.count);
 stale.consider(own,peer,nullptr,now);assert(!stale.count);
 auto unsafeBody=body;unsafeBody.state=world_participation_unavailable;stale.consider(own,peer,&unsafeBody,now);assert(!stale.count);
 assert(!ambient_overlap.covers(own,{85,0,3,0}));
 // Changed model on the second read is not a stable candidate.
 peds[40]={model,{10,0,3,0}};peds[40].changeModel=true;
 cars[41]={carModel,{10,0,3,0}};cars[41].changeModel=true;
 pedList={40};carList={41};now+=300ms;tick();
 assert(std::none_of(ambient_out.begin(),ambient_out.end(),[](const WorldEntity& e){return e.op==WorldSpawn&&e.x==10;}));
''' if helper else "") + r'''
 std::puts("Exact generated host samples exclude mission/human/known replicas, unknown class and discontinuous/out-of-overlap observations; not a full cut.");
}
'''
    with tempfile.TemporaryDirectory(dir=os.environ.get("TMPDIR")) as d:
        q=Path(d);p=q/"fixture.cpp";exe=q/"fixture";p.write_text(cpp)
        subprocess.run([os.environ.get("CXX","c++"),"-std=c++20","-Wall","-Wextra","-Werror","-isystem",str(ROOT/"game-adapters/liberty-pro-max"),str(p),"-o",str(exe)],check=True)
        subprocess.run([str(exe)],check=True)

if __name__=="__main__":main(Path(sys.argv[1]))
