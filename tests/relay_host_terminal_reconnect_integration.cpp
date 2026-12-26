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
 Client host,guest;Pose hp{10,10,5,0},gp{15,15,5,0};
 auto& obs=mission_result_observation();obs={};
 MissionActor a{17,42,ActorPed,uint8_t(ActorAlive|ActorVisual|ActorCombat),1,100,{12,20,3,0}};
 SceneCamera camera{0,0,0,1,{10,20,3,0,0,0,45},{}};
 auto tick_host=[&](auto now,bool active){
  host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(active,now);
  host.send_mission_candidate(active?1:0,now);
  const auto h=host.story(now);obs.frame(host.identity(),h,host.connected(now),active,now,active?1:0);
  host.send_mission_result(obs.publication(h,now),now);
  if(active){host.send_mission_actors({a},now);host.send_mission_route(true,hp,now);host.send_scene_camera(camera,now);}
 };
 auto tick_guest=[&](auto now){guest.tick(gp,now,"127.0.0.1",port);guest.send_story_sample(false,now);guest.send_mission_candidate(0,now);guest.send_mission_result({},now);guest.send_mission_actors({},now);guest.send_mission_route(false,{},now);guest.send_scene_camera({},now);};
 auto until=[&](auto tick,auto check){auto end=Clock::now()+std::chrono::seconds(7);while(Clock::now()<end){auto t=Clock::now();tick(t);if(check(t))return true;std::this_thread::sleep_for(std::chrono::milliseconds(25));}return false;};
 assert(until([&](auto now){tick_host(now,true);},[&](auto now){return host.connected(now)&&host.story(now).id==host.identity()&&host.story(now).active&&host.observed_host_mission(now)==1;}));
 const uint64_t old_id=host.identity();const auto old_epoch=host.story(Clock::now()).epoch;
 obs.observe("roman1",2,Clock::now());assert(host.terminal_attempt(Clock::now()));
 // Transport re-created without any observed inactive original game frame.
 // The local game remains in the same terminal mission state throughout.
 host.disconnect();
 obs.frame(0,{},false,true,Clock::now(),1);
 assert(until([&](auto now){tick_host(now,true);},[&](auto now){return host.connected(now)&&host.identity()!=old_id&&host.story(now).id==host.identity()&&host.story(now).active&&host.story(now).epoch!=old_epoch;}));
 if(!host.terminal_attempt(Clock::now())){std::cerr<<"terminal mission reopened by transport reconnect without an inactive game observation\n";return 1;}
 const auto rejoined=host.story(Clock::now());
 assert(obs.local_attempt_terminal()&&!obs.publication(rejoined,Clock::now()).status);
 obs.frame(host.identity(),rejoined,true,false,Clock::now(),0,false);
 assert(obs.local_attempt_terminal()&&host.terminal_attempt(Clock::now()));
 // A late guest sees no new result fabricated from the old attempt and
 // receives no fresh actors/route/camera while the host hold is active.
 assert(until([&](auto now){tick_host(now,true);tick_guest(now);},[&](auto now){return guest.connected(now)&&guest.story(now).id==host.identity()&&guest.observed_host_mission(now)==1;}));
 auto settle=Clock::now()+std::chrono::milliseconds(750);
 while(Clock::now()<settle){auto t=Clock::now();tick_host(t,true);tick_guest(t);assert(host.terminal_attempt(t));assert(!guest.mission_result(t).status&&guest.mission_actors(t).actors.empty()&&!guest.mission_route(t).present&&!guest.scene_camera(t).candidate);std::this_thread::sleep_for(std::chrono::milliseconds(25));}
 // Actual original game's real inactive observation and subsequent active
 // transition may now legitimately open a new attempt.
 assert(until([&](auto now){tick_host(now,false);},[&](auto now){return !host.story(now).active;}));
 const auto inactive_epoch=host.story(Clock::now()).epoch;
 assert(until([&](auto now){tick_host(now,true);},[&](auto now){return host.story(now).active&&host.story(now).epoch!=inactive_epoch&&!host.terminal_attempt(now);}));
 assert(until([&](auto now){tick_host(now,true);tick_guest(now);},[&](auto now){return guest.story(now).id==host.identity()&&guest.story(now).epoch==host.story(now).epoch&&guest.mission_actors(now).actors.size()==1&&guest.mission_route(now).present&&guest.scene_camera(now).candidate==1;}));
 std::cout<<"Host terminal continuity across real UDP reconnect and observed retry passed\n";
}
