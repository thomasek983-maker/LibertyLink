// SPDX-License-Identifier: GPL-3.0-only
// The 27 Dec crossplay failure: a driver whose car was not one of twelve models
// stayed standing at the kerb for the other player.
#include "../game-adapters/liberty-pro-max/llmp_local_driver.h"
#include "../game-adapters/liberty-pro-max/llmp_menu.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <set>
using namespace llmp_native;using namespace std::chrono_literals;
int main(){
 std::set<uint32_t> wire;
 for(const char* name:{"admiral","buffalo","cognoscenti","sabregt","turismo","nrg900","sanchez","faggio","bus","maverick","dinghy","packer","mule","stretch","police2"}){
  const uint32_t model=model_hash(name),id=car_id(model);assert(id&&car_hash(id)==model&&vehicle_wire_id(id)&&wire.insert(id).second);
  LocalDriverOps ops{[](uint32_t){return true;},[](uint32_t){return 7u;},[](uint32_t){return true;},[](uint32_t){return false;},[](uint32_t){return 1u;},[&](uint32_t){return model;},[](uint32_t){return Pose{10,20,3,90};}};
  auto c=read_local_driver(true,1,ops);assert(c.reportable&&c.pose.car==id&&c.handle==7);
  c.pose.owner=42;const auto b=packet(42,1,c.pose);assert(get32(b,36)==id);
  // Passenger seats of that car survive the four-bit field.
  WorldEntity self{};self.kind=WorldPlayer;self.op=WorldSpawn;self.id=self.owner=42;self.model=1;const auto now=Clock::now();self.seen=now;
  const uint32_t serial=5;c.pose.vehicle=serial;
  add_driver_seat_map(self,{id,serial,3,2});const auto m=driver_seat_map(&self,c.pose,now);
  assert(m.kind==id&&m.serial==serial&&m.count==3&&driver_seat_available(m,0,true)&&!driver_seat_available(m,1,true)&&driver_seat_available(m,2,true));
  // Pose and metadata cross on the way: never credited to another car, also not
  // to another car of the same model; an unnamed unlisted car has no seat map.
  {Pose other=c.pose;other.vehicle=6;assert(!driver_seat_map(&self,other,now).kind);other.vehicle=0;assert(bool(driver_seat_map(&self,other,now).kind)==(id<=car_models.size()));}
  for(const char* swap:{"futo","cognoscenti","sabregt","packer"})if(model_hash(swap)!=model){Pose other=c.pose;other.car=car_id(model_hash(swap));other.vehicle=6;assert(!driver_seat_map(&self,other,now).kind);}
 }
 // The pose names the car before the seats are read; both use one number.
 {DriverSeatPublisher pub;const auto open=[](unsigned){return false;};const auto sabre=model_hash("sabregt");
  const auto a=pub.enter(7,sabre);assert(a&&pub.observe(7,sabre,3,open).serial==a&&pub.enter(7,sabre)==a);
  assert(!pub.observe(0,0,0,open).kind&&pub.enter(7,sabre)==a);              // a failed read is not a new car
  const auto b=pub.enter(8,sabre);assert(b&&b!=a&&!pub.observe(7,sabre,3,open).kind); // same model, other car
  assert(!pub.enter(0,0)&&pub.enter(8,sabre)!=b);}                           // left and boarded again
 for(uint32_t bad:{13u,15u,255u,65535u}){Pose p{1,1,1,0,bad,1,0};assert(!valid(p)&&!car_hash(bad));}
 // A passenger of an unnamed vehicle still travels; a dead or falling body does not.
 {const auto now=Clock::now();WorldEntity e{};e.kind=WorldPlayer;e.op=WorldSpawn;e.id=e.owner=9;e.model=1;e.x=50;e.vx=20;e.seen=now;Pose g{50,0,0,0};
  e.state=64;auto p=remote_motion_plan(g,e,now,now,false,9);assert(p.follow_pose&&p.mode==RemoteMotion::Idle);
  for(uint16_t s:{uint16_t(16),uint16_t(128),uint16_t(64|128)}){e.state=s;assert(!remote_motion_plan(g,e,now,now,false,9).follow_pose);}}
 // 1 km at 25 m/s, 60 fps, packets every 50-110 ms with jitter: no stop and go.
 {RemotePoseTrack t;Pose shown{0,0,0,0},goal=shown;auto now=Clock::time_point{}+10s,sent=now;auto next=now;float least=1e9f,most=0,worst=0;unsigned k=0;
  const uint32_t car=car_id(model_hash("sabregt"));
  for(int f=0;f<60*40;++f){now+=16667us;const float truth=25.f*std::chrono::duration<float>(now.time_since_epoch()-10s).count();
   if(now>=next){goal={truth,0,0,0,car,1,0};sent=now;next=now+std::chrono::milliseconds(50+(k++*37)%61);}
   if(!goal.car)continue;const Pose was=shown;shown=t.step(shown,goal,sent,now);
   if(f>120){const float v=(shown.x-was.x)/.016667f;least=std::min(least,v);most=std::max(most,v);worst=std::max(worst,std::abs(truth-shown.x));}}
  assert(shown.x>950&&least>17.f&&most<33.f&&worst<2.f);
  // Loss: carries on for a quarter of a second at most, then waits.
  const float at=shown.x;for(int f=0;f<60;++f){now+=16667us;shown=t.step(shown,goal,sent,now);}assert(shown.x-at<9.f&&shown.x>=at-1.f);
  // Teleport is taken at once, without a streak across the map.
  sent=now;goal.x+=500;shown=t.step(shown,goal,sent,now);assert(shown.x==goal.x);}
 // Windows 1.2.0.59 has no 0x01399789; its own hash must be used, not "unsafe".
 assert(interior_scene_native([](uint32_t h){return h==0x01399789u;})==0x01399789u&&interior_scene_native([](uint32_t h){return h==0x61DA102Eu;})==0x61DA102Eu);
 // The status never calls an acknowledged connection a shared world.
 {const auto now=Clock::now();SharedWorldStatus w{};w.at=now;assert(shared_world_detail(w,true,now,false).starts_with("OFF"));w.enabled=true;
  assert(shared_world_detail(w,false,now,false).starts_with("Waiting")&&shared_world_detail(w,true,now,false).starts_with("Host not known"));
  w.guest=true;assert(shared_world_detail(w,true,now,false)=="GUEST / no host world received yet");
  guest_world_readback(w,true,std::nullopt,{},{});assert(shared_world_detail(w,true,now,false)=="GUEST / held cut, current unverified"&&w.shown==0&&w.offered==0);
  HostWorldCoverage cover{};cover.records.resize(2);auto& ped=cover.records[0];ped.id=1;ped.owner=5;ped.kind=WorldPed;ped.model=7;ped.flags=world_host_visual_ped;ped.x=2;
  auto& car=cover.records[1];car.id=2;car.owner=5;car.kind=WorldVehicle;car.model=8;car.x=6;
  auto stale=car;stale.x=5; // a stale/mismatched record and a skipped car tick earn no credit
  guest_world_readback(w,true,cover,{ped},{stale});assert(w.current_cut&&w.shown==1&&w.offered==2);
  assert(shared_world_detail(w,true,now,false)=="GUEST / readback 1/2 partial; density no req");
  assert(shared_world_detail(w,true,now,true)=="HOST / overeno 1/2 cast; hustota bez poz.");
  guest_world_readback(w,true,cover,{ped,ped},{});assert(w.shown==1); // duplicated proof and absent car cannot inflate
  guest_world_readback(w,true,cover,{ped},{car});assert(w.shown==2&&shared_world_detail(w,true,now,false)=="GUEST / readback 2/2; density no req");
  cover.region.omitted=1;guest_world_readback(w,true,cover,{ped},{car});assert(w.omitted&&shared_world_detail(w,true,now,false).find("partial")!=std::string::npos);
  w.thinned=true;assert(shared_world_detail(w,true,now,false).find("density request")!=std::string::npos);
  guest_world_readback(w,false,cover,{ped},{car});assert(!w.confirmed&&!w.current_cut&&!w.shown&&!w.offered);
  w.host=true;w.confirmed=false;w.cut="limit";assert(shared_world_detail(w,true,now,false)=="HOST / not confirmed (limit)");
  w.confirmed=true;w.sent_peds=2;w.sent_cars=3;assert(shared_world_detail(w,true,now,false)=="HOST / relay ack, 2 peds, 3 cars");}
 std::puts("every vehicle model on the wire, seats, unnamed vehicles, steady 1 km follow PASS");
}
