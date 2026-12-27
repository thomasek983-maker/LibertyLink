#!/usr/bin/env python3
# Extract the exact production Mac/Windows occupancy and release callbacks.
# Native calls below are mocks. No GTA process or real handles are accessed.
import pathlib, subprocess, sys, tempfile
root=pathlib.Path(sys.argv[1]) if len(sys.argv)>1 and (pathlib.Path(sys.argv[1])/'game-client').is_dir() else pathlib.Path(__file__).resolve().parents[1];baseline=len(sys.argv)>2 and sys.argv[2]=='baseline'
with tempfile.TemporaryDirectory() as tmp:
 for mac,path in ((True,'game-adapters/liberty-pro-max/llmp_native_frame.inc'),(False,'game-client/native_crossplay.inc')):
  s=(root/path).read_text();i=s.index('auto parked_vehicle_occupancy=');j=s.index('auto parked_vehicle_raw_identity=' if 'auto parked_vehicle_raw_identity=' in s else 'auto parked_vehicle_identity=',i);occupancy=s[i:j];i=s.index('[&](uint32_t h,uint32_t model,const AmbientVehicleWitness& witness){',j);j=s.index('\n      });' if mac else '\n    });',i);release=s[i:j]+('\n      }' if mac else '\n    }')
  mock=r'''
#include "llmp_native_net.h"
#include "llmp_traffic_passengers.h"
#include <cassert>
#include <cstdio>
using namespace llmp_native;using namespace std::chrono_literals;
TrafficDrivers traffic_drivers;AmbientVehicleAllocations guest_vehicle_allocations;
struct Mock {uint32_t ped=0,model_id=99,next=100;bool exists=true,known=true,foreign=false;unsigned dropped=0,foreign_dropped=0,deleted_car=0,opened=0;
 bool natives()const{return true;}uint64_t scope(uint32_t)const{return exists?123456:0;}
 std::optional<uint32_t> driver(uint32_t)const{if(!known)return std::nullopt;return ped;}
 bool streaming(uint32_t)const{return false;}uint32_t make(uint32_t,uint32_t model){ped=++next;model_id=model;foreign=false;return ped;}
 uint32_t model(uint32_t,uint32_t p)const{return p==ped&&known?model_id:0;}
 bool ours(uint32_t p)const{return p==ped;}EntityPoolLayout proof(uint32_t p)const{return p==ped&&known?EntityPoolLayout{1,2,3,4,5}:EntityPoolLayout{};}void prepare(uint32_t){}
 void drop(uint32_t p){assert(p==ped);++dropped;if(foreign)++foreign_dropped;ped=0;}
} traffic_driver_ops;
TrafficPassengers traffic_passengers;struct{bool natives(){return true;}uint64_t scope(uint32_t){return 0;}bool streaming(uint32_t){return false;}uint32_t model(uint32_t,uint32_t){return 0;}std::optional<uint32_t> occupant(uint32_t,uint8_t){return std::nullopt;}uint32_t make(uint32_t,uint8_t,uint32_t){assert(false);return 0;}EntityPoolLayout proof(uint32_t){return {};}void prepare(uint32_t){assert(false);}void drop(uint32_t){assert(false);}} traffic_passenger_ops;
uint32_t out=0;
''' +(r'''
constexpr uint32_t car_exists=1,driver=2,delete_car=3,car_freeze=4,car_collision=5,SET_CAR_CAN_BE_DAMAGED=6;
struct FakeG{} fake_c;FakeG* g_c=&fake_c;
namespace natives{bool Find(FakeG&,uint32_t){return true;}}
uint32_t Out(int){return 6;}uint32_t OutVal(int){return out;}void Wr32(uint32_t,uint32_t v){out=v;}
bool B(uint32_t,std::initializer_list<uint32_t>){return traffic_driver_ops.exists;}
void N(uint32_t id,std::initializer_list<uint32_t>){if(id==driver)out=traffic_driver_ops.known?traffic_driver_ops.ped:0xffffffffu;else if(id==delete_car)++traffic_driver_ops.deleted_car;else if(id==car_freeze)++traffic_driver_ops.opened;}
uint32_t raw_seats(uint32_t){return 1;}bool seat_free(uint32_t,uint32_t){return true;}
''' if mac else r'''
namespace n {using Vehicle=int;using Ped=int;bool handler(uint32_t){return true;}bool DoesVehicleExist(Vehicle){return traffic_driver_ops.exists;}
void invoke(uint32_t,Vehicle,Ped* d){*d=traffic_driver_ops.known?int(traffic_driver_ops.ped):-1;}
bool IsCarPassengerSeatFree(Vehicle,uint32_t){return true;}
void FreezeCarPosition(uint32_t,bool){++traffic_driver_ops.opened;}void SetCarCollision(uint32_t,bool){}void SetCarCanBeDamaged(uint32_t,bool){}
void DeleteCar(Vehicle&){++traffic_driver_ops.deleted_car;}}
uint32_t raw_seats(n::Vehicle){return 1;}
''')+r'''
int main(){const auto now=Clock::now();auto& game=traffic_driver_ops;
'''+occupancy+r'''
 auto parked_vehicle_identity=[&](uint32_t,uint32_t){return game.exists;};
 auto parked_vehicle_position=[](uint32_t){return Pose{100,100,5,0};};
 auto parked_vehicle_free=[&](uint32_t h,uint32_t){return game.exists&&parked_vehicle_occupancy(h)==AmbientVehicleOccupancy::Empty;};
 auto release='''+release+r''';
 AmbientVehicleWitness witness;witness.allocated({100,100,5,0});traffic_drivers.seat(1,HostSeat{123456,1,0x123456u,0},now,game);const auto ped=game.ped;assert(ped&&parked_vehicle_occupancy(1)==AmbientVehicleOccupancy::Empty);
 game.foreign=true;game.model_id=88; // same native numeric handle, different object proof
#ifdef BASELINE
 assert(parked_vehicle_occupancy(1)==AmbientVehicleOccupancy::Empty);release(1,10,witness);assert(game.foreign_dropped==1&&game.deleted_car==1);
#else
 assert(parked_vehicle_occupancy(1)==AmbientVehicleOccupancy::Occupied);release(1,10,witness);assert(game.foreign_dropped==0&&game.deleted_car==0&&game.opened==1&&!traffic_drivers.uses(ped,now,game));
#endif
 game.ped=0;traffic_drivers.seat(2,HostSeat{123456,1,0x123456u,0},now,game);const auto other=game.ped;game.exists=false;release(2,10,witness);game.exists=true;
#ifdef BASELINE
 assert(traffic_drivers.uses(other));std::puts("baseline actual callback: foreign delete and early release stale map reproduced");
#else
 assert(!traffic_drivers.uses(other,now,game)&&game.ped==other);std::puts("fixed actual callback: foreign seat preserved, early release discards bookkeeping");
 game.ped=0;traffic_drivers.seat(3,HostSeat{123456,1,0x123456u,0},now,game);release(3,10,witness);assert(game.dropped==1&&game.deleted_car==1&&game.ped==0);std::puts("proven owned driver/car release remains functional");
#endif
}
'''
  target=pathlib.Path(tmp)/('mac.cpp' if mac else 'win.cpp');target.write_text(mock);binary=target.with_suffix('');subprocess.run(['clang++','-std=c++20','-Wall','-Wextra','-Werror']+(['-DBASELINE'] if baseline else [])+['-I'+str(root/'game-adapters/liberty-pro-max'),str(target),'-o',str(binary)],check=True);subprocess.run([binary],check=True)
