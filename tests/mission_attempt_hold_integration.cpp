// SPDX-License-Identifier: GPL-3.0-only
// A script creates its objective blips once. They must outlive everything that
// is not the end of the mission: a stalled or paused host, a lost relay session
// and the new story epoch that follows; and nothing of an old attempt may
// survive a retry. Real clients and relay; the engine's facts are fakes.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#undef NDEBUG
#include <cassert>
#include <iostream>
#include <thread>
using namespace llmp_native;using namespace std::chrono_literals;
static ActorVisibility actor(const MissionActorRef& r,MissionActor& a){a.model=42;a.flags=uint8_t(ActorAlive|ActorVisual|(r.kind==ActorPed?ActorCombat:0));a.pose={float(r.entity),10,5,0};a.health=100;return ActorVisibility::Visible;}
int main(int argc,char** argv){
 if(argc!=2)return 2;const unsigned port=unsigned(std::strtoul(argv[1],nullptr,10));
 {// rules
  auto t=Clock::now();MissionObservation m;MissionAttempt at;MissionActorObservation o;MissionRouteObservation route;MissionCoordinateObservation point;
  o.available(true);o.hold(true);route.available(true);route.hold(true);point.available(true);point.hold(true);HostStoryState h{7,9,false,t};bool local=false,terminal=false,online=true;uint8_t cand=0;uint32_t rev=0;
  auto read=[](uint32_t,Pose& p){p={50,60,5,0};return CoordinateVisibility::Visible;};
  uint32_t shown_route=0;size_t points=0,people=0;std::vector<MissionActor> got;
  auto frame=[&](std::chrono::milliseconds d){t+=d;const auto a=at.frame(true,local,terminal,m.launch_witness());const bool ok=online&&local&&!terminal;
   o.frame(7,h,ok,cand,rev,t,a);shown_route=route.frame(ok,h,cand,rev,t,a);point.frame(ok,h,cand,rev,t,a);got=o.snapshot(cand,actor);people=got.size();points=point.snapshot(read).size();};
  auto all=[&]{return people==2&&points==1&&shown_route==31;};auto none=[&]{return !people&&!points&&!shown_route;};
  auto make=[&](uint32_t thread){const auto w=m.launch_witness();o.observe("roman1",ActorPed,10,20,t,w,thread);o.observe("ROMAN1",ActorCar,11,21,t,w,thread);point.observe("roman1",30,{50,60,5,0},t,w,thread);route.observe("roman1",31,true,t,w,thread);};
  frame(10ms);assert(m.launched("main","roman1",8,t));make(8);frame(10ms);assert(none());
  // Created long before the relay confirms the attempt: visual only.
  local=true;frame(4000ms);h={7,10,true,t};cand=1;frame(4000ms);assert(none());rev=5;frame(10ms);assert(all()&&!o.reference(got[0].serial,1,t).entity);
  o.observe("roman1",ActorPed,10,20,t,m.launch_witness(),8);frame(10ms);assert(all()&&o.reference(got.back().serial,1,t).entity==10);
  frame(3000ms);assert(all());                                   // hitch or pause
  cand=0;frame(16ms);assert(none());cand=1;frame(16ms);assert(all()); // one uncertain frame
  online=false;frame(16ms);assert(none()&&!o.reference(got.empty()?1:got[0].serial,1,t).entity);
  o.observe("roman1",ActorPed,12,22,t,m.launch_witness(),8);o.forget(21);route.forget(99); // the mission goes on without the relay
  online=true;h.epoch=12;rev=9;frame(5000ms);assert(people==2&&points==1&&shown_route==31);
  // Not the mission's own thread, another script, or a recycled blip.
  o.observe("roman1",ActorPed,13,23,t+900ms,m.launch_witness(),9);o.observe("other",ActorPed,14,22,t,m.launch_witness(),8);frame(16ms);assert(people==1);
  route.observe("other",40,true,t,m.launch_witness(),8);frame(16ms);assert(!shown_route);
  // The same script name is not proof of the launched thread; unknown caller
  // identity similarly cannot add to a held attempt, even under live authority.
  auto w=m.launch_witness();o.observe("roman1",ActorPed,15,24,t,w,0);point.observe("roman1",32,{50,60,5,0},t,w,0);frame(16ms);assert(people==1&&points==1);
  online=false;frame(16ms);assert(none());o.observe("roman1",ActorPed,16,25,t,w,9);point.observe("roman1",33,{50,60,5,0},t,w,9);route.observe("roman1",41,true,t,w,9);
  online=true;frame(16ms);assert(people==1&&points==1&&!shown_route);
  // Exact same native handle reused by a different thread removes identity.
  point.observe("roman1",30,{50,60,5,0},t,w,9);frame(16ms);assert(!points);
  // Same script again: a retry owns nothing of the previous attempt, even
  // when no frame ever saw the mission end.
  assert(m.launched("main","roman1",15,t));frame(16ms);assert(none());make(8);frame(16ms);assert(none());make(15);frame(16ms);assert(all());
  terminal=true;frame(16ms);assert(none());make(15);frame(16ms);assert(none());terminal=false;frame(16ms);assert(none()); // passed or failed: over for good
  assert(m.launched("main","roman1",16,t));make(16);frame(16ms);assert(all());local=false;frame(16ms);local=true;frame(16ms);assert(none()); // ended
  // Without a witnessed launch nothing outlives a gap, as before.
  MissionActorObservation u;u.available(true);u.hold(true);u.frame(7,h,true,1,rev,t,0);u.observe("roman1",ActorPed,10,20,t,{},8);u.frame(7,h,true,1,rev,t+16ms,0);assert(u.snapshot(1,actor).size()==1);u.frame(7,h,true,1,rev,t+900ms,0);assert(u.snapshot(1,actor).empty());
 }
 setenv("LLMP_SYNC_MISSION_ACTORS","1",1);Client host,guest;Pose hp{10,10,5,0},gp{15,15,5,0};MissionObservation m;MissionAttempt at;MissionActorObservation o;o.available(true);o.hold(true);bool local=false,running=true;
 auto step=[&]{const auto now=Clock::now();if(running){host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(local,now);const uint8_t c=local?1:0;host.send_mission_candidate(c,now);const auto rev=host.route_candidate_revision(c,now);
   o.frame(host.identity(),host.story(now),host.connected(now)&&local,c,rev,now,at.frame(true,local,false,m.launch_witness()));host.send_verified_mission_actors(o.snapshot(c,actor),c,now);}
  // Both share one loopback address here; on a LAN only the relay's own machine
  // can host. So the guest polls the story only while the host holds that role.
  if(host.identity()){guest.tick(gp,now,"127.0.0.1",port);if(running&&host.connected(now)&&host.story(now).id==host.identity())guest.send_story_sample(false,now);guest.send_mission_candidate(0,now);guest.send_verified_mission_actors({},0,now);}std::this_thread::sleep_for(15ms);};
 auto until=[&](auto ok,std::chrono::milliseconds d){const auto end=Clock::now()+d;while(Clock::now()<end){step();if(ok(Clock::now()))return true;}return false;};
 auto sees=[&](size_t n){return [&,n](auto now){const auto s=guest.verified_mission_actors(now);return s.id==host.identity()&&s.actors.size()==n;};};
 assert(until([&](auto now){return host.story(now).id==host.identity()&&guest.story(now).id==host.identity();},8000ms));
 assert(m.launched("main","roman1",8,Clock::now()));o.observe("roman1",ActorPed,10,20,Clock::now(),m.launch_witness(),8);local=true;assert(until(sees(1),6000ms));
 const auto epoch=guest.story(Clock::now()).epoch;running=false; // the host pauses the game
 assert(until([&](auto now){return !guest.story(now).active;},8000ms)&&guest.verified_mission_actors(Clock::now()).actors.empty());
 o.observe("roman1",ActorPed,12,22,Clock::now(),m.launch_witness(),8);running=true;
 assert(until(sees(2),8000ms)&&guest.story(Clock::now()).epoch!=epoch);
 local=false;assert(until([&](auto now){return !guest.story(now).active&&guest.verified_mission_actors(now).actors.empty();},6000ms));local=true;assert(until([&](auto now){return guest.story(now).active;},6000ms));assert(!until(sees(1),1200ms)); // a new attempt starts without the old one's
 std::cout<<"Mission objectives survive a stall, an uncertain frame, a pause past the relay lease and its new epoch; a retry or result keeps none PASS\n";
}
