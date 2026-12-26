#ifdef LLMP_CATALOG_COMPAT_HEADER
#include LLMP_CATALOG_COMPAT_HEADER
#else
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#endif
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){
 if(argc!=4)return 2;
 const std::string mode=argv[1];
 const unsigned port=static_cast<unsigned>(std::strtoul(argv[2],nullptr,10));
 const auto candidate=uint8_t(std::strtoul(argv[3],nullptr,10));
 const bool hosting=mode=="host";
 if(!hosting&&mode!="guest")return 2;
 if(hosting)assert(candidate&&candidate<=mission_script_names.size());
 Client c;Pose pose{10,20,3,0};
 auto start=Clock::now(),active_at=Clock::time_point{},seen_at=Clock::time_point{};
 bool observed=false,result=false,peer=false;
 while(Clock::now()-start<std::chrono::seconds(hosting?8:7)){
  const auto now=Clock::now();c.tick(pose,now,"127.0.0.1",port);c.send_story_sample(hosting,now);auto h=c.story(now);
  if(hosting&&h.active&&h.id==c.identity()&&active_at==Clock::time_point{})active_at=now;
  const auto actual_result=hosting&&active_at!=Clock::time_point{}&&now-active_at>=std::chrono::milliseconds(3500);
  c.send_mission_candidate(hosting?candidate:0,now);
  c.send_mission_result(actual_result?MissionResult{h.id,h.epoch,1,candidate,1,now}:MissionResult{},now);
  if(hosting){
   MissionActor a{17,42,ActorPed,uint8_t(ActorAlive|ActorVisual),candidate,100,{12,20,3,0}};
   c.send_mission_actors({a},now);c.send_scene_camera({0,0,0,candidate,{10,20,3,0,0,0,45},{}},now);
  }else{
   c.send_mission_actors({},now);c.send_scene_camera({},now);
   if(h.id&&h.active&&h.id!=c.identity()&&c.connected(now)){
    if(seen_at==Clock::time_point{})seen_at=now;
    for(const auto& p:c.peers)if(p.id==h.id)peer=true;
    const auto id=c.observed_host_mission(now);const auto actors=c.mission_actors(now);const auto camera=c.scene_camera(now);const auto r=c.mission_result(now);
    if(candidate){
     assert(!id||id==candidate);
     if(id==candidate&&actors.actors.size()==1&&actors.actors[0].candidate==candidate&&camera.candidate==candidate)observed=true;
     if(r.status)assert(r.candidate==candidate&&r.status==1),result=true;
     if(observed&&result&&peer){std::cout<<"supported catalog ID survived mixed-version relay/client\n";return 0;}
    }else{
     assert(!id&&actors.actors.empty()&&!camera.candidate&&!r.status&&!c.terminal_attempt(now));
     if(peer&&now-seen_at>std::chrono::seconds(5)){std::cout<<"unsupported new ID rejected while ordinary crossplay stayed connected\n";return 0;}
    }
   }
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(25));
 }
 if(hosting&&active_at!=Clock::time_point{})return 0;
 std::cerr<<"catalog compatibility fixture timed out\n";return 1;
}
