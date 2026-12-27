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
  const uint32_t serial=5u<<16|seat_model_tag(id);
  add_driver_seat_map(self,{id,serial,3,2});const auto m=driver_seat_map(&self,c.pose,now);
  assert(m.kind==id&&m.serial==serial&&m.count==3&&driver_seat_available(m,0,true)&&!driver_seat_available(m,1,true)&&driver_seat_available(m,2,true));
  // Pose and metadata cross on the way: never credited to another car.
  for(const char* swap:{"futo","cognoscenti","sabregt","packer"})if(model_hash(swap)!=model){Pose other=c.pose;other.car=car_id(model_hash(swap));assert(!driver_seat_map(&self,other,now).kind);}
 }
 {DriverSeatPublisher pub;const auto open=[](unsigned){return false;};const auto a=pub.observe(7,model_hash("sabregt"),3,open),b=pub.observe(8,model_hash("cognoscenti"),3,open),c=pub.observe(8,model_hash("cognoscenti"),3,open),d=pub.observe(9,3,3,open);
  assert((a.serial&0xffffu)==seat_model_tag(model_hash("sabregt"))&&int32_t(b.serial-a.serial)>0&&c.serial==b.serial&&int32_t(d.serial-b.serial)>0);}
 {std::set<uint32_t> tags;size_t n=0;for(const char* name:{"admiral","airtug","ambulance","banshee","benson","biff","blista","bobcat","boxville","buccaneer","burrito","burrito2","bus","cabby","cavalcade","chavos","cognoscenti","comet","coquette","df8","dilettante","dukes","e109","emperor","emperor2","esperanto","faction","fbi","feltzer","feroci","feroci2","firetruk","flatbed","fortune","forklift","futo","fxt","habanero","hakumai","huntley","infernus","ingot","intruder","landstalker","lokus","manana","marbella","merit","minivan","moonbeam","mrtasty","mule","noose","nstockade","oracle","packer","patriot","perennial","perennial2","peyote","phantom","pinnacle","pmp600","police","police2","polpatriot","pony","premier","pres","primo","pstockade","rancher","rebla","ripley","romero","rom","ruiner","sabre","sabre2","sabregt","schafter","sentinel","solair","speedo","stalion","steed","stockade","stratum","stretch","sultan","sultanrs","supergt","taxi","taxi2","trash","turismo","uranus","vigero","vigero2","vincent","virgo","voodoo","washington","willard","yankee","bobber","faggio","hellfury","nrg900","pcj","sanchez","zombieb","annihilator","maverick","polmav","tourmav","dinghy","jetmax","marquis","predator","reefer","squalo","tuga","tropic"}){tags.insert(seat_model_tag(model_hash(name)));++n;}assert(tags.size()==n);}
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
  w.confirmed=true;w.shown=3;w.offered=9;assert(shared_world_detail(w,true,now,false)=="GUEST / showing 3 of 9, own traffic on");
  w.host=true;w.confirmed=false;w.cut="limit";assert(shared_world_detail(w,true,now,false)=="HOST / not confirmed (limit)");}
 std::puts("every vehicle model on the wire, seats, unnamed vehicles, steady 1 km follow PASS");
}
