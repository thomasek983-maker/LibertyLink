// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){
 if(argc!=2)return 2;
 const unsigned port=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));
 auto now=Clock::now();
 DriverSeatPublisher pub;
 auto first=pub.observe(0x10,2,3,[](unsigned seat){return seat==0;});
 assert(first.serial&&first.blocked==1&&first.count==3);
 assert(!driver_seat_available(first,0,true)&&driver_seat_available(first,1,true)&&!driver_seat_available(first,3,true));
 const auto steady=pub.observe(0x10,2,3,[](unsigned){return false;});assert(steady.serial==first.serial);
 const auto second=pub.observe(0x20,2,3,[](unsigned seat){return seat==0;});assert(second.serial!=first.serial);
 pub.observe(0,0,0,[](unsigned){return false;});assert(pub.observe(0x20,2,3,[](unsigned){return false;}).serial!=second.serial);
 assert(!driver_seat_available({},0,true)&&driver_seat_available({},0,false));
 WorldEntity self{};self.id=self.owner=1;self.kind=WorldPlayer;self.op=WorldSpawn;self.model=100;self.seen=now;add_driver_seat_map(self,first);
 Pose carpose{10,10,5,0,2};assert(driver_seat_map(&self,carpose,now).serial==first.serial);
 assert(!driver_seat_map(&self,carpose,now+std::chrono::seconds(2)).serial);
 std::array<uint8_t,world_record_size> record{};encode_world_record(record.data(),self);WorldEntity decoded{};assert(decode_world_record(record.data(),decoded));decoded.seen=now;
 assert(driver_seat_map(&decoded,carpose,now).blocked==1);

 // Peers from before LLV2: serial order and the free-roam fallback still hold.
 // Named cars are covered by relay_guest_population_gate_integration and Go.
 Client host,guest;host.negotiate_extensions=guest.negotiate_extensions=false;bool story_active=true;Pose driver{10,10,5,0,2},foot{15,15,5,0};
 auto until=[&](auto tick,auto check){auto deadline=Clock::now()+std::chrono::seconds(6);while(Clock::now()<deadline){auto t=Clock::now();tick(t);if(check(t))return true;std::this_thread::sleep_for(std::chrono::milliseconds(25));}return false;};
 auto host_tick=[&](auto t,DriverSeatMap map){host.tick(driver,t,"127.0.0.1",port);host.send_story_sample(story_active,t);
  WorldEntity e{};e.id=e.owner=host.identity();e.kind=WorldPlayer;e.op=WorldSpawn;e.model=100;e.x=10;e.y=10;e.z=5;add_driver_seat_map(e,map);
  if(e.id)host.send_world({e},t);
 };
 assert(until([&](auto t){host_tick(t,first);},[&](auto t){return host.connected(t)&&host.story(t).active&&host.story(t).id==host.identity();}));
 auto both=[&](auto t,DriverSeatMap map,Pose p){host_tick(t,map);guest.tick(p,t,"127.0.0.1",port);guest.send_story_sample(false,t);};
 assert(until([&](auto t){both(t,first,foot);},[&](auto t){return guest.connected(t)&&driver_seat_map(guest.world_entity(host.identity()),driver,t).blocked==1;}));
 Pose reserved{10,10,5,0,2,host.identity(),1},good=reserved;good.seat=2;
 auto first_ack=guest.acknowledged_at;
 assert(until([&](auto t){both(t,first,reserved);},[&](auto){return guest.acknowledged_at>first_ack&&guest.acknowledged.x==reserved.x&&guest.acknowledged.seat==0;}));
 assert(until([&](auto t){both(t,first,foot);},[&](auto){return guest.acknowledged.x==foot.x&&guest.acknowledged.seat==0;}));
 assert(until([&](auto t){both(t,first,good);},[&](auto){return guest.acknowledged.seat==2&&guest.acknowledged.owner==host.identity();}));
 assert(until([&](auto t){both(t,second,good);},[&](auto t){return driver_seat_map(guest.world_entity(host.identity()),driver,t).serial==second.serial&&guest.acknowledged.seat==0;}));
 // Staying seated in the stale copy cannot re-claim the replacement vehicle.
 auto denied_at=guest.acknowledged_at;
 assert(until([&](auto t){both(t,second,good);},[&](auto){return guest.acknowledged_at>denied_at&&guest.acknowledged.seat==0;}));
 assert(until([&](auto t){both(t,second,foot);},[&](auto){return guest.acknowledged.x==foot.x&&guest.acknowledged.seat==0;}));
 assert(until([&](auto t){both(t,second,good);},[&](auto){return guest.acknowledged.seat==2;}));
 // Driver exits and re-enters the SAME model before the original seat TTL.
 // Send a newer LLW1 packet with the retired serial deliberately; the relay
 // must strip its seat extension even for a newly joining peer.
 const Pose original_driver=driver;driver=foot;
 assert(until([&](auto t){both(t,second,foot);},[&](auto){return host.acknowledged.car==0&&guest.acknowledged.car==0;}));
 driver=original_driver;
 Client late;late.negotiate_extensions=false;auto late_tick=[&](auto t,DriverSeatMap map,Pose p){both(t,map,foot);late.tick(p,t,"127.0.0.1",port);late.send_story_sample(false,t);};
 assert(until([&](auto t){late_tick(t,second,foot);},[&](auto t){auto* e=late.world_entity(host.identity());return late.connected(t)&&host.acknowledged.car==2&&e&&!(e->state&world_driver_seat_map);}));
 auto late_ack=late.acknowledged_at;
 assert(until([&](auto t){late_tick(t,second,good);},[&](auto){return late.acknowledged_at>late_ack&&late.acknowledged.x==good.x&&late.acknowledged.car==0;}));
 // This is a genuine next generation with a different scripted occupant.
 pub.observe(0,0,0,[](unsigned){return false;});
 const auto reentry=pub.observe(0x20,2,3,[](unsigned seat){return seat==1;});
 assert(reentry.serial!=second.serial&&reentry.blocked==2);
 assert(until([&](auto t){late_tick(t,reentry,good);},[&](auto t){return driver_seat_map(late.world_entity(host.identity()),driver,t).serial==reentry.serial&&late.acknowledged.car==0;}));
 assert(until([&](auto t){late_tick(t,reentry,foot);},[&](auto){return late.acknowledged.x==foot.x&&late.acknowledged.car==0;}));
 auto free=good;free.seat=3;
 assert(until([&](auto t){late_tick(t,reentry,free);},[&](auto){return late.acknowledged.seat==3&&late.acknowledged.owner==host.identity();}));
 // Public legacy fallback regression in explicit FREE ROAM: an observed
 // driver exit still retires cached passenger claims, while a genuine
 // on-foot reset permits legacy reboarding without a seat extension.
 story_active=false;
 assert(until([&](auto t){both(t,{},foot);late.tick(foot,t,"127.0.0.1",port);},[&](auto t){return !host.story(t).active&&!guest.story(t).active&&guest.acknowledged.car==0&&late.acknowledged.car==0;}));
 assert(until([&](auto t){both(t,{},good);},[&](auto){return guest.acknowledged.seat==2;}));
 driver=foot;
 assert(until([&](auto t){both(t,{},good);},[&](auto){return host.acknowledged.car==0&&guest.acknowledged.seat==0;}));
 driver=original_driver;
 assert(until([&](auto t){both(t,{},good);},[&](auto){return host.acknowledged.car==2;}));
 const auto exit_ack=guest.acknowledged_at;
 assert(until([&](auto t){both(t,{},good);},[&](auto){return guest.acknowledged_at>exit_ack;}));
 assert(guest.acknowledged.seat==0);
 assert(until([&](auto t){both(t,{},foot);},[&](auto){return guest.acknowledged.x==foot.x&&guest.acknowledged.seat==0;}));
 assert(until([&](auto t){both(t,{},good);},[&](auto){return guest.acknowledged.seat==2;}));
 std::cout<<"Owner's scripted passenger seat rejection, free seat, vehicle replacement, reboarding and same-model late reentry and legacy free-roam reset passed over real C++/Go UDP\n";
}
