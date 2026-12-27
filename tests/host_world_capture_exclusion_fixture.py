#!/usr/bin/env python3
# Extract the exact production host-vehicle candidate body, ahead of the actual
# pose-read callback. No game calls, handles, native writes or live data.
import pathlib, subprocess, sys, tempfile
root=pathlib.Path(sys.argv[1]); mode=sys.argv[2] if len(sys.argv)>2 else 'fixed'
assert mode in ('fixed','baseline')
compiler=sys.argv[3] if len(sys.argv)>3 else 'clang++'
with tempfile.TemporaryDirectory() as tmp:
 for mac,path in ((True,'game-adapters/liberty-pro-max/llmp_native_frame.inc'),(False,'game-client/native_crossplay.inc')):
  s=(root/path).read_text(); start=s.index('const auto result=host_world.publish'); a=s.index('const auto seats=occupancy',start); b=s.index('e.flags=world_host_moving_vehicle;',a)+len('e.flags=world_host_moving_vehicle;'); b=s.index('}',b)+1
  # In the corrected source, model classification comes before occupancy.
  model=s.rfind('e.model=',start,a)
  if model!=-1 and s[model:a].count('if(!car_id(e.model))')==1 and len(s[model:a])<200: a=model
  snippet=s[a:b]
  stub=r'''
#include "llmp_host_world.h"
#include <cassert>
#include <cstdio>
using namespace llmp_native;
enum class Seats{Empty,Occupied,Unknown};
Seats occ=Seats::Occupied; uint32_t supplied=0,model=0x9b909c94u; unsigned seat_reads=0; bool moving_traffic=true;
''' +(r'''
constexpr uint32_t driver=1,exists=2; struct G{uint32_t ped=7;}g;
uint32_t Out(int){return 6;} uint32_t OutVal(int){return supplied;} void Wr32(uint32_t,uint32_t){}
void N(uint32_t,std::initializer_list<uint32_t>){} bool B(uint32_t h,std::initializer_list<uint32_t>){return h==exists;}
uint32_t get_car_model(uint32_t){return model;} bool known_ped(uint32_t){return false;} uint32_t ped_car(uint32_t){return 99;} uint32_t raw_seats(uint32_t){return 2;} bool seat_free(uint32_t,uint32_t){return true;}
''' if mac else r'''
namespace n {using Ped=int;using Vehicle=int;Vehicle StoreCarCharIsInNoSave(Ped){return 99;}bool IsCharInAnyCar(Ped){return true;}
uint32_t GetCarModel(Vehicle){return model;}bool IsCarPassengerSeatFree(Vehicle,uint32_t){return true;}
void invoke(uint32_t,Vehicle,Ped* d){*d=static_cast<int>(supplied);}void invoke(uint32_t,Vehicle,uint32_t* c){*c=2;}}
const int me=7; auto known_ped=[](uint32_t){return false;}; template<class F> bool windows_ambient_ped_candidate(n::Ped,n::Ped,bool,F){return true;}
''')+r'''
Seats occupancy(uint32_t){++seat_reads;return occ;}
HostRead read(WorldEntity& e){const uint32_t '''+('h' if mac else 'car')+r'''=99;
'''+snippet+r'''
return HostRead::Eligible;}
struct Relay {uint64_t own=0x1234000000000001ull;uint32_t next=1,upload=0;std::vector<WorldEntity> records;
 uint64_t identity()const{return own;}bool connected(Clock::time_point)const{return true;}
 HostStoryState story(Clock::time_point)const{return {own,3,false,{}};}
 HostWorldObservation host_world_status(Clock::time_point)const{HostWorldObservation o{};o.incarnation=7;o.host=own;o.epoch=3;return o;}
 uint64_t reserve_entity_id(){return (own&0xffffffff00000000ull)|++next;}
 uint32_t host_world_upload_sequence()const{return upload;}
 bool send_host_world(uint16_t,const std::vector<WorldEntity>& r,Clock::time_point){++upload;records=r;return true;}
};
int main(){WorldEntity e{};supplied=0;const auto driverless=read(e);
 Relay relay;HostWorldPublisher pub;auto cut=[](){EntityPoolCut c;c.failure=PoolFailure::None;c.handles={2};return c;};
 const auto result=pub.publish(relay,{0,0,0,0},host_world_all,Clock::now(),cut,cut,[&](uint8_t kind,uint32_t,WorldEntity& record){if(kind==WorldVehicle)return read(record);record.model=5;record.flags=world_host_visual_ped;record.x=1;return HostRead::Eligible;},[](uint8_t,const EntityPoolCut&){return true;});
#ifdef BASELINE
 assert(result==HostCut::EntityUnreadable&&relay.upload==0);std::puts("baseline blocks otherwise valid pedestrian cut");
#else
 assert(result==HostCut::Sent&&relay.upload==1&&relay.records.size()==1&&relay.records.front().kind==WorldPed);std::puts("fixed preserves unrelated eligible pedestrian in host cut");
#endif
#ifdef BASELINE
assert(driverless==HostRead::Unreadable);std::puts("baseline driverless passenger aborts complete cut");
#else
assert(driverless==HostRead::Excluded);std::puts("fixed driverless passenger intentionally excluded");
#endif
supplied=0xffffffffu;assert(read(e)==HostRead::Unreadable);supplied=42;assert(read(e)==HostRead::Eligible&&e.flags==world_host_moving_vehicle);
occ=Seats::Unknown;assert(read(e)==HostRead::Unreadable);model=9;seat_reads=0;
#ifdef BASELINE
assert(read(e)==HostRead::Unreadable&&seat_reads==1);
#else
assert(read(e)==HostRead::Excluded&&seat_reads==0);
#endif
std::puts("true sentinel/unreadable stays fail-closed; validated unsupported model does not read occupancy");}
'''
  target=pathlib.Path(tmp)/('mac.cpp' if mac else 'win.cpp');target.write_text(stub);binary=target.with_suffix('');subprocess.run([compiler,'-std=c++20','-Wall','-Wextra','-Werror']+(['-DBASELINE'] if mode=='baseline' else [])+['-I'+str(root/'game-adapters/liberty-pro-max'),str(target),'-o',str(binary)],check=True);subprocess.run([binary],check=True)
