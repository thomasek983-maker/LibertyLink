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
 auto t=Clock::now();
 MissionRouteObservation local;
 local.observe("unknown",17,true);assert(!local.current(1,true));
 local.observe("ROMAN1",42,true);assert(local.current(1,true)==42);assert(!local.current(2,true));
 local.observe("roman1",42,false);assert(!local.current(1,true));
 local.observe("roman1",42,true);assert(!local.current(1,false));assert(!local.current(1,true));
 HostStoryState s{5,3,true,t};HostMissionRoute state{},first{};
 auto b=mission_route_sample(5,3,7,true,{21,22,6,0});std::memcpy(b.data(),"LLS6DN00",8);
 assert(parse_mission_route(b.data(),b.size(),first));assert(accept_mission_route(state,first,s,t));
 auto wrong=first;wrong.pose.x=999;assert(!accept_mission_route(state,wrong,s,t));
 wrong=first;wrong.epoch=2;assert(!accept_mission_route(state,wrong,s,t));
 wrong=first;wrong.revision=6;assert(!accept_mission_route(state,wrong,s,t));
 b[25]=1;assert(!parse_mission_route(b.data(),b.size(),wrong));b[25]=0;
 Client host,guest;Pose a{10,10,5,0},g{15,15,5,0},dest{50,60,8,0};
 auto until=[&](auto tick,auto check){auto deadline=Clock::now()+std::chrono::seconds(6);while(Clock::now()<deadline){auto now=Clock::now();tick(now);if(check(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(25));}return false;};
 auto host_only=[&](auto now){host.tick(a,now,"127.0.0.1",port);host.send_story_sample(true,now);};
 assert(until(host_only,[&](auto now){auto h=host.story(now);return host.connected(now)&&h.id==host.identity()&&h.active;}));
 auto both=[&](auto now,bool active){host.tick(a,now,"127.0.0.1",port);host.send_story_sample(active,now);guest.tick(g,now,"127.0.0.1",port);guest.send_story_sample(false,now);};
 assert(until([&](auto now){both(now,true);},[&](auto now){return guest.connected(now)&&guest.story(now).id==host.identity()&&guest.story(now).active;}));
 auto publish=[&](auto now,bool present){both(now,true);host.send_mission_route(present,dest,now);guest.send_mission_route(true,{999,999,1,0},now);};
 assert(until([&](auto now){publish(now,true);},[&](auto now){auto v=guest.mission_route(now);return v.present&&v.id==host.identity()&&v.pose.x==50;}));
 dest.x=75;
 assert(until([&](auto now){publish(now,true);},[&](auto now){return guest.mission_route(now).present&&guest.mission_route(now).pose.x==75;}));
 assert(until([&](auto now){publish(now,false);},[&](auto now){auto v=guest.mission_route(now);return !v.present&&v.revision>0;}));
 assert(until([&](auto now){publish(now,true);},[&](auto now){return guest.mission_route(now).present;}));
 const auto epoch=guest.story(Clock::now()).epoch;
 assert(until([&](auto now){both(now,false);},[&](auto now){return guest.story(now).id==host.identity()&&!guest.story(now).active&&guest.story(now).epoch!=epoch&&!guest.mission_route(now).present;}));
 std::cout<<"Mission route observer, actual C++ -> Go -> C++ route publish/update/clear/epoch teardown passed\n";
}

