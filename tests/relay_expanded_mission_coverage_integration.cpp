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
 assert(mission_script_names.size()==85&&mission_script_id("ROMAN1")==1&&mission_script_id("roman14")==14);
 for(size_t i=0;i<mission_script_names.size();++i)assert(mission_script_id(mission_script_label(uint8_t(i+1)))==i+1);
 assert(mission_script_id("vlad1")==15&&mission_script_id("jacob3m")==21&&mission_script_id("faustin7")==28&&mission_script_id("michelle1")==33&&mission_script_id("manny1")==34&&mission_script_id("finale2")==85);
 for(auto n:{"main","romanblips","jacobpool","brucie3a","brucie3_meetguy","michelle_introcalls","vlad5","vlad1.sco","faustin7extra","francis2a","gerry3b","jimmy4","jimmy4a","finale1a","berniecar","packiedarts"})assert(!mission_script_id(n));
 MissionObservation o;
 assert(!o.launched("phone","vlad1",9,t));assert(!o.launched("main","vlad1",0,t));assert(!o.launched("main","romanblips",1,t));
 o.observe("roman2",t);assert(o.candidate(true,t)==2);
 assert(o.launched("MAIN","VLAD1",42,t));assert(!o.candidate(true,t));
 assert(!o.candidate(false,t));assert(!o.candidate(true,t));
 o.observe("vlad1",t+std::chrono::milliseconds(1));assert(o.candidate(true,t+std::chrono::milliseconds(1))==15);
 o.observe("jacob1",t+std::chrono::milliseconds(2));assert(!o.candidate(true,t+std::chrono::milliseconds(2)));
 GuestMissionGate g;g.set_available(true);g.frame(true,true,true,2,{1,2,true,t});assert(g.block("MAIN")&&!g.confirmed_guest());
 g.set_launch_available(true);g.frame(true,true,true,2,{1,2,true,t});assert(g.confirmed_guest());
 g.observed_launch("main","jacobpool",123);g.observed_launch("phone","vlad1",123);g.observed_launch("main","vlad1",0);assert(!g.independent_story_conflict());
 g.observed_launch("main","faustin7",12);assert(g.independent_story_conflict()&&g.block("main")&&!g.confirmed_guest());
 g.frame(true,true,true,2,{1,3,true,t});assert(g.independent_story_conflict());
 g.frame(true,false,false,0,{});assert(!g.independent_story_conflict()&&!g.block("main"));
 Client host,guest;Pose p{10,20,3,0};
 auto until=[&](auto tick,auto check){auto deadline=Clock::now()+std::chrono::seconds(6);while(Clock::now()<deadline){auto now=Clock::now();tick(now);if(check(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(25));}return false;};
 uint8_t id=15;MissionResult event{};
 auto both=[&](auto now,bool active){
  host.tick(p,now,"127.0.0.1",port);host.send_story_sample(active,now);
  host.send_mission_candidate(active?id:0,now);host.send_mission_result(event,now);
  if(active){MissionActor a{17,42,ActorPed,uint8_t(ActorAlive|ActorVisual),id,100,{12,20,3,0}};host.send_mission_actors({a},now);host.send_scene_camera({0,0,0,id,{10,20,3,0,0,0,45},{}},now);}
  guest.tick(p,now,"127.0.0.1",port);guest.send_story_sample(false,now);guest.send_mission_candidate(0,now);
  guest.send_mission_result({},now);guest.send_mission_actors({},now);guest.send_scene_camera({},now);
 };
 for(uint8_t c:{15,21,28,33,34,40,43,48,53,56,60,66,69,72,75,80,84,85}){
  id=c;event={};
  assert(until([&](auto now){both(now,true);},[&](auto now){
   const auto a=guest.mission_actors(now);const auto cam=guest.scene_camera(now);
   return guest.observed_host_mission(now)==id&&a.actors.size()==1&&a.actors[0].candidate==id&&cam.candidate==id&&!guest.terminal_attempt(now);
  }));
  auto story=host.story(Clock::now());const auto epoch=story.epoch;
  event={host.identity(),epoch,1,id,1,Clock::now()};
  assert(until([&](auto now){both(now,true);},[&](auto now){auto r=guest.mission_result(now);return guest.terminal_attempt(now)&&r.candidate==id&&r.status==1;}));
  assert(until([&](auto now){both(now,false);},[&](auto now){return !host.story(now).active&&host.story(now).epoch!=epoch&&!guest.story(now).active;}));
 }
 std::cout<<"85 stable exact script IDs, guest launch exclusion, expanded candidate/actor/camera/result UDP and epoch turnover passed\n";
}
