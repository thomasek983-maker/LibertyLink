#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exact host producer excerpts + publisher + actual roster encoder; no game."""
import os,pathlib,subprocess,tempfile,sys
R=pathlib.Path(__file__).resolve().parents[1]
common=r'''
#include "llmp_host_world.h"
#undef NDEBUG
#include <cassert>
#include <map>
using namespace llmp_native;using namespace std::chrono_literals;
constexpr uint32_t first=20,other=21,far_car=22,amb=40,valid_driver=41,valid_rider=42,far_driver=43;
static std::map<uint32_t,uint32_t> members{{amb,first},{valid_driver,other},{valid_rider,other},{far_driver,far_car}};
static std::map<uint32_t,uint32_t> drivers{{first,amb},{other,valid_driver},{far_car,far_driver}};
static std::map<std::pair<uint32_t,uint32_t>,uint32_t> riders{{{other,0},valid_rider}};
static uint32_t model=0x879495e2u;static bool withhold=false;static bool conflicting_model=false;
static bool known_ped(uint32_t p){return withhold&&p==amb;}
static uint32_t ped_car(uint32_t h){return members.at(h);}
static uint32_t raw_seats(uint32_t){return 3;}
static bool seat_free(uint32_t h,uint32_t s){return !riders.count({h,s});}
static uint32_t occupant(uint32_t h,uint32_t s){return riders.at({h,s});}
static unsigned lastModelRead=0;
static uint32_t ped_model(uint32_t p){if(p==amb&&conflicting_model&&++lastModelRead>=3)return 0x879495e3u;return model;}
struct FakeClient{uint64_t own=0x1234000000000001ull;uint32_t id=1,seq=0;std::vector<HostSeat> seats;std::vector<WorldEntity> records;HostWorldRegion region{};
 uint64_t identity()const{return own;}bool connected(Clock::time_point)const{return true;}
 HostStoryState story(Clock::time_point)const{return {own,3,false,{}};}
 HostWorldObservation host_world_status(Clock::time_point)const{HostWorldObservation s{};s.incarnation=7;s.host=own;s.epoch=3;s.observation=seq;s.committed=seq;return s;}
 uint64_t reserve_entity_id(){return (own&0xffffffff00000000ull)|id++;}uint32_t host_world_upload_sequence()const{return seq;}
 void host_seats(std::vector<HostSeat> r){seats=std::move(r);}bool send_host_world(uint16_t,const std::vector<WorldEntity>& r,Clock::time_point,const HostWorldRegion& b){++seq;records=r;region=b;return true;}
};
'''
mac=r'''
struct G{uint32_t ped=1;}g;int context=0,*g_c=&context;
namespace natives{bool Find(int,uint32_t){return true;}}
constexpr uint32_t driver=0x22457083u,exists=0x46531797u,get_model=0x0A3D60CEu,IS_MODEL_IN_CDIMAGE=0x771C2838u,is_ped=0x0E2438C8u,car_exists=0x67A42263u;
uint32_t out[8]{};uint32_t Out(uint32_t i){return i;}uint32_t OutVal(uint32_t i){return out[i];}void Wr32(uint32_t i,uint32_t v){out[i]=v;}
void N(uint32_t hash,std::initializer_list<uint32_t> args){auto v=args.begin();if(hash==driver)out[v[1]]=drivers.at(v[0]);else if(hash==get_model)out[v[1]]=ped_model(v[0]);else if(hash==0x5E756B51u){assert(!seat_free(v[0],v[1]));out[v[2]]=occupant(v[0],v[1]);}else assert(false);}
bool B(uint32_t hash,std::initializer_list<uint32_t> args){auto v=args.begin();if(hash==exists)return members.count(v[0]);if(hash==car_exists)return drivers.count(v[0]);if(hash==IS_MODEL_IN_CDIMAGE||hash==is_ped)return true;return false;}
'''
win=r'''
constexpr int me=1;
namespace n{using Ped=int;using Vehicle=int;bool handler(uint32_t){return true;}bool DoesVehicleExist(Vehicle h){return drivers.count(h);}bool DoesCharExist(Ped h){return members.count(h);}bool IsCharInAnyCar(Ped h){return members.count(h);}Vehicle StoreCarCharIsInNoSave(Ped h){return ped_car(h);}bool IsModelInCdimage(uint32_t){return true;}bool IsThisModelAPed(uint32_t){return true;}uint32_t GetCharModel(Ped h){return ped_model(h);}bool IsCarPassengerSeatFree(Vehicle h,uint32_t s){return seat_free(h,s);}Ped GetCharInCarPassengerSeat(Vehicle h,uint32_t s){assert(!seat_free(h,s));return occupant(h,s);}void invoke(uint32_t hash,Vehicle h,Ped* out){assert(hash==0x22457083u);*out=Ped(drivers.at(h));}void invoke(uint32_t hash,Ped p,uint32_t* out){assert(hash==0x0A3D60CEu);*out=ped_model(p);}}
bool windows_ambient_ped_readers_ready(){return true;}template<class Known>bool windows_ambient_ped_candidate(n::Ped p,n::Ped self,bool,Known known){return p!=self&&!known(p)&&members.count(p);}
'''
main=r'''
int main(){HostWorldPublisher host_world;FakeClient client;auto now=Clock::now();Pose centre{};
 auto pc=[](){EntityPoolCut q;q.failure=PoolFailure::None;for(auto [ped,car]:members)q.handles.push_back(ped);return q;};
 auto cc=[](){EntityPoolCut q;q.failure=PoolFailure::None;for(auto [car,ped]:drivers)q.handles.push_back(car);return q;};
 auto read=[&](uint8_t kind,uint32_t h,WorldEntity& e)->HostRead{if(kind==WorldPed){e.seen=now;return HostRead::Excluded;}
  @DRIVER@
  e.x=h==far_car?500.f:10.f;e.flags=world_host_moving_vehicle;e.model=model_hash("futo");return HostRead::Eligible;};
 auto run=[&]{now+=200ms;lastModelRead=0;return host_world.publish(client,centre,host_world_all,now,pc,cc,read,[](uint8_t,const auto&){return true;});};
 auto wire=[&]{return host_seat_upload(client.own,7,3,client.seq,client.seats).size();};
 auto names=[&](){return std::count_if(client.seats.begin(),client.seats.end(),[](auto& s){return s.state==host_seat_person&&s.serial;});};
 auto first_serial=[&](){for(auto& r:client.records)if(r.x==10.f&&r.id==client.records.front().id)for(auto& s:client.seats)if(s.vehicle==r.id&&s.seat==0&&s.serial)return s.serial;return uint32_t(0);};
 assert(run()==HostCut::Sent&&names()==3&&wire()==1);const auto serial=first_serial();assert(serial);
 riders[{first,1}]=amb;assert(run()==HostCut::Sent);std::fprintf(stderr,"duplicate driver/passenger names=%ld parts=%zu omission=%u\n",long(names()),wire(),host_world.stats().omitted);assert(names()==2&&wire()==1&&host_world.stats().omitted>=2);
 // Repeated passenger raw observation must survive as unknown so it can also veto a driver.
 riders[{first,2}]=amb;assert(run()==HostCut::Sent&&names()==2&&wire()==1&&host_world.stats().omitted>=3);
 riders.erase({first,1});riders.erase({first,2});assert(run()==HostCut::Sent&&names()==3&&first_serial()==serial);
 // A stale outside-radius passenger still conflicts with a near driver: an
 // unreadable person/model is NOT permission to certify the same raw handle.
 riders[{far_car,0}]=amb;assert(run()==HostCut::Sent&&names()==2&&wire()==1&&host_world.stats().omitted>=1);riders.erase({far_car,0});
 // Same raw identity with differing model read cannot create two wire serials.
 riders[{first,0}]=amb;conflicting_model=true;assert(run()==HostCut::Sent&&names()==2&&wire()==1);conflicting_model=false;riders.erase({first,0});
 assert(run()==HostCut::Sent&&names()==3&&wire()==1);
}
'''
for label,rel,mock in [('Mac','game-adapters/liberty-pro-max/llmp_native_frame.inc',mac),('Windows','game-client/native_crossplay.inc',win)]:
 if len(sys.argv)>1 and label not in sys.argv[1:]:continue
 s=(R/rel).read_text();i=s.index('const auto result=host_world.publish');i=s.index('// Moving host traffic (opt-in)',i);i=s.index('Wr32(Out(6),0xffffffffu);N(driver,{h,Out(6)});const uint32_t d=' if label=='Mac' else 'n::Ped d=-1;n::invoke(0x22457083u,car,&d)',i);j=s.index('e.flags=world_host_moving_vehicle;',i);callback=s[i:j]
 if label=='Windows':callback='const n::Vehicle car=n::Vehicle(h);\n'+callback
 with tempfile.TemporaryDirectory() as d:
  p=pathlib.Path(d)/'fixture.cpp';p.write_text(common+mock+main.replace('@DRIVER@',callback));exe=p.with_suffix('')
  subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-Wall','-Wextra','-Werror','-Wno-misleading-indentation','-I'+str(R/'game-adapters/liberty-pro-max'),str(p),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
 print(label,'actual host producer roster conflicts fail closed PASS')
