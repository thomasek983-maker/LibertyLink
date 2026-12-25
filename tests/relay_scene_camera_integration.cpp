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
 SceneCameraObservation observer;observer.available(true);observer.active("Roman1",123,true);observer.scripted("Roman1",true);assert(observer.camera(1)==123&&observer.camera(2)==0);
 observer.destroyed(123);assert(observer.camera(1)==0);observer.active("roman1",321,true);observer.scripted("main",true);assert(!observer.camera(1)&&observer.local_scene());observer.scripted("main",false);assert(!observer.local_scene());
 SceneCameraSpectator mirror; SceneCamera sample{100,5,1,1,{10,20,3,0,0,0,45},t};
 int create_count=0,apply_count=0,release_count=0;bool restored=false;bool exists=true;
 auto step=[&](auto now,bool allowed,bool local,SceneCamera s,Pose p){mirror.tick(allowed,local,s,p,now,[&](uint32_t h){assert(h==99);return exists;},[&](const SceneCamera&){++create_count;return 99u;},[&](uint32_t,const SceneCamera&){++apply_count;},[&](uint32_t,bool restore){++release_count;restored=restore;});};
 step(t,true,false,sample,{10,20,3,0});step(t+std::chrono::milliseconds(1),true,false,sample,{10,20,3,0});assert(create_count==1&&apply_count==1);
 step(t+std::chrono::milliseconds(2),true,true,sample,{10,20,3,0});assert(release_count==1&&!restored);
 step(t+std::chrono::milliseconds(3),true,false,sample,{1000,20,3,0});assert(create_count==1);
 step(t+std::chrono::milliseconds(4),true,false,sample,{10,20,3,0});assert(create_count==2);
 step(t+std::chrono::seconds(1),true,false,sample,{10,20,3,0});assert(release_count==2&&restored);
 Client host,guest,late;Pose p{10,20,3,0};sample={0,0,0,1,{10,20,3,0,0,0,45},{}};
 auto until=[&](auto tick,auto check){auto deadline=Clock::now()+std::chrono::seconds(6);while(Clock::now()<deadline){auto now=Clock::now();tick(now);if(check(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(25));}return false;};
 auto tick_host=[&](auto now,bool scene){host.tick(p,now,"127.0.0.1",port);host.send_story_sample(true,now);host.send_mission_candidate(1,now);host.send_scene_camera(scene?sample:SceneCamera{},now);};
 auto tick_guest=[&](Client& c,auto now){c.tick(p,now,"127.0.0.1",port);c.send_story_sample(false,now);c.send_mission_candidate(0,now);c.send_scene_camera({},now);};
 assert(until([&](auto now){tick_host(now,true);},[&](auto now){return host.connected(now)&&host.story(now).active&&host.story(now).id==host.identity();}));
 assert(until([&](auto now){tick_host(now,true);tick_guest(guest,now);},[&](auto now){auto c=guest.scene_camera(now);return c.id==host.identity()&&c.candidate==1&&c.pose[6]==45;}));
 assert(until([&](auto now){tick_host(now,true);tick_guest(guest,now);tick_guest(late,now);},[&](auto now){return late.scene_camera(now).candidate==1;}));
 assert(until([&](auto now){tick_host(now,false);tick_guest(guest,now);tick_guest(late,now);},[&](auto now){auto a=guest.scene_camera(now),b=late.scene_camera(now);return a.id!=0&&b.id!=0&&a.candidate==0&&b.candidate==0;}));
 std::cout<<"Scene camera host, late join, end, spectator conflict and timeout passed\n";
}
