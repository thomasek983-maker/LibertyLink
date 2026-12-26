// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
using namespace std::chrono_literals;
int main(int argc,char** argv){
 auto t=Clock::now();MissionObservation launch;MissionActorObservation obs;obs.available(true);
 HostStoryState idle{7,9,false,t},active{7,10,true,t};
 auto read=[](const MissionActorRef& ref,MissionActor& a){assert(ref.entity==10&&ref.blip==20);a.model=42;a.flags=ActorAlive|ActorVisual|ActorCombat;a.pose={10,10,5,0};a.health=100;return ActorVisibility::Visible;};
 auto frame=[&](auto h,bool permitted,bool local,uint8_t candidate,uint32_t revision,auto time){obs.frame(7,h,permitted&&local,candidate,revision,time);obs.startup_frame(7,h,permitted,local,candidate,revision,launch.launch_witness(),time);};
 frame(idle,true,false,0,0,t);
 obs.observe("roman1",ActorPed,10,20,t+1ms,launch.launch_witness(),8);assert(obs.snapshot(1,read).empty());
 assert(!launch.launched("other","roman1",8,t+2ms));assert(!launch.launched("main","roman1",0,t+2ms));
 assert(launch.launched("main","roman1",8,t+3ms));obs.observe("roman1",ActorPed,10,20,t+4ms,launch.launch_witness(),8);
 assert(obs.snapshot(1,read).empty());frame(idle,true,true,0,0,t+10ms);frame(active,true,true,1,0,t+20ms);assert(obs.snapshot(1,read).empty());
 frame(active,true,true,1,6,t+30ms);auto records=obs.snapshot(1,read);assert(records.size()==1&&!(records[0].flags&ActorCombat)&&!obs.reference(records[0].serial,1,t+30ms).entity);
 obs.observe("roman1",ActorPed,10,20,t+31ms,launch.launch_witness(),8);records=obs.snapshot(1,read);assert(records.size()==1&&(records[0].flags&ActorCombat)&&obs.reference(records[0].serial,1,t+31ms).entity==10);
 // Reuse, failed qualification, retry launch, unexpected host epoch and gap do not promote.
 for(unsigned mode=0;mode<10;++mode){
  obs.available(false);obs.available(true);t+=10s;idle.epoch+=2;active.epoch=idle.epoch+1;
  frame(idle,true,false,0,0,t);const uint32_t thread=mode==9?launch.launch_witness().thread:100+mode;assert(launch.launched("main","roman1",thread,t+1ms));obs.observe("roman1",ActorPed,10,20,t+2ms,launch.launch_witness(),mode==7?thread+1:mode==8?0:thread);
  if(mode==0)obs.forget(20);
  if(mode==1)obs.observe("other",ActorPed,11,20,t+3ms,launch.launch_witness(),8);
  if(mode==2)assert(launch.launched("main","roman1",thread,t+4ms));
  if(mode==3)frame(active,true,true,2,0,t+10ms);
  if(mode==4)frame(idle,false,false,0,0,t+10ms);
  if(mode==5){auto wrong=active;wrong.epoch++;frame(wrong,true,true,1,0,t+10ms);}
  frame(active,true,true,1,7,t+(mode==6?501ms:20ms));assert(obs.snapshot(1,read).empty());
 }
 std::cout<<"Pure pre-WAIT actor capture, launch/epoch/retry/reuse/timeout and visual-only promotion PASS\n";
 if(argc==1)return 0;
 if(argc!=2)return 2;const unsigned port=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));if(port<1024||port==27890||port==27891||port>65535)return 2;
 Client host,guest;Pose hp{10,10,5,0},gp{15,15,5,0};MissionActorObservation capture;capture.available(true);MissionObservation start;bool local_active=false,joined=false;
 auto until=[&](auto tick,auto check){auto end=Clock::now()+6s;while(Clock::now()<end){auto now=Clock::now();tick(now);if(check(now))return true;std::this_thread::sleep_for(20ms);}return false;};
 auto tick=[&](auto now){host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(local_active,now);host.send_mission_candidate(local_active?1:0,now);
  auto h=host.story(now);auto revision=host.route_candidate_revision(local_active?1:0,now);capture.frame(host.identity(),h,host.connected(now)&&local_active,local_active?1:0,revision,now);capture.startup_frame(host.identity(),h,host.connected(now),local_active,local_active?1:0,revision,start.launch_witness(),now);
  host.send_verified_mission_actors(capture.snapshot(local_active?1:0,read),local_active?1:0,now);
  if(joined){guest.tick(gp,now,"127.0.0.1",port);guest.send_story_sample(false,now);guest.send_mission_candidate(0,now);guest.send_verified_mission_actors({},0,now);}
 };
 assert(until(tick,[&](auto now){const auto h=host.story(now);return host.connected(now)&&h.id==host.identity()&&!h.active&&h.epoch;}));
 auto before=Clock::now();assert(start.launched("main","roman1",8,before));capture.observe("roman1",ActorPed,10,20,Clock::now(),start.launch_witness(),8);local_active=true;
 assert(until(tick,[&](auto now){return host.route_candidate_revision(1,now)&&capture.snapshot(1,read).size()==1;}));
 joined=true;assert(until(tick,[&](auto now){auto sample=guest.verified_mission_actors(now);return guest.connected(now)&&sample.actors.size()==1&&sample.actors[0].flags==(ActorAlive|ActorVisual)&&sample.candidate_revision;}));
 capture.forget(20);assert(until(tick,[&](auto now){auto sample=guest.mission_actors(now);return sample.id==host.identity()&&sample.revision&&sample.actors.empty();}));
 std::cout<<"Actual one-shot pre-WAIT mission actor retained for late guest, visual-only, removed on native forget PASS\n";
}
