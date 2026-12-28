#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Actual parked host/guest native frame slices, deterministic readbacks only."""
from pathlib import Path
import os,subprocess,tempfile
ROOT=Path(__file__).resolve().parents[1]
common=r'''
#include "llmp_native_net.h"
#include "llmp_traffic_passengers.h"
#include "llmp_host_car.h"
#include <cassert>
#include <iostream>
#include <map>
using namespace llmp_native;
using namespace std::chrono;
struct Car{uint32_t model=car_hash(1);Pose pose{10,20,3,4};uint32_t primary=1,secondary=2,driver=0,capacity=3;float dirt=0;bool occupied=false,unknown=false;};
static std::map<uint32_t,Car> cars;
static uint32_t pool_identity=0x10000;static bool pool_unknown=false;
static EntityPoolCut guest_vehicle_cut(){EntityPoolCut c{};if(pool_unknown)return c;c.failure=PoolFailure::None;c.pool=pool_identity;c.objects=0x20000;c.flags=0x30000;c.count=100;c.entry=256;for(auto& it:cars)c.handles.push_back(it.first);c.used=uint32_t(c.handles.size());return c;}
static bool guest_vehicle_unchanged(const EntityPoolCut& old){const auto cur=guest_vehicle_cut();return old.complete()&&cur.complete()&&EntityPoolReader::identity(old)==EntityPoolReader::identity(cur)&&old.handles==cur.handles;}

static uint32_t missing=0,actual_local=0,returned=50,mission_handle=0;
static bool unknown_position=false,unknown_colour=false,occupy_on_dirt_read=false,paint_fails=false,setter_disappears=false;
static unsigned creates=0,configures=0,moves=0,paints=0,dirts=0,deletes=0;
static bool has(uint32_t h){return h!=missing;}
static bool exists_car(uint32_t h){return cars.count(h);}
static uint32_t model_of(uint32_t h){return cars.at(h).model;}
static uint32_t raw_seats(uint32_t h){return cars.at(h).unknown?0xffffffffu:cars.at(h).capacity;}
static bool seat_free(uint32_t h,uint32_t seat){return !cars.at(h).occupied||seat!=0;}
static bool occupied_car(uint32_t h){return !exists_car(h)||cars.at(h).unknown||cars.at(h).driver||cars.at(h).occupied||cars.at(h).capacity>8;}
static uint32_t spawn(uint32_t model,Pose pos){++creates;if(returned&&!exists_car(returned)){Car c;c.model=model;c.pose=pos;cars[returned]=c;}return returned;}
static void paint(uint32_t h,uint32_t p,uint32_t s){assert(h==50||h==51);++paints;if(!paint_fails){cars.at(h).primary=p;cars.at(h).secondary=s;}}
static void dirt(uint32_t h,float d){assert(h==50||h==51);++dirts;cars.at(h).dirt=d;}
struct ClientMock{bool cap=true;std::vector<WorldEntity> world_entities;uint64_t identity()const{return 2;}std::optional<HostSeat> host_seat(uint64_t,uint8_t,Clock::time_point)const{assert(false);return std::nullopt;}std::optional<HostSeat> host_passenger(uint64_t,uint8_t,Clock::time_point)const{assert(false);return std::nullopt;}bool parked_appearance_capable(Clock::time_point)const{return cap;}} client;
struct Avatar{uint32_t car=0;};static std::array<Avatar,3> avatars{};
struct Objective{bool uses_vehicle(uint32_t h)const{return h!=0&&h==mission_handle;}} objective_visuals;
'''
mac=r'''
struct Ctx{};Ctx ctx;Ctx* g_c=&ctx;namespace natives{bool Find(Ctx&,uint32_t h){return has(h);}}
constexpr uint32_t car_exists=0x67A42263,car_model=0x5FF84497,driver=0x22457083,car_coords=0x2D432EAB,car_heading=0x46803CFA,car_move=0x12D64378,car_freeze=0x295C4C52,car_collision=0x6A9033B3,delete_car=0x7F71342D;
enum:uint32_t {IS_CHAR_IN_ANY_CAR=0x71184DA3,GET_CAR_CHAR_IS_USING=0x21CC647F,SET_CAR_CAN_BE_DAMAGED=0x394E733E,CREATE_CAR=0x2F1D6843,SET_CAR_HEADING=0x75E40528,IS_MODEL_IN_CDIMAGE=0x771C2838,REQUEST_MODEL=0x502B5185,HAS_MODEL_LOADED=0x4E61480A,MARK_MODEL_AS_NO_LONGER_NEEDED=0x00FA0E33};
static uint32_t out[8];uint32_t Out(int i){return unsigned(i);}uint32_t OutVal(int i){return out[i];}void Wr32(uint32_t i,uint32_t v){out[i]=v;}
uint32_t Bits(float f){return fbits(f);}float Float(uint32_t f){return unbits(f);}
uint32_t CurrentCar(){return actual_local;}uint32_t get_car_model(uint32_t h){return model_of(h);}
bool B(uint32_t h,std::initializer_list<uint32_t> v){
 auto a=std::vector<uint32_t>(v);assert(has(h));
 if(h==car_exists)return exists_car(a[0]);
 if(h==IS_MODEL_IN_CDIMAGE||h==HAS_MODEL_LOADED)return true;
 assert(false);return false;
}
uint32_t N(uint32_t h,std::initializer_list<uint32_t> v){
 assert(has(h));auto a=std::vector<uint32_t>(v);
 switch(h){
 case REQUEST_MODEL:case MARK_MODEL_AS_NO_LONGER_NEEDED:break;
 case CREATE_CAR:assert(!a[5]);Wr32(a[4],spawn(a[0],{Float(a[1]),Float(a[2]),Float(a[3]),4}));break;
 case driver:if(!cars.at(a[0]).unknown)Wr32(a[1],cars.at(a[0]).driver);break;
 case car_coords:if(!unknown_position){auto p=cars.at(a[0]).pose;Wr32(a[1],Bits(p.x));Wr32(a[2],Bits(p.y));Wr32(a[3],Bits(p.z));}break;
 case car_heading:if(!unknown_position)Wr32(a[1],Bits(cars.at(a[0]).pose.h));break;
 case 0x6CAC3D62u:if(!unknown_colour){Wr32(a[1],cars.at(a[0]).primary);Wr32(a[2],cars.at(a[0]).secondary);}break;
 case 0x571152F5u:Wr32(a[1],Bits(cars.at(a[0]).dirt));if(occupy_on_dirt_read)cars.at(a[0]).driver=1;if(setter_disappears)missing=0x06441EAFu;break;
 case 0x06441EAFu:paint(a[0],a[1],a[2]);break;case 0x02A57428u:dirt(a[0],Float(a[1]));break;
 case car_freeze:case car_collision:case SET_CAR_CAN_BE_DAMAGED:assert(a[0]==50||a[0]==51);++configures;break;
 case car_move:assert(a[0]==50||a[0]==51);++moves;cars.at(a[0]).pose={Float(a[1]),Float(a[2]),Float(a[3]),cars.at(a[0]).pose.h};break;
 case SET_CAR_HEADING:assert(a[0]==50||a[0]==51);cars.at(a[0]).pose.h=Float(a[1]);break;
 case delete_car:assert(OutVal(a[0])==50);++deletes;cars.erase(50);break;
 case 0x0A7E36E5u:Wr32(a[6],0);break;
 default:assert(false);
 }
 return 0;
}
'''
win=r'''
namespace n {
using Ped=int;using Vehicle=int;struct Vector3{float x,y,z;};
bool handler(uint32_t h){return has(h);}bool DoesVehicleExist(Vehicle h){return exists_car(uint32_t(h));}uint32_t GetCarModel(Vehicle h){return model_of(uint32_t(h));}
bool IsCarPassengerSeatFree(Vehicle h,unsigned s){return seat_free(uint32_t(h),s);}
bool IsCharInAnyCar(Ped){return actual_local!=0;}Vehicle StoreCarCharIsInNoSave(Ped){return Vehicle(actual_local);}
bool IsModelInCdimage(uint32_t){return true;}bool HasModelLoaded(uint32_t){return true;}void RequestModel(uint32_t){}void MarkModelAsNoLongerNeeded(uint32_t){}
void GetCarColours(Vehicle h,int32_t& p,int32_t& s){if(!unknown_colour){p=int32_t(cars.at(uint32_t(h)).primary);s=int32_t(cars.at(uint32_t(h)).secondary);}}
void ChangeCarColour(Vehicle h,int p,int s){paint(uint32_t(h),uint32_t(p),uint32_t(s));}
void FreezeCarPosition(Vehicle h,bool){assert(h==50||h==51);++configures;}void SetCarCollision(Vehicle h,bool){assert(h==50||h==51);++configures;}void SetCarCanBeDamaged(Vehicle h,bool){assert(h==50||h==51);++configures;}
void SetCarCoordinatesNoOffset(Vehicle h,Vector3 p){assert(h==50||h==51);++moves;auto& c=cars.at(uint32_t(h));c.pose={p.x,p.y,p.z,c.pose.h};}
void DeleteCar(Vehicle& h){assert(h==50||h==51);++deletes;cars.erase(50);h=0;}
void invoke(uint32_t hash,Vehicle h,Ped* out){assert(hash==0x22457083u);if(!cars.at(uint32_t(h)).unknown)*out=Ped(cars.at(uint32_t(h)).driver);}
void invoke(uint32_t hash,Vehicle h,float* out){assert(has(hash));auto& c=cars.at(uint32_t(h));if(hash==0x46803CFAu){if(!unknown_position)*out=c.pose.h;}else if(hash==0x571152F5u){*out=c.dirt;if(occupy_on_dirt_read)c.driver=1;if(setter_disappears)missing=0x06441EAFu;}else assert(false);}
void invoke(uint32_t hash,Vehicle h,float* x,float* y,float* z){assert(hash==0x2D432EABu);if(!unknown_position){auto p=cars.at(uint32_t(h)).pose;*x=p.x;*y=p.y;*z=p.z;}}
void invoke(uint32_t hash,Vehicle h,float value){if(hash==0x02A57428u)dirt(uint32_t(h),value);else if(hash==0x75E40528u){assert(h==50||h==51);cars.at(uint32_t(h)).pose.h=value;}else assert(false);}
void invoke(uint32_t,Vehicle,unsigned){assert(false);}void invoke(uint32_t,Vehicle*){assert(false);}void invoke(uint32_t,int,Vehicle,unsigned){assert(false);}
void ClearCharTasks(int){assert(false);}bool DoesCharExist(int){assert(false);return false;}void DeleteChar(int&){assert(false);}void SetBlockingOfNonTemporaryEvents(int,bool){assert(false);}void SetCharInvincible(int,bool){assert(false);}
void invoke(uint32_t hash,uint32_t model,float x,float y,float z,Vehicle* h,bool network){assert(hash==0x2F1D6843u&&!network);*h=Vehicle(spawn(model,{x,y,z,4}));}
void invoke(uint32_t hash,float,float,float,float,unsigned,bool,Vehicle* v){assert(hash==0x0A7E36E5u);*v=0;}
}
'''
for platform,path,decl in [('Mac','game-adapters/liberty-pro-max/llmp_native_frame.inc',mac),('Windows','game-client/native_crossplay.inc',win)]:
 frame=(ROOT/path).read_text()
 def part(a,b):
  i=frame.index(a);part=frame[i:frame.index(b,i)]
  # Traffic seats are mocked here; traffic_seat_reciprocal_frame_fixture.py
  # tests their reader. Drop exactly that one lambda.
  j=part.find('const auto traffic_seat_read=')
  if j>=0:
   k=part.index('->std::optional<uint32_t>{',j);k=part.index('{',k)+1;depth=1
   while depth:depth+={'{':1,'}':-1}.get(part[k],0);k+=1
   assert part[k]==';';part=part[:j]+part[k+1:]
  return part
 actual_read=part('auto parked_appearance_read=','if(menu.active()&&client.waypoint_due')
 # Extract exactly the optional appearance block. Windows now follows it
 # with a separate ambient sample revalidation/retirement guard (covered by
 # windows_ambient_sampling_guard_fixture and vehicle_capture_frame_fixture).
 # Do not accidentally splice that enclosing loop's continues into this lambda.
 host_start='if(!is_moving&&civilian_traffic_model(model)&&client.parked_appearance_capable(now)'
 first=frame.index(host_start);opening=frame.index('{',first);depth=1;end=opening+1
 while depth:
  depth+=(frame[end]=='{')-(frame[end]=='}');end+=1
 actual_host=frame[first:end]
 # LLV3 return-specific readiness and mutation callbacks have their own tests.
 # This existing appearance fixture keeps the real idle GuestCarTake state
 # and real allocation/movement callbacks, without faking a live return.
 actual_guest=part('auto parked_vehicle_position=','struct {std::function<bool()> natives;')+part('auto parked_vehicle_occupancy=','const auto car_return_ready=')+'GuestCarTake guest_car;auto& guest_car_v3=guest_car_native;\n'+part('if(car_natives)parked_visuals.tick','// Both features that touch')
 source=common+decl+r'''
int main(){
 setenv("LLMP_SYNC_AMBIENT_VEHICLES","1",1); // only this fake native fixture
 // Hand-over (LLV1) is off here; relay_host_car_handover_integration covers it.
 [[maybe_unused]]struct{uint32_t ped=1;}g;
 AmbientVehicleVisuals parked_visuals;AmbientVehicleAllocations guest_vehicle_allocations;TrafficDrivers traffic_drivers;TrafficPassengers traffic_passengers;struct{bool natives(){return true;}uint64_t scope(uint32_t){return 0;}bool streaming(uint32_t){return false;}uint32_t model(uint32_t,uint32_t){return 0;}std::optional<uint32_t> occupant(uint32_t,uint8_t){return std::nullopt;}uint32_t make(uint32_t,uint8_t,uint32_t){assert(false);return 0;}EntityPoolLayout proof(uint32_t){return {};}void prepare(uint32_t){assert(false);}void drop(uint32_t){assert(false);}} traffic_passenger_ops;struct{bool natives()const{return true;}uint64_t scope(uint32_t)const{return 0;}std::optional<uint32_t> driver(uint32_t)const{return std::nullopt;}bool streaming(uint32_t)const{return false;}uint32_t make(uint32_t,uint32_t)const{assert(false);return 0;}uint32_t model(uint32_t,uint32_t)const{return 0;}EntityPoolLayout proof(uint32_t)const{return {};}void prepare(uint32_t)const{assert(false);}void drop(uint32_t)const{assert(false);}} traffic_driver_ops;[[maybe_unused]] const uint32_t block=0,SET_CHAR_INVINCIBLE=0;[[maybe_unused]] const auto avatar_erase=[](uint32_t){assert(false);};const auto vehicle_here=[](uint32_t){return true;};bool car_natives=true,connected=true,parked_allowed=true;
 HostStoryState parked_story{1,1,false,Clock::now()};
 const auto start=Clock::time_point{}+seconds(10);
 const '''+('uint32_t' if platform=='Mac' else 'n::Vehicle')+r''' local_car=0;
 [[maybe_unused]]const int me=1;
'''+actual_read+r'''
 auto source_sample=[&](auto now){WorldEntity e{};e.id=91;e.owner=1;e.kind=WorldVehicle;e.op=WorldSpawn;e.model=car_hash(1);e.x=10;e.y=20;e.z=3;e.heading=4;
 const bool is_moving=false;const '''+('uint32_t' if platform=='Mac' else 'n::Vehicle')+r''' candidate=20;const auto model=e.model;
'''+actual_host+r'''
 return e;};
 cars[20]=Car{};cars[20].primary=7;cars[20].secondary=81;cars[20].dirt=9.6f;
 auto e=source_sample(start);assert(e.state==world_parked_appearance_source&&e.seen==start);
 client.cap=false;assert(!source_sample(start).state);client.cap=true;
 missing=0x6CAC3D62u;assert(!source_sample(start).state);missing=0;
 unknown_colour=true;assert(!source_sample(start).state);unknown_colour=false;
 occupy_on_dirt_read=true;assert(!source_sample(start).state);occupy_on_dirt_read=false;cars[20].driver=0;
 e.state=world_parked_appearance_relay; // exact new-relay-stamped output; old-relay gate below
 auto tick=[&](WorldEntity sample,unsigned ms){auto now=start+milliseconds(ms);client.world_entities={sample};guest_vehicle_allocations.prune(guest_vehicle_cut());
 AmbientVehicleSource source{2,3,parked_story.id,parked_story.epoch,{},{}};source.members=std::vector<uint64_t>{sample.id};source.current={sample.id};parked_visuals.vehicle_source(source);
'''+actual_guest+r'''
 };
 auto fresh=[&](WorldEntity sample,unsigned ms){sample.seen=start+milliseconds(ms);tick(sample,ms);};
 // This pre-existing appearance timing test uses sparse checkpoints; model
 // uninterrupted intervening membership observations explicitly. Separate
 // failure cases below deliberately omit this heartbeat.
 auto keep=[&](unsigned ms){assert(guest_vehicle_allocations.verify(50,cars.at(50).model,guest_vehicle_cut(),start+milliseconds(ms)));};

 // Old or unknown capability may still draw ordinary vehicle pose.
 client.cap=false;fresh(e,0);assert(creates==1&&configures==3&&paints==0&&dirts==0&&moves==1);
 client.cap=true;fresh(e,100);assert(paints==1&&dirts==1&&cars.at(50).primary==7&&cars.at(50).secondary==81&&std::abs(cars.at(50).dirt-9.6f)<.01f);
 fresh(e,200);assert(paints==1&&dirts==1);
 auto changed=e;changed.animation=world_parked_paint_tag|9u<<8|10u;changed.target=world_parked_dirt_tag|42u;
 keep(350);keep(550);unknown_colour=true;fresh(changed,700);assert(paints==1&&dirts==1);unknown_colour=false;
 paint_fails=true;fresh(changed,800);assert(paints==2&&dirts==2&&cars.at(50).primary==7);
 keep(1000);keep(1200);fresh(changed,1400);assert(paints==2&&dirts==2);paint_fails=false;
 changed.animation=world_parked_paint_tag|8u<<8|11u;changed.target=world_parked_dirt_tag|150u<<8|50u;changed.seen=start+milliseconds(1500);tick(changed,1501);
 assert(paints==2&&dirts==2);changed.target=world_parked_dirt_tag|50u;
 setter_disappears=true;fresh(changed,1550);assert(paints==2&&dirts==2);setter_disappears=false;missing=0;
 // A native human/occupant transition during actual appearance readback vetoes
 // paint, dirt and subsequent position mutation.
 occupy_on_dirt_read=true;const auto before_move=moves;fresh(changed,1600);assert(paints==2&&dirts==2&&moves==before_move);occupy_on_dirt_read=false;
 // Unknown allocation, human current car, or another tracked handle is refused
 // before any property setter; uncertain nonzero handles are not recreated.
 auto reset=[&]{parked_visuals=AmbientVehicleVisuals{};guest_vehicle_allocations=AmbientVehicleAllocations{};pool_identity=0x10000;pool_unknown=false;cars.clear();avatars={};mission_handle=actual_local=0;returned=50;unknown_position=false;creates=configures=moves=paints=dirts=deletes=0;};
 // Corrupt/native reused return aliases an already existing ordinary free car
 // of the exact host model at the same location. No setter may touch it.
 reset();cars[50]=Car{};fresh(e,2000);
 if(configures||paints||dirts||moves||deletes)std::cerr<<"pre-existing same-model/pose returned handle mutated: configure="<<configures<<" move="<<moves<<" paint="<<paints<<"\n";
 assert(creates==1&&!configures&&!paints&&!dirts&&!moves&&!deletes);
 auto returned_alias=e;returned_alias.op=WorldDespawn;fresh(returned_alias,2100);fresh(e,2200);assert(creates==1);
 // Independent remote ID can allocate despite unresolved alias.
 auto independent=e;independent.id=90;returned=51;fresh(independent,2250);assert(creates==2&&cars.count(51));
 // Exact foreign handle disappears. Only then may a new birth for ID 91 succeed.
 cars.erase(50);returned=50;fresh(e,2600);assert(creates==3&&cars.count(50));
 reset();returned=60;cars[60]=Car{};actual_local=60;fresh(e,2000);fresh(e,2500);assert(creates==1&&!configures&&!paints&&!dirts&&!moves&&!deletes);
 reset();returned=70;cars[70]=Car{};avatars[0].car=70;fresh(e,2000);assert(creates==1&&!configures&&!paints&&!dirts&&!moves&&!deletes);
 reset();returned=80;cars[80]=Car{};mission_handle=80;fresh(e,2000);assert(creates==1&&!configures&&!paints&&!dirts&&!moves&&!deletes);
 reset();unknown_position=true;fresh(e,2000);fresh(e,2500);assert(creates==1&&!configures&&!paints&&!dirts&&!moves&&!deletes);
 reset();fresh(e,2000);auto moved=e;moved.animation=world_parked_paint_tag|9u<<8|9u;cars.at(50).pose.x+=10;
 const auto prior_paint=paints,prior_move=moves,prior_config=configures;fresh(moved,2600);assert(paints==prior_paint&&moves==prior_move&&configures==prior_config&&!deletes);
 // Same handle, model and pose after a different whole pool layout is
 // foreign. Never move or delete it on later host tombstone.
 reset();fresh(e,3000);pool_identity=0x40000;
 auto untrusted=e;untrusted.x+=1;const auto before_swap_move=moves,before_swap_config=configures,before_swap_paint=paints;
 fresh(untrusted,3100);auto gone=e;gone.op=WorldDespawn;fresh(gone,3200);
 assert(moves==before_swap_move&&configures==before_swap_config&&paints==before_swap_paint&&!deletes&&cars.count(50));
 // Same numeric generation, model and pose but observation interrupted.
 reset();fresh(e,4000);const auto before_gap_move=moves,before_gap_config=configures,before_gap_paint=paints;
 fresh(e,4600);fresh(gone,4700);
 assert(moves==before_gap_move&&configures==before_gap_config&&paints==before_gap_paint&&!deletes&&cars.count(50));
 // Reappearing same network identity cannot allocate over uncertain live
 // old handle. Another independently allocated ID is still permitted.
 fresh(e,4800);assert(creates==1);auto another=e;another.id=92;returned=51;fresh(another,4850);assert(creates==2&&cars.count(51));
 // Missing source and a fresh receipt timestamp for a repeated stale record
 // are equally observation-only. This is the actual typed native callback
 // path, isolated from the Mac production allocator hard gate.
 auto silent=[&](unsigned ms,bool cached){auto now=start+milliseconds(ms);client.world_entities.clear();
 if(cached){auto stale=e;stale.seen=now;client.world_entities={stale};}
 guest_vehicle_allocations.prune(guest_vehicle_cut());AmbientVehicleSource source{2,3,parked_story.id,parked_story.epoch,{},{}};parked_visuals.vehicle_source(source);
'''+actual_guest+r'''
 };
 reset();fresh(e,10000);const auto quiet_moves=moves,quiet_config=configures,quiet_paints=paints,quiet_dirts=dirts;
 for(unsigned ms=10100;ms<=12900;ms+=100){silent(ms,ms%200==0);assert(cars.count(50)&&!deletes&&moves==quiet_moves&&configures==quiet_config&&paints==quiet_paints&&dirts==quiet_dirts&&parked_visuals.verified_records().empty());}
 silent(13000,true);assert(!cars.count(50)&&deletes==1);
 reset();fresh(e,20000);const auto gap_moves=moves,gap_config=configures;silent(20300,false);silent(24000,true);assert(cars.count(50)&&!deletes&&moves==gap_moves&&configures==gap_config&&guest_vehicle_allocations.lost()==1);
 reset();fresh(e,30000);auto occupied_config=configures,occupied_moves=moves;cars.at(50).driver=1;silent(30100,true);assert(cars.count(50)&&!deletes&&configures==occupied_config&&moves==occupied_moves&&guest_vehicle_allocations.lost()==1);
 reset();fresh(e,40000);auto invalid_config=configures,invalid_moves=moves;cars.at(50).unknown=true;silent(40100,false);cars.at(50).unknown=false;fresh(e,40200);assert(cars.count(50)&&!deletes&&configures==invalid_config&&moves==invalid_moves&&guest_vehicle_allocations.lost()==1);
 std::cout<<"actual parked native host read, guest verified allocation, capability/freshness, paint/dirt readback, stale-source hold, expiry and unknown abandon PASS\n";
}
'''
 with tempfile.TemporaryDirectory(prefix='ll-parked-appearance-',dir=os.environ.get('TMPDIR')) as tmp:
  d=Path(tmp);(d/'fixture.cpp').write_text(source);exe=d/'fixture'
  subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-Wall','-Wextra','-Werror','-isystem',str(ROOT/'game-adapters/liberty-pro-max'),str(d/'fixture.cpp'),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
 print(platform,'PASS')
