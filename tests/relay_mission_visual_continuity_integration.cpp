// SPDX-License-Identifier: GPL-3.0-only
// Actual private loopback route heartbeat and local scene gating; no GTA.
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
 if(port<1024||port>65535||port==27890||port==27891)return 2;
 Client host,guest;Pose hp{10,10,5,0},gp{15,15,5,0},destination{50,60,8,0};
 uint8_t candidate=1;
 auto both=[&](auto now,bool publish){
  host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(true,now);host.send_mission_candidate(candidate,now);
  guest.tick(gp,now,"127.0.0.1",port);guest.send_story_sample(false,now);guest.send_mission_candidate(0,now);
  if(publish)host.send_verified_mission_route(true,candidate,destination,now);
  guest.send_verified_mission_route(false,0,{},now);
 };
 auto until=[&](auto tick,auto check){auto end=Clock::now()+seconds(6);while(Clock::now()<end){auto t=Clock::now();tick(t);if(check(t))return true;std::this_thread::sleep_for(milliseconds(25));}return false;};
 assert(until([&](auto t){both(t,true);},[&](auto t){auto v=guest.mission_route(t);return v.verified&&v.present&&v.candidate_revision&&v.pose.x==50;}));
 // Keep polling with no host route heartbeat, despite host/story lifetime.
 // Drain any last queued responses before recording exact revision.
 const auto drain=Clock::now()+milliseconds(150);
 while(Clock::now()<drain){both(Clock::now(),false);std::this_thread::sleep_for(milliseconds(25));}
 const auto cached=guest.mission_route(Clock::now());assert(cached.present);
 GuestMissionVisualGate gate;const auto initial=Clock::now();
 const auto scope=guest.observed_mission_scope(initial);
 GuestMissionVisualStamp stamp{guest.identity(),scope.id,scope.epoch,scope.seq,42,0};
 gate.frame(true,stamp,initial);
 gate.suspend();stamp.interior=12; // local scene transition, no shared interior claim
 gate.frame(true,stamp,initial+milliseconds(1));
 std::this_thread::sleep_for(milliseconds(10));
 gate.frame(true,stamp,Clock::now());
 auto interval=Clock::now()+milliseconds(400);
 while(Clock::now()<interval){
  const auto t=Clock::now();both(t,false);gate.frame(true,stamp,t);
  const auto v=guest.mission_route(t);
  assert(v.present&&v.revision==cached.revision&&v.seen==cached.seen);
  assert(!gate.allows(v.id,v.epoch,v.candidate_revision,v.seen,t));
  std::this_thread::sleep_for(milliseconds(25));
 }
 // Identical coordinates from a genuine new host heartbeat must advance.
 assert(until([&](auto t){both(t,true);gate.frame(true,stamp,t);},[&](auto t){
  const auto v=guest.mission_route(t);
  return v.present&&v.revision!=cached.revision&&v.seen>cached.seen&&v.pose.x==cached.pose.x&&
   v.candidate_revision==cached.candidate_revision&&gate.allows(v.id,v.epoch,v.candidate_revision,v.seen,t);
 }));
 auto latest=guest.mission_route(Clock::now());const auto now=Clock::now();
 assert(!accept_mission_route(latest,cached,guest.story(now),now));
 candidate=2;
 assert(until([&](auto t){both(t,true);},[&](auto t){return guest.observed_host_mission(t)==2&&guest.mission_route(t).present&&guest.mission_route(t).candidate_revision!=stamp.candidate_revision;}));
 auto switched=guest.mission_route(Clock::now());
 assert(!gate.allows(switched.id,switched.epoch,switched.candidate_revision,switched.seen,Clock::now()));
 std::cout<<"REAL RELAY verified unchanged heartbeat, equal polls not fresh, local scene requalification and candidate change PASS\n";
}
