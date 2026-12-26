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

 Client host,guest;Pose driver{10,10,5,0,2},foot{15,15,5,0};
 auto until=[&](auto tick,auto check){auto deadline=Clock::now()+std::chrono::seconds(6);while(Clock::now()<deadline){auto t=Clock::now();tick(t);if(check(t))return true;std::this_thread::sleep_for(std::chrono::milliseconds(25));}return false;};
 auto host_tick=[&](auto t,DriverSeatMap map){host.tick(driver,t,"127.0.0.1",port);host.send_story_sample(true,t);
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
 // The owner exits, then drives the same model again without seat-map
 // metadata (legacy/fresh connection gap). Keep sending the stale guest pose.
 // This must not reboard until the guest genuinely leaves the old owner.
 const auto previous_driver=driver;
 driver=foot;
 assert(until([&](auto t){both(t,{},good);},[&](auto){return host.acknowledged.car==0&&guest.acknowledged.seat==0;}));
 driver=previous_driver;
 assert(until([&](auto t){both(t,{},good);},[&](auto){return host.acknowledged.car==2;}));
 const auto exit_ack=guest.acknowledged_at;
 assert(until([&](auto t){both(t,{},good);},[&](auto){return guest.acknowledged_at>exit_ack;}));
 assert(guest.acknowledged.seat==0);
 assert(until([&](auto t){both(t,{},foot);},[&](auto){return guest.acknowledged.x==foot.x&&guest.acknowledged.seat==0;}));
 assert(until([&](auto t){both(t,{},good);},[&](auto){return guest.acknowledged.seat==2;}));
 std::cout<<"Owner's scripted passenger seat rejection, free seat, vehicle replacement, orphan retirement and reboarding passed over real C++/Go UDP\n";
}
