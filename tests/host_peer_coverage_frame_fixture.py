#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Exact read-only nearby-avatar coverage lambdas with mock native/pool sources.
import os,pathlib,subprocess,tempfile
R=pathlib.Path(__file__).resolve().parents[1]
COMMON=r'''
#include "llmp_host_world.h"
#undef NDEBUG
#include <cassert>
using namespace llmp_native;using namespace std::chrono_literals;
struct Avatar{uint64_t id=2;uint32_t ped=0x201,car=0,model=0x879495e2u,car_kind=1,car_serial=17;Pose current{100,100,5,0};struct{bool active=false;}ped_retire,car_retire;bool car_borrowed=false;HostPeerBirth ped_birth,car_birth;};
std::array<Avatar,2> avatars{};struct Client{std::array<Remote,2> peers{};WorldEntity body{},body2{};uint64_t identity()const{return 1;}const WorldEntity* world_entity(uint64_t id){return body.id==id?&body:body2.id==id?&body2:nullptr;}}client;
struct Game{uint32_t ped_pool=100,car_pool=300,model=0x879495e2u,car_model=car_hash(1),driver=0x201,car=0x301,occupant=0x201,capacity=3,player=5,playerchar=0x101;bool stable=true,exists=true,car_exists=true,human=false,in_car=false,second=false,free=false;Pose pose{100,100,5,0},vehicle{100,100,5,0};}game;
EntityPoolCut cut(bool car,bool born=true){EntityPoolCut c;c.failure=PoolFailure::None;c.pool=car?game.car_pool:game.ped_pool;c.objects=400;c.flags=500;c.count=4;c.entry=256;c.handles={0x101};if(born)c.handles.push_back(car?0x301:0x201);if(!car&&game.second)c.handles.push_back(0x401);return c;}
unsigned ped_loads=0,car_loads=0,ped_checks=0,car_checks=0;
bool same_cut(const EntityPoolCut& old,bool car){const auto current=cut(car);return game.stable&&EntityPoolReader::identity(old)==EntityPoolReader::identity(current)&&old.handles==current.handles;}
auto avatar_ped_cut=[](){++ped_loads;return cut(false);};auto guest_vehicle_cut=[](){++car_loads;return cut(true);};auto guest_vehicle_unchanged=[](const EntityPoolCut& old){++car_checks;return same_cut(old,true);};
struct Pool{template<class R>bool unchanged(R,const EntityPoolCut& old)const{++ped_checks;return same_cut(old,false);}}avatar_ped_pool;
uint32_t local_car=0x301;Pose own{100,100,5,0,1,0,0,17};DriverSeatMap seats{1,17,3,0};
DriverSeatSource driver_seat_source(){return game.driver==0x101&&game.in_car&&game.car==local_car&&game.car_exists?DriverSeatSource{local_car,1,game.capacity}:DriverSeatSource{};}
uint32_t raw_seats(uint32_t){return game.capacity;}
bool cars_ready=true;Pose parked_vehicle_position(uint32_t){return game.vehicle;}
'''
MAC=r'''
const uint32_t exists=1,car_exists=2,IS_CHAR_IN_ANY_CAR=3,driver=4,GET_PLAYER_CHAR=5,participation_player=5;struct{uint32_t ped=0x101;}g;int LLMPGuestRead=0,context=0,*g_c=&context;namespace natives{bool Find(int,uint32_t){return true;}}
bool B(uint32_t h,std::initializer_list<uint32_t>){if(h==exists)return game.exists;if(h==car_exists)return game.car_exists;if(h==0x37C85316u)return game.human;if(h==IS_CHAR_IN_ANY_CAR)return game.in_car;assert(false);return false;}
uint32_t avatar_read_model(uint32_t){return game.model;}Pose avatar_read_pose(uint32_t){return game.pose;}uint32_t get_car_model(uint32_t){return game.car_model;}uint32_t ped_car(uint32_t){return game.in_car?game.car:0;}
uint32_t Out(uint32_t i){return i;}uint32_t output=0;void Wr32(uint32_t,uint32_t v){output=v;}uint32_t N(uint32_t h,std::initializer_list<uint32_t>){if(h==0x62E319C6u)return game.player;if(h==GET_PLAYER_CHAR)output=game.playerchar;else if(h==driver)output=game.driver;else if(h==0x5E756B51u)output=game.occupant;return 0;}uint32_t OutVal(uint32_t){return output;}bool seat_free(uint32_t,uint32_t seat){return game.free||seat!=1;}
'''
WIN=r'''
uint32_t me=0x101,player=5;int windows_guest_read=0;
namespace n{bool DoesCharExist(uint32_t){return game.exists;}bool DoesVehicleExist(uint32_t){return game.car_exists;}template<class T>T invoke(uint32_t,uint32_t){return T(game.human);}uint32_t GetCharModel(uint32_t){return game.model;}uint32_t GetCarModel(uint32_t){return game.car_model;}bool IsCharInAnyCar(uint32_t){return game.in_car;}using Vehicle=uint32_t;bool handler(uint32_t){return true;}uint32_t GetPlayerId(){return game.player;}uint32_t GetPlayerChar(uint32_t){return game.playerchar;}uint32_t StoreCarCharIsInNoSave(uint32_t){return game.car;}bool IsCarPassengerSeatFree(uint32_t,uint32_t seat){return game.free||seat!=1;}uint32_t GetCharInCarPassengerSeat(uint32_t,uint32_t){return game.occupant;}}
bool windows_ambient_ped_readers_ready(){return true;}bool windows_ambient_car_readers_ready(){return true;}Pose windows_ambient_sample_pose(int,bool car){return car?game.vehicle:game.pose;}bool driver_attached(Avatar& a){return game.in_car&&game.car==a.car&&game.driver==a.ped;}
'''
MAIN=r'''
int main(){auto now=Clock::now();auto& a=avatars[0];auto& r=client.peers[0];auto& body=client.body;
 auto source=[&]{r={};r.id=2;r.goal={100,100,5,0};r.seen=now;body={};body.id=body.owner=2;body.kind=WorldPlayer;body.op=WorldSpawn;body.model=123;body.health=100;body.x=100;body.y=100;body.z=5;body.seen=now;};
 @LAMBDAS@
 auto birth=[&]{game={};a={};avatars[1]={};avatars[1].id=0;avatars[1].ped=0;client.peers[1]={};client.body2={};own={100,100,5,0,1,0,0,17};seats={1,17,3,0};ped_frame_cut={};car_frame_cut={};ped_loads=car_loads=ped_checks=car_checks=0;source();assert(a.ped_birth.birth(2,a.ped,a.model,0,cut(false,false),cut(false),game.pose,a.current,now));};
 birth();assert(peer_ped_covered(a.ped)); // genuine nearby on-foot partner
 now+=100ms;r.seen=body.seen=now;game.pose.x+=3;a.current.x+=3;r.goal.x+=3;body.x+=3;assert(peer_ped_covered(a.ped));
 game.ped_pool++;assert(!peer_ped_covered(a.ped));game.ped_pool--;assert(!peer_ped_covered(a.ped)); // recycled-looking handle does not reacquire
 birth();now+=251ms;r.seen=body.seen=now;assert(!peer_ped_covered(a.ped));
 birth();game.human=true;assert(!peer_ped_covered(a.ped));birth();game.model++;assert(!peer_ped_covered(a.ped));birth();r.id=9;assert(!peer_ped_covered(a.ped));
 birth();assert(!a.ped_birth.birth(2,a.ped,a.model,0,cut(false),cut(false),game.pose,a.current,now));assert(!peer_ped_covered(a.ped)); // returned existing handle
 auto named=[&]{birth();a.car=0x301;game.in_car=true;r.goal.car=1;r.goal.owner=r.id;r.goal.vehicle=17;r.named_vehicle_seen=true;body.state=64;add_driver_seat_map(body,{1,17,3,0});assert(a.car_birth.birth(2,a.car,game.car_model,a.car_serial,cut(true,false),cut(true),game.vehicle,a.current,now));};
 named();assert(peer_ped_covered(a.ped)&&peer_car_covered(a.car));
 now+=100ms;r.seen=body.seen=now;game.pose.x+=4;game.vehicle.x+=4;a.current.x+=4;r.goal.x+=4;body.x+=4;assert(peer_car_covered(a.car)&&peer_ped_covered(a.ped));
 game.driver=0x202;assert(!peer_car_covered(a.car)&&!peer_ped_covered(a.ped));
 named();game.car_pool++;assert(!peer_car_covered(a.car));game.car_pool--;assert(!peer_car_covered(a.car));
 named();a.car_borrowed=true;assert(!peer_car_covered(a.car));
 named();r.goal.vehicle=18;assert(!peer_car_covered(a.car));
 named();a.car_serial=18;r.goal.vehicle=18;add_driver_seat_map(body,{1,18,3,0});assert(!peer_car_covered(a.car));
 named();game.stable=false;assert(!peer_car_covered(a.car));
 // Actual host owns driver car; guest passenger identity is independent.
 auto localPassenger=[&]{birth();game.in_car=true;game.driver=0x101;r.goal.car=1;r.goal.owner=client.identity();r.goal.vehicle=17;r.goal.seat=2;r.named_vehicle_seen=true;body.state=64;};
 localPassenger();assert(own.owner==0&&peer_ped_covered(a.ped));
 for(int i=0;i<20;++i)assert(peer_ped_covered(a.ped));assert(ped_loads==1&&car_loads==1&&ped_checks>20&&car_checks>20); // cached immutable cut, no blind freshness
 localPassenger();game.driver=0x999;assert(!peer_ped_covered(a.ped));localPassenger();game.playerchar=0x999;assert(!peer_ped_covered(a.ped));localPassenger();game.occupant=0x999;assert(!peer_ped_covered(a.ped));localPassenger();game.free=true;assert(!peer_ped_covered(a.ped));localPassenger();game.capacity=2;assert(!peer_ped_covered(a.ped));localPassenger();r.goal.vehicle=18;assert(!peer_ped_covered(a.ped));localPassenger();seats.blocked=2;assert(!peer_ped_covered(a.ped));localPassenger();r.seen-=601ms;assert(!peer_ped_covered(a.ped));localPassenger();client.peers[1]=r;client.peers[1].id=9;assert(!peer_ped_covered(a.ped));
 // A different remote driver must possess its *own* current named birth.
 auto remotePassenger=[&]{named();auto& b=avatars[1];b={};b.id=3;b.ped=0x401;const auto before=cut(false);game.second=true;assert(b.ped_birth.birth(3,b.ped,b.model,0,before,cut(false),game.pose,b.current,now));client.peers[1]=r;client.peers[1].id=3;client.peers[1].goal.seat=2;client.body2=body;client.body2.id=client.body2.owner=3;client.body2.state=64;client.body2.flags=client.body2.target=0;game.occupant=b.ped;};
 remotePassenger();assert(peer_ped_covered(avatars[1].ped)&&peer_car_covered(a.car));
 remotePassenger();a.car_borrowed=true;assert(!peer_ped_covered(avatars[1].ped));remotePassenger();a.car_birth.clear();assert(!peer_ped_covered(avatars[1].ped));remotePassenger();game.occupant=0x201;assert(!peer_ped_covered(avatars[1].ped));remotePassenger();r.seen-=601ms;assert(!peer_ped_covered(avatars[1].ped));remotePassenger();game.car_pool++;assert(!peer_ped_covered(avatars[1].ped));

}
'''
for label,path,mock in [('Mac','game-adapters/liberty-pro-max/llmp_native_frame.inc',MAC),('Windows','game-client/native_crossplay.inc',WIN)]:
 s=(R/path).read_text();i=s.index('HostPeerFrameCut ped_frame_cut,car_frame_cut;');j=s.index('for(size_t i=0;i<avatars.size();++i){observe_peer_ped(',i)
 with tempfile.TemporaryDirectory() as d:
  p=pathlib.Path(d)/'fixture.cpp';p.write_text(COMMON+mock+MAIN.replace('@LAMBDAS@',s[i:j]));exe=p.with_suffix('')
  subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-I'+str(R/'game-adapters/liberty-pro-max'),str(p),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
 print(label,'genuine foot+named driver+local/remote donor passenger coverage; recycled, stale, borrowed, wrong seat/generation refused; one immutable load per kind over 21 classifications PASS')
