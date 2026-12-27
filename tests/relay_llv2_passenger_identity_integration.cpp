// SPDX-License-Identifier: GPL-3.0-only
// Actual native Client plus disposable Go relay; no GTA or real server.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <thread>
using namespace llmp_native;using namespace std::chrono_literals;
int main(int argc,char** argv){
 if(argc!=3)return 2;
 const unsigned port=unsigned(std::strtoul(argv[1],nullptr,10));assert(port>=1024&&port<=65535&&port!=27890&&port!=27891);
 const bool legacy=!std::strcmp(argv[2],"legacy");assert(legacy||!std::strcmp(argv[2],"named"));
 Client host,guest,observer;host.negotiate_extensions=!legacy;
 const uint32_t model=legacy?5u:0x9b909c94u;
 Pose driver{10,10,5,0,model,0,0,legacy?0u:42u},foot{15,15,5,0},seen{14,15,5,0};
 uint32_t mapserial=42;bool map=true;
 auto until=[&](auto tick,auto check){auto deadline=Clock::now()+6s;while(Clock::now()<deadline){auto now=Clock::now();tick(now);if(check(now))return true;std::this_thread::sleep_for(25ms);}return false;};
 auto tick=[&](auto now,Pose claim,bool send=true){
  host.tick(driver,now,"127.0.0.1",port);host.send_story_sample(false,now);
  WorldEntity e{};e.id=e.owner=host.identity();e.kind=WorldPlayer;e.op=WorldSpawn;e.model=100;e.x=10;e.y=10;e.z=5;
  if(map&&driver.car)add_driver_seat_map(e,{model,mapserial,3,1});
  if(e.id)host.send_world({e},now);
  if(send){guest.tick(claim,now,"127.0.0.1",port);guest.send_story_sample(false,now);}
  observer.tick(seen,now,"127.0.0.1",port);observer.send_story_sample(false,now);
 };
 auto peer=[&](uint64_t id)->Remote{for(auto r:observer.peers)if(r.id==id)return r;return {};};
 assert(until([&](auto now){tick(now,foot);},[&](auto now){auto h=peer(host.identity());return host.connected(now)&&guest.vehicle_identity_ready(now)&&observer.vehicle_identity_ready(now)&&h.id&&h.goal.car==model&&h.goal.vehicle==driver.vehicle&&(legacy||host.vehicle_identity_ready(now))&&driver_seat_map(guest.world_entity(host.identity()),driver,now).serial==42;}));
 auto claim=[&](uint32_t gen,uint32_t kind,uint32_t seat=2){return Pose{10,10,5,0,kind,host.identity(),seat,gen};};
 auto expect=[&](Pose value,bool accepted){
  const auto before=guest.acknowledged_at;const auto initial=peer(guest.identity()).seq;
  const bool result=until([&](auto now){tick(now,value);},[&](auto){auto r=peer(guest.identity());return guest.acknowledged_at>before&&r.id&&int32_t(r.seq-initial)>0&&r.goal.x==value.x&&r.goal.car==(accepted?value.car:0)&&r.goal.seat==(accepted?value.seat:0)&&r.goal.vehicle==(accepted?value.vehicle:0)&&guest.acknowledged.car==(accepted?value.car:0)&&guest.acknowledged.seat==(accepted?value.seat:0);});
  if(!result){const auto r=peer(guest.identity());std::fprintf(stderr,"claim generation %u expected %s: relay ack car=%u seat=%u; observer car=%u seat=%u generation=%u\n",value.vehicle,accepted?"accepted":"refused",guest.acknowledged.car,guest.acknowledged.seat,r.goal.car,r.goal.seat,r.goal.vehicle);}
  assert(result);
 };
 if(legacy){
  // Foreign nonzero generation of a named passenger cannot be proven by
  // a genuinely legacy driver; then a valid gen=0 is not locked out.
  expect(claim(41,model),false);
  expect(claim(0,model),true);
  expect(foot,false);
  // Same rule when legacy map is absent (free room itself remains valid).
  map=false;
  assert(until([&](auto now){tick(now,foot);},[&](auto now){return !driver_seat_map(guest.world_entity(host.identity()),driver,now).kind;}));
  expect(claim(99,model),false);
  expect(claim(0,model),true);
  puts("Legacy donor refuses unprovable named generation; gen0 accepted with/without seat map PASS");
  return 0;
 }
 // Delayed very first named passenger claims and wrong same-generation
 // folded model. Correct first-time claim is allowed without mandatory foot
 // for old/zero generation, while wrong model needs real foot reset.
 expect(claim(41,model),false);expect(claim(0,model),false);expect(claim(42,model),true);
 expect(foot,false);
 expect(claim(42,0x9b919c95u),false);expect(foot,false);expect(claim(42,model),true);
 // Old accepted passenger remains unchanged in input; host changes same model
 // generation and map is withheld. Observer must see same-sequence revocation.
 map=false;driver.vehicle=43;
 assert(until([&](auto now){tick(now,foot,false);},[&](auto){auto h=peer(host.identity()),g=peer(guest.identity());return h.goal.vehicle==43&&g.id&&g.goal.car==0&&g.goal.seat==0&&g.goal.vehicle==0;}));
 map=true;mapserial=43;
 assert(until([&](auto now){tick(now,claim(42,model));},[&](auto now){return driver_seat_map(guest.world_entity(host.identity()),driver,now).serial==43&&guest.acknowledged.car==0;}));
 expect(claim(43,model),false);expect(foot,false);expect(claim(43,model),true);
 // Fresh guest disconnect/reconnect gets new peer identity and cannot use
 // previous generation even on its first post-reconnect claim.
 auto oldid=guest.identity();guest.disconnect();
 assert(until([&](auto now){tick(now,foot);},[&](auto now){return guest.identity()!=oldid&&guest.vehicle_identity_ready(now);}));
 expect(claim(42,model),false);
 // Old cached prior guest may still occupy seat2 until TTL: use different free seat.
 expect(claim(43,model,3),true);
 puts("Named first-time stale/zero/wrong-model, cached generation retirement, fresh reconnect PASS");
}
