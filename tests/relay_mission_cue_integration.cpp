// SPDX-License-Identifier: GPL-3.0-only
// Run against an isolated LLN3 relay on 127.0.0.1; no game process needed.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){
 if(argc!=2)return 2;
 const unsigned port=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));
 Client host,guest;Pose first{10,10,5,0},second{15,15,5,0};
 auto until=[&](auto tick,auto check){
  auto deadline=Clock::now()+std::chrono::seconds(5);
  while(Clock::now()<deadline){auto now=Clock::now();tick(now);if(check(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(25));}
  return false;
 };
 auto host_only=[&](auto now){host.tick(first,now,"127.0.0.1",port);host.send_story_sample(false,now);host.send_mission_cue(MissionCue::Playing,now);};
 assert(until(host_only,[&](auto now){return host.connected(now)&&host.story(now).id==host.identity()&&host.observed_host_mission_cue(now)==2;}));
 auto both=[&](auto now,MissionCue cue){
  host.tick(first,now,"127.0.0.1",port);host.send_story_sample(false,now);host.send_mission_cue(cue,now);
  guest.tick(second,now,"127.0.0.1",port);guest.send_story_sample(false,now);guest.send_mission_cue(MissionCue::Idle,now);
 };
 assert(until([&](auto now){both(now,MissionCue::Playing);},[&](auto now){return guest.connected(now)&&guest.story(now).id==host.identity()&&guest.observed_host_mission_cue(now)==2;}));
 assert(until([&](auto now){both(now,MissionCue::Idle);},[&](auto now){return guest.observed_host_mission_cue(now)==1;}));
 std::cout<<"Host-only presentation cue observed by real guest Client, playing -> idle (no game state modified)\n";
}
