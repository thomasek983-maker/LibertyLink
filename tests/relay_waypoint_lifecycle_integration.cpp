#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
using namespace std::chrono;
int main(int argc,char** argv){
 if(argc!=2)return 2;
 const unsigned port=unsigned(std::strtoul(argv[1],nullptr,10));
 // Deterministic datagram reordering after expiration or migration.
 auto t=Clock::now();HostWaypoint cache{},first{77,9,true,{10,20,3,0},{}};
 HostStoryState authority{77,1,true,t};
 assert(accept_host_waypoint(cache,first,authority,t));
 assert(!accept_host_waypoint(cache,first,authority,t+milliseconds(500))&&cache.seen==t);
 auto clear=first;clear.present=false;clear.pose={};
 assert(accept_host_waypoint(cache,clear,authority,t+seconds(3))&&!cache.present);
 assert(!accept_host_waypoint(cache,first,authority,t+seconds(4))&&!cache.present);
 first.seq++;assert(accept_host_waypoint(cache,first,authority,t+seconds(4))&&cache.present);
 authority={88,2,true,t+seconds(5)};HostWaypoint replacement{88,1,true,{40,50,3,0},{}};
 assert(accept_host_waypoint(cache,replacement,authority,t+seconds(5)));
 assert(!accept_host_waypoint(cache,first,authority,t+seconds(6))&&cache.id==88&&cache.present);
 // Exercise actual relay/client expiry, independent story authority and a
 // new host identity after the first departs. No native engine is invoked.
 Client host,guest;Pose p{10,20,3,0},marker{12,34,5,0};
 auto until=[&](auto frame,auto check){auto end=Clock::now()+seconds(6);while(Clock::now()<end){auto now=Clock::now();frame(now);if(check(now))return true;std::this_thread::sleep_for(milliseconds(25));}return false;};
 auto tick=[&](Client& c,auto now){c.tick(p,now,"127.0.0.1",port);c.send_story_sample(true,now);};
 assert(until([&](auto now){tick(host,now);},[&](auto now){return host.story(now).id==host.identity()&&host.story(now).active;}));
 const auto old=host.identity();
 auto both=[&](auto now,bool publish){tick(host,now);tick(guest,now);if(publish)host.send_waypoint(true,marker,now);guest.send_waypoint(false,{},now);};
 assert(until([&](auto now){both(now,true);},[&](auto now){return guest.waypoint(now).present&&guest.waypoint(now).pose.x==12;}));
 assert(until([&](auto now){both(now,false);},[&](auto now){return guest.story(now).id==old&&!guest.waypoint(now).present;}));
 marker.x=42;
 assert(until([&](auto now){both(now,true);},[&](auto now){return guest.waypoint(now).present&&guest.waypoint(now).pose.x==42;}));
 host.disconnect();
 // The guest is also a loopback peer in this dedicated test, so can
 // become the relay's new LAN host only after prior authority expires.
 assert(until([&](auto now){tick(guest,now);},[&](auto now){return guest.story(now).id==guest.identity()&&guest.story(now).id!=old;}));
 assert(!guest.waypoint(Clock::now()).present);
 marker.x=61;
 assert(until([&](auto now){tick(guest,now);guest.send_waypoint(true,marker,now);},[&](auto now){return guest.waypoint(now).present&&guest.waypoint(now).id==guest.identity()&&guest.waypoint(now).pose.x==61;}));
 std::cout<<"LLS2 expiry, replay denial, real Go UDP recovery and host migration passed\n";
}
