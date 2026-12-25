#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){
 if(argc!=2)return 2;
 const unsigned port=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));
 Client host,guest,late;Pose p{10,20,3,0};
 MissionActor actor{17,42,ActorPed,uint8_t(ActorAlive|ActorVisual|ActorCombat),1,100,{12,20,3,0}};
 SceneCamera camera{0,0,0,1,{10,20,3,0,0,0,45},{}};
 auto until=[&](auto tick,auto check){auto deadline=Clock::now()+std::chrono::seconds(6);while(Clock::now()<deadline){auto now=Clock::now();tick(now);if(check(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(25));}return false;};
 auto tick_host=[&](auto now,bool active){
  host.tick(p,now,"127.0.0.1",port);host.send_story_sample(active,now);host.send_mission_candidate(active?1:0,now);
  auto h=host.story(now);mission_result_observation().frame(host.identity(),h,host.connected(now),active,now,active?1:0);
  host.send_mission_result(mission_result_observation().publication(h,now),now);
  if(active){host.send_mission_actors({actor},now);host.send_mission_route(true,p,now);host.send_scene_camera(camera,now);}
 };
 auto tick_guest=[&](Client& c,auto now){
  c.tick(p,now,"127.0.0.1",port);c.send_story_sample(false,now);c.send_mission_candidate(0,now);c.send_mission_result({},now);c.send_mission_actors({},now);c.send_mission_route(false,{},now);c.send_scene_camera({},now);
  guest_mission_gate().set_available(true);guest_mission_gate().set_launch_available(true);guest_mission_gate().frame(true,true,c.connected(now),c.identity(),c.story(now));
 };
 assert(until([&](auto now){tick_host(now,true);},[&](auto now){auto h=host.story(now);return host.connected(now)&&h.id==host.identity()&&h.active;}));
 assert(until([&](auto now){tick_host(now,true);tick_guest(guest,now);},[&](auto now){return guest.mission_actors(now).actors.size()==1&&guest.mission_route(now).present&&guest.scene_camera(now).candidate==1;}));
 const uint32_t first=host.story(Clock::now()).epoch;
 assert(guest.queue_mission_hit(actor,20,Clock::now()));
 // A result from an unrelated Roman script cannot close this attempt.
 mission_result_observation().observe("roman2",2,Clock::now());assert(!host.terminal_attempt(Clock::now()));
 mission_result_observation().observe("ROMAN1",2,Clock::now());assert(host.terminal_attempt(Clock::now()));
 host.pump_mission_hits(Clock::now(),[](const MissionHit&){assert(false);});
 assert(until([&](auto now){tick_host(now,true);tick_guest(guest,now);},[&](auto now){return guest.terminal_attempt(now)&&guest.mission_result(now).status==2;}));
 auto t=Clock::now();assert(guest.mission_actors(t).actors.empty()&&!guest.mission_route(t).present&&!guest.scene_camera(t).candidate&&!guest.queue_mission_hit(actor,20,t));
 auto deadline=Clock::now()+std::chrono::milliseconds(8350);
 while(Clock::now()<deadline){auto now=Clock::now();tick_host(now,true);tick_guest(guest,now);assert(guest.terminal_attempt(now));std::this_thread::sleep_for(std::chrono::milliseconds(25));}
 assert(until([&](auto now){tick_host(now,true);tick_guest(guest,now);tick_guest(late,now);},[&](auto now){return late.terminal_attempt(now);}));
 t=Clock::now();assert(!late.mission_result(t).status&&late.mission_actors(t).actors.empty()&&!late.scene_camera(t).candidate&&!late.mission_route(t).present);
 assert(until([&](auto now){tick_host(now,false);tick_guest(guest,now);tick_guest(late,now);},[&](auto now){return !host.story(now).active&&host.story(now).epoch!=first&&!guest.story(now).active&&!late.story(now).active;}));
 assert(until([&](auto now){tick_host(now,true);tick_guest(guest,now);tick_guest(late,now);},[&](auto now){return guest.story(now).active&&guest.story(now).epoch!=first&&!guest.terminal_attempt(now)&&!late.terminal_attempt(now)&&guest.mission_actors(now).actors.size()==1&&guest.mission_route(now).present&&guest.scene_camera(now).candidate==1;}));
 std::cout<<"Terminal native closure, stale gameplay retirement, late-join no-result banner and genuine retry recovery passed\n";
}
