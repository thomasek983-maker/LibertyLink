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
 MissionResultObservation observation;
 HostStoryState s{5,3,true,t};
 observation.observe("roman1",1,t);assert(!observation.current(s,t).status);
 observation.frame(6,s,true,true,t,1);observation.observe("roman1",1,t);assert(!observation.current(s,t).status);
 observation.frame(5,s,true,true,t,1);
 observation.observe("unknown",1,t);observation.observe("roman2",2,t);assert(!observation.current(s,t).status);
 observation.observe("ROMAN1",1,t);assert(observation.current(s,t).status==1);
 observation.observe("roman1",2,t);assert(observation.current(s,t).status==1);assert(observation.terminal(s)&&observation.publication(s,t+std::chrono::seconds(10)).status==1);
 HostStoryState idle{5,4,false,t};
 observation.frame(5,idle,true,false,t,0);assert(observation.current(idle,t).status==1);
 assert(!observation.current(idle,t+std::chrono::seconds(8)).status);
 HostStoryState new_mission{5,5,true,t};observation.frame(5,new_mission,true,true,t,2);assert(!observation.current(new_mission,t).status);
 observation.frame(5,new_mission,false,true,t,2);observation.observe("roman2",1,t);assert(!observation.current(new_mission,t).status);
 Client host,guest;Pose a{10,10,5,0},g{15,15,5,0};
 auto until=[&](auto tick,auto check){auto deadline=Clock::now()+std::chrono::seconds(6);while(Clock::now()<deadline){auto now=Clock::now();tick(now);if(check(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(25));}return false;};
 auto host_only=[&](auto now){host.tick(a,now,"127.0.0.1",port);host.send_story_sample(true,now);};
 assert(until(host_only,[&](auto now){auto h=host.story(now);return host.connected(now)&&h.id==host.identity()&&h.active;}));
 auto both=[&](auto now,bool active){host.tick(a,now,"127.0.0.1",port);host.send_story_sample(active,now);guest.tick(g,now,"127.0.0.1",port);guest.send_story_sample(false,now);guest.send_mission_result({},now);};
 assert(until([&](auto now){both(now,true);},[&](auto now){return guest.connected(now)&&guest.story(now).id==host.identity()&&guest.story(now).active;}));
 auto h=host.story(Clock::now());const auto e=h.epoch;
 MissionResult event{host.identity(),e,1,1,1,Clock::now()};
 assert(until([&](auto now){both(now,false);},[&](auto now){return !host.story(now).active&&host.story(now).epoch!=e&&!guest.story(now).active;}));
 assert(until([&](auto now){both(now,false);host.send_mission_result(event,now);},[&](auto now){auto v=guest.mission_result(now);return v.status==1&&v.id==host.identity()&&v.epoch==e&&v.candidate==1;}));
 event.status=2;event.seq=2;
 assert(until([&](auto now){both(now,true);host.send_mission_result(event,now);},[&](auto now){return guest.story(now).active&&guest.story(now).epoch!=e&&!guest.mission_result(now).status;}));
 const auto next=host.story(Clock::now()).epoch;event.epoch=next;event.candidate=2;
 assert(until([&](auto now){both(now,true);host.send_mission_result(event,now);},[&](auto now){auto v=guest.mission_result(now);return v.status==2&&v.candidate==2&&v.epoch==next;}));
 std::cout<<"Explicit result observer, real C++ -> Go -> C++ post-transition delivery and attempt rollover passed\n";
}
