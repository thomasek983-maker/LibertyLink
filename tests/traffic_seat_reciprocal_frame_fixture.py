#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Exact native traffic seat read callbacks + actual controllers. No game calls.
import pathlib,subprocess,tempfile,sys
R=pathlib.Path(__file__).resolve().parents[1]
def brace(s,i):
 j=s.index('{',i)+1;d=1
 while d:d+=(s[j]=='{')-(s[j]=='}');j+=1
 return s[i:j]
COMMON=r'''
#include "llmp_traffic_passengers.h"
#undef NDEBUG
#include <cassert>
#include <map>
using namespace llmp_native;using namespace std::chrono_literals;
struct Mock{uint32_t driver=0,cap=3;std::array<uint32_t,8> passengers{};std::array<bool,8> free{};bool driver_unknown=false,ready=true,car_live=true;std::map<uint32_t,uint32_t> peds;uint32_t next=100;unsigned made=0,prepared=0,dropped=0,asked_free=0;Mock(){free.fill(true);}}game;
bool present(uint32_t p){return p&&game.peds.count(p);}
uint32_t create(uint8_t seat,uint32_t model){uint32_t p=++game.next;game.peds[p]=model;++game.made;if(!seat)game.driver=p;else{game.passengers[seat-1]=p;game.free[seat-1]=false;}return p;}
void drop(uint32_t p){++game.dropped;game.peds.erase(p);if(game.driver==p)game.driver=0;for(size_t i=0;i<game.passengers.size();++i)if(game.passengers[i]==p){game.passengers[i]=0;game.free[i]=true;}}
'''
MAC=r'''
struct G{} g;G* g_c=&g;constexpr uint32_t car_exists=0x67A42263u,driver=0x22457083u,exists=0x46531797u;
namespace natives{bool Find(G&,uint32_t){return game.ready;}}
uint32_t output=0;uint32_t Out(uint32_t i){return i;}uint32_t OutVal(uint32_t){return output;}void Wr32(uint32_t,uint32_t n){output=n;}
void N(uint32_t h,std::initializer_list<uint32_t> a){const auto v=a.begin();if(h==driver){if(!game.driver_unknown)output=game.driver;}else if(h==0x554014F1u)output=game.cap;else if(h==0x5E756B51u){if(game.free[v[1]])++game.asked_free;output=game.passengers[v[1]];}}
bool B(uint32_t h,std::initializer_list<uint32_t> a){auto v=a.begin();if(h==car_exists)return game.car_live;if(h==exists)return present(v[0]);if(h==0x1BDA0DA5u)return game.free[v[1]];return false;}
'''
WIN=r'''
namespace n{using Ped=int;using Vehicle=int;bool handler(uint32_t){return game.ready;}bool DoesVehicleExist(Vehicle){return game.car_live;}bool DoesCharExist(Ped p){return present(uint32_t(p));}void invoke(uint32_t,Vehicle,Ped* d){if(!game.driver_unknown)*d=Ped(game.driver);}void invoke(uint32_t,Vehicle,uint32_t* cap){*cap=game.cap;}bool IsCarPassengerSeatFree(Vehicle,uint32_t s){return game.free[s];}Ped GetCharInCarPassengerSeat(Vehicle,uint32_t s){if(game.free[s])++game.asked_free;return Ped(game.passengers[s]);}}
'''
MAIN=r'''
int main(){@READERS@
 struct Ops{decltype(driver_read)& d;decltype(passenger_read)& p;bool natives(){return true;}uint64_t scope(uint32_t){return 1001;}bool streaming(uint32_t){return false;}std::optional<uint32_t> driver(uint32_t c){return d(c);}std::optional<uint32_t> occupant(uint32_t c,uint8_t s){return p(c,s);}uint32_t model(uint32_t,uint32_t h){return present(h)?game.peds[h]:0;}uint32_t make(uint32_t,uint32_t m){return create(0,m);}uint32_t make(uint32_t,uint8_t s,uint32_t m){return create(s,m);}EntityPoolLayout proof(uint32_t h){return present(h)?EntityPoolLayout{1,2,3,4,5}:EntityPoolLayout{};}void prepare(uint32_t){++game.prepared;}void drop(uint32_t h){::drop(h);}}ops{driver_read,passenger_read};
 auto now=Clock::now();const HostSeat rider{1001,1,0x20001,1},driver{1001,2,0x20001,0},empty{1001,0,0,1},noDriver{1001,0,0,0};
 TrafficPassengers passengers;TrafficDrivers drivers;
 passengers.seat(1,1,rider,now,ops);const auto a=game.passengers[0];assert(a&&passengers.is(1,1,a,now+10ms,ops)); // genuine occupant
 game.driver=a; // moved to driver's seat, but stale passenger getter still names it
 const bool wrongPassenger=passengers.is(1,1,a,now+20ms,ops);passengers.seat(1,1,empty,now+25ms,ops);std::fprintf(stderr,"wrong passenger accepted=%u drops=%u exists=%u\n",unsigned(wrongPassenger),game.dropped,unsigned(present(a)));assert(!wrongPassenger&&!game.dropped&&present(a));
 game={};passengers={};drivers={};drivers.seat(1,driver,now,ops);const auto b=game.driver;assert(b&&drivers.is(1,b,now+10ms,ops));game.passengers[0]=b;game.free[0]=false;
 const bool wrongDriver=drivers.is(1,b,now+20ms,ops);drivers.seat(1,noDriver,now+25ms,ops);assert(!wrongDriver&&!game.dropped&&present(b));
 game={};passengers={};drivers={};drivers.seat(1,driver,now,ops);passengers.seat(1,1,rider,now,ops);const auto c=game.passengers[0],d=game.driver;assert(c&&d&&c!=d&&passengers.is(1,1,c,now+10ms,ops)&&drivers.is(1,d,now+10ms,ops));
 // A normal explicit roster change deletes precisely the verified old person.
 passengers.seat(1,1,empty,now+20ms,ops);assert(game.dropped==1&&present(d)&&!present(c)&&!game.asked_free);
 // Unknown driver cannot allow a stale passenger deletion or masking.
 game={};passengers={};passengers.seat(1,1,rider,now,ops);const auto u=game.passengers[0];game.driver_unknown=true;assert(!passengers.is(1,1,u,now+10ms,ops));passengers.seat(1,1,empty,now+20ms,ops);assert(game.dropped==0&&present(u));
 // Two passenger seats report the same handle. Neither may be credited.
 game={};passengers={};passengers.seat(1,1,rider,now,ops);const auto q=game.passengers[0];game.passengers[1]=q;game.free[1]=false;assert(!passengers.is(1,1,q,now+10ms,ops));passengers.seat(1,1,empty,now+20ms,ops);assert(game.dropped==0&&present(q));
}
'''
for label,path,mock in [('Mac','game-adapters/liberty-pro-max/llmp_native_frame.inc',MAC),('Windows','game-client/native_crossplay.inc',WIN)]:
 if len(sys.argv)>1 and label not in sys.argv[1:]:continue
 s=(R/path).read_text();i=s.index('const auto traffic_seat_read=');pre=brace(s,i)+';';i=s.index('traffic_driver_ops{',i);j=s.index('[&](uint32_t car)->std::optional<uint32_t>{',i);driver=brace(s,j);i=s.index('TrafficPassengerOps traffic_passenger_ops{',j);j=s.index('[&](uint32_t car,uint8_t seat)->std::optional<uint32_t>{',i);passenger=brace(s,j)
 readers=pre+'auto driver_read='+driver+';auto passenger_read='+passenger+';'
 with tempfile.TemporaryDirectory() as d:
  p=pathlib.Path(d)/'fixture.cpp';p.write_text(COMMON+mock+MAIN.replace('@READERS@',readers));exe=p.with_suffix('');subprocess.run(['clang++','-std=c++20','-Wall','-Wextra','-Werror','-I'+str(R/'game-adapters/liberty-pro-max'),str(p),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
 print(label,'actual reciprocal driver/passenger seat readback PASS')
