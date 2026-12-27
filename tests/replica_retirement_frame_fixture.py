#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compile actual Mac/Windows retirement frame slices with deterministic native readbacks; never execute GTA."""
from pathlib import Path
import os,subprocess,tempfile
ROOT=Path(__file__).resolve().parents[1]
common=r'''
#include "llmp_native_net.h"
#include "llmp_host_world.h"
#include <cassert>
#include <iostream>
using namespace llmp_native;
static bool native_ready=true,alive=true,ped_alive=true,stuck=true,ped_stuck=true,changed=false,ped_changed=false,local_inside=false,ped_inside=false,unknown_driver=false,unknown_capacity=false,npc=false;
static uint32_t driver_handle=0,capacity=3,local_car=20;
static unsigned handed_back=0,deletes=0,ped_deletes=0,restores=0,warps=0;
static uint32_t vehicle_model(){return changed?car_hash(2):car_hash(1);}
'''
mac=r'''
struct Ctx{};Ctx ctx;Ctx* g_c=&ctx;namespace natives{int Find(Ctx&,uint32_t){return native_ready;}}
struct{uint32_t ped=1;}g;
constexpr uint32_t exists=0x46531797,get_model=0x0A3D60CE,erase=0x0E3B49BF,car_exists=0x67A42263,driver=0x22457083,delete_car=0x7F71342D,car_freeze=0x295C4C52,car_collision=0x6A9033B3,car_model=0x5FF84497;
enum:uint32_t {IS_CHAR_IN_ANY_CAR=1,GET_CAR_CHAR_IS_USING,SET_CAR_CAN_BE_DAMAGED};
static std::array<uint32_t,8> outs{};uint32_t Out(int i){return unsigned(i);}uint32_t OutVal(int i){return outs[i];}void Wr32(uint32_t i,uint32_t v){outs[i]=v;}
uint32_t N(uint32_t h,std::initializer_list<uint32_t> v){auto a=std::vector<uint32_t>(v);if(h==get_model)Wr32(a[1],ped_changed?124:123);else if(h==driver){if(!unknown_driver)Wr32(a[1],driver_handle);}else if(h==0x554014F1u){if(!unknown_capacity)Wr32(a[1],capacity);}else if(h==GET_CAR_CHAR_IS_USING)Wr32(a[1],a[0]==1?local_car:20);else if(h==delete_car){++deletes;Wr32(a[0],0);if(!stuck)alive=false;}else if(h==erase){++ped_deletes;Wr32(a[0],0);if(!ped_stuck)ped_alive=false;}else if(h==car_freeze||h==car_collision||h==SET_CAR_CAN_BE_DAMAGED)++restores;else if(h==0x20C76FD1u)++handed_back;else if(h==0x7BBF3625){}else if(h==0x6A77506A)++warps;else assert(false);return 0;}
bool B(uint32_t h,std::initializer_list<uint32_t> v){const auto a=*v.begin();if(h==exists)return a==2&&ped_alive;if(h==car_exists)return a==20&&alive;if(h==0x37C85316u)return a==1;if(h==IS_CHAR_IN_ANY_CAR)return a==1?local_inside:ped_inside;if(h==0x1BDA0DA5u)return !npc;assert(false);return false;}
'''
win=r'''
namespace n{
using Ped=int;using Vehicle=int;
bool handler(uint32_t){return native_ready;}template<class T>T invoke(uint32_t,Ped p){return T(p==1);}bool DoesCharExist(Ped h){return h==2&&ped_alive;}uint32_t GetCharModel(Ped){return ped_changed?124:123;}bool IsCharInAnyCar(Ped h){return h==1?local_inside:ped_inside;}Vehicle StoreCarCharIsInNoSave(Ped h){return h==1?int(local_car):20;}
bool DoesVehicleExist(Vehicle h){return h==20&&alive;}uint32_t GetCarModel(Vehicle){return vehicle_model();}
Ped GetDriverOfCar(Vehicle){return int(driver_handle);}bool IsCarPassengerSeatFree(Vehicle,unsigned){return !npc;}
unsigned GetMaximumNumberOfPassengers(Vehicle){return capacity;}Ped GetCharInCarPassengerSeat(Vehicle,unsigned){return 2;}
void invoke(uint32_t hash,Vehicle,Ped* out){assert(hash==0x22457083u);if(!unknown_driver)*out=int(driver_handle);}
void invoke(uint32_t hash,Vehicle,uint32_t* out){assert(hash==0x554014F1u);if(!unknown_capacity)*out=capacity;}
void invoke(uint32_t,int){}void invoke(uint32_t hash,Vehicle* h){assert(hash==0x20C76FD1u&&*h==20);++handed_back;}
void DeleteCar(Vehicle& h){++deletes;h=0;if(!stuck)alive=false;}void DeleteChar(Ped& h){++ped_deletes;h=0;if(!ped_stuck)ped_alive=false;}
void FreezeCarPosition(Vehicle,bool){++restores;}void SetCarCollision(Vehicle,bool){++restores;}void SetCarCanBeDamaged(Vehicle,bool){++restores;}
}
'''
for plat,path,decl in [('Mac','game-adapters/liberty-pro-max/llmp_native_frame.inc',mac),('Windows','game-client/native_crossplay.inc',win)]:
 frame=(ROOT/path).read_text()
 def part(a,b):
  i=frame.index(a);return frame[i:frame.index(b,i)]
 avatar=part('struct Avatar {','static MissionActorReplicas')
 if plat=='Mac':
  identity=part('auto ped_identity=','auto release_car=')
  pre=r'''auto get_car_model=[](uint32_t){return vehicle_model();};''' + part('auto raw_seats=','auto seat_of=') + '(void)max_seats;' + part('auto ped_car=','auto exit_car=')
 else:
  identity=part('auto ped_identity=','auto seat_of=')
  pre=''
 occupied=part('auto occupied_car=','if(!scan_parked)')
 retirement=part('auto release_car=','const auto appearance_scope=client.story(now);')
 # Exercise exact guard at top of normal peer loop; then count reachable normal
 # frame work. Actual source must keep both pending records out of replacement.
 guard=part('if(a.ped_retire.active&&!remove(a))continue;','const auto* meta=client.world_entity(r.id);')
 finish=part('if(!menu.active()&&std::none_of','ever_joined=false;')+'ever_joined=false;'
 source=common+decl+r'''
int main(){[[maybe_unused]]const int me=1;bool car_natives=true,blip_natives=true;auto now=Clock::time_point{}+std::chrono::seconds(10);
'''+avatar+r'''
 auto& a=avatars[0];
 auto init=[&]{a={};a.id=99;a.ped=2;a.model=123;a.car=20;a.car_kind=1;a.car_serial=12;alive=ped_alive=true;changed=ped_changed=local_inside=ped_inside=unknown_driver=unknown_capacity=npc=false;driver_handle=0;capacity=3;local_car=20;};
 init();
'''+pre+identity+occupied+retirement+r'''
 auto process=[&]{unsigned normal=0;for(int i=0;i<1;++i){
'''+guard+r'''
 ++normal;}return normal;};
 struct Menu{bool active(){return false;}} menu;bool ever_joined=true;auto finish_frame=[&]{
'''+finish+r'''
 };
 // A void native deletion may have cleared its argument but not the old
 // handle; exact original model/serial must remain and never be re-deleted.
 assert(!release_car(a)&&a.car==20&&a.car_serial==12&&a.car_retire.active&&a.car_retire.issued&&deletes==1);
 assert(!ours(a)&&!car_ours(a));
 now+=std::chrono::seconds(60);local_inside=true;driver_handle=1;assert(process()==0&&!release_car(a)&&deletes==1&&!restores&&!warps);
 assert(!remove(a)&&a.ped_retire.active&&!ped_deletes);finish_frame();assert(ever_joined);
 car_natives=false;assert(!release_car(a)&&deletes==1);car_natives=true;
 alive=false;local_inside=false;driver_handle=0;assert(release_car(a)&&!a.car&&!a.car_serial);assert(process()==0&&ped_deletes==1&&a.ped_retire.active&&a.ped_retire.issued);
 now+=std::chrono::seconds(60);assert(process()==0&&ped_deletes==1);ped_alive=false;assert(process()==1&&!a.ped);finish_frame();assert(!ever_joined);
 // Reuse of original numeric handle with a different model clears only old
 // tracking, does not re-delete, change physics or warp anyone.
 init();const auto d0=deletes,restore0=restores;assert(!release_car(a)&&deletes==d0+1);changed=true;assert(release_car(a)&&!a.car&&deletes==d0+1&&restores==restore0);
 // Loss of an identity hook before any destructive call is permanent
 // query-only for that allocation record, including same-model return.
 init();const auto dq=deletes,rq=restores;native_ready=false;assert(!release_car(a)&&a.car_retire.query_only&&!a.car_retire.issued);native_ready=true;
 assert(!release_car(a)&&deletes==dq&&restores==rq);changed=true;assert(release_car(a)&&!a.car&&deletes==dq&&restores==rq);
 init();a.car=0;native_ready=false;const auto pq=ped_deletes;assert(!remove(a)&&a.ped_retire.query_only&&!a.ped_retire.issued);native_ready=true;
 assert(!remove(a)&&ped_deletes==pq);ped_alive=false;assert(remove(a)&&!a.ped&&ped_deletes==pq);
 // Unknown or occupied/native local human: no forced ejection and no delete.
 for(unsigned mode=0;mode<7;++mode){init();if(mode==0){driver_handle=1;local_inside=true;}if(mode==1)local_inside=true;if(mode==2)npc=true;if(mode==3)capacity=9;if(mode==4)unknown_capacity=true;if(mode==5)unknown_driver=true;if(mode==6)a.car_serial=0;
  const auto d=deletes,rs=restores;assert(release_car(a)&&!a.car&&deletes==d&&restores==rs+3&&!warps);
 }
 // A car lent by the host's own world (LLV1) is handed back, never deleted,
 // also when it stands empty; the next car is an ordinary replica again.
 {init();a.car_borrowed=true;const auto d=deletes,rs=restores,back=handed_back;assert(release_car(a)&&!a.car&&!a.car_borrowed&&deletes==d&&restores==rs+3&&handed_back==back+1);}
 // An unconfirmed entry blocks retirement, even if the table still says empty.
 init();const auto d=deletes;seat_intents.mark(20,2,now);assert(!release_car(a)&&!a.car_retire.issued&&deletes==d);
 now+=std::chrono::milliseconds(499);assert(process()==0&&deletes==d);now+=std::chrono::milliseconds(1);stuck=false;assert(process()==1&&deletes==d+1&&!a.car);
 // Occupied ped is never deleted; after an actual on-foot observation one
 // delete may be issued, and the original handle stays query-only.
 init();a.car=0;ped_inside=true;const auto pd=ped_deletes;assert(!remove(a)&&ped_deletes==pd);ped_inside=false;assert(!remove(a)&&ped_deletes==pd+1);ped_changed=true;assert(remove(a)&&ped_deletes==pd+1&&!a.ped);
 std::cout<<"actual frame pending car/ped retire, local/unknown/capacity, seat intent and model reuse PASS\n";
}
'''
 # Windows driver_attached is also extracted and exercised while pending.
 if plat=='Windows':source=source.replace('assert(!ours(a)&&!car_ours(a));','assert(!ours(a)&&!car_ours(a)&&!driver_attached(a));')
 with tempfile.TemporaryDirectory(prefix='ll-retirement-',dir=os.environ.get('TMPDIR')) as tmp:
  d=Path(tmp);(d/'fixture.cpp').write_text(source);exe=d/'fixture'
  subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-Wall','-Wextra','-Werror','-isystem',str(ROOT/'game-adapters/liberty-pro-max'),str(d/'fixture.cpp'),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
 print(plat,'PASS')
