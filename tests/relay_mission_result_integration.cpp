// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){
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
 // The updated native path requires a current echoed candidate revision and live WAIT witness.
 MissionResultObservation scoped;HostStoryState active{5,7,true,t};scoped.frame(5,active,true,true,t,1,true,3,true);
 scoped.frame(5,active,true,true,t,0,true,0,true);scoped.observe("roman1",1,t,1);assert(!scoped.local_attempt_terminal());
 scoped.frame(5,active,true,true,t,2,true,4,true);scoped.observe("roman1",1,t,2);assert(!scoped.local_attempt_terminal());
 scoped.frame(5,active,true,true,t,1,true,5,true);scoped.observe("roman1",1,t,0);assert(!scoped.local_attempt_terminal());scoped.observe("roman1",1,t+std::chrono::milliseconds(501),1);assert(!scoped.local_attempt_terminal());
 scoped.frame(5,active,true,true,t,1,true,5,true);scoped.observe("roman1",2,t,1);auto failed=scoped.publication(active,t);assert(failed.status==2&&failed.candidate_revision==5);
 HostStoryState inactive{5,8,false,t};scoped.frame(5,inactive,true,false,t,0,true,0,true);assert(scoped.publication(inactive,t).status==2&&!scoped.local_attempt_terminal());
 scoped.frame(5,{5,9,true,t},true,true,t,1,true,6,true);assert(!scoped.local_attempt_terminal()&&!scoped.current({5,9,true,t},t).status);
 auto wire=verified_mission_result_packet(5,failed);std::memcpy(wire.data(),"LLS7DN02",8);MissionResult v{};assert(parse_mission_result(wire.data(),wire.size(),v)&&v.candidate_revision==5);
 HostMissionCandidate witness{5,7,5,1,t};assert(verified_result_candidate_matches(v,active,witness,t)&&verified_result_candidate_matches(v,inactive,witness,t));witness.seq=7;assert(!verified_result_candidate_matches(v,active,witness,t));wire[35]=0;assert(!parse_mission_result(wire.data(),wire.size(),v));
 GuestMissionGate gate;gate.set_available(true);gate.set_launch_available(true);gate.frame(true,true,true,6,active);assert(gate.confirmed_guest());gate.observe_local_story(true,true);assert(!gate.confirmed_guest()&&gate.independent_story_conflict());gate.frame(true,false,true,6,active);assert(!gate.independent_story_conflict());
 if(argc==1){std::cout<<"Pure legacy/scoped native outcome, stale/ambiguous candidate, local conflict and verified result wire PASS\n";return 0;}
 if(argc!=2)return 2;const unsigned port=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));if(!port||port==27890||port==27891||port>65535)return 2;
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
 // Version 2 preserves existing v1 interoperability while binding actual outcome to candidate revision.
 assert(until([&](auto now){both(now,false);},[&](auto now){return !host.story(now).active&&!guest.story(now).active;}));
 uint8_t candidate=1;MissionResult scoped_event{};
 auto scoped_tick=[&](auto now,bool active){host.tick(a,now,"127.0.0.1",port);host.send_story_sample(active,now);host.send_mission_candidate(candidate,now);host.send_verified_mission_result(scoped_event,now);guest.tick(g,now,"127.0.0.1",port);guest.send_story_sample(false,now);guest.send_mission_candidate(0,now);guest.send_verified_mission_result({},now);};
 assert(until([&](auto now){scoped_tick(now,true);},[&](auto now){return host.route_candidate_revision(candidate,now)&&guest.observed_host_mission(now)==1;}));
 const auto first=host.route_candidate_revision(1,Clock::now());const auto attempt=host.story(Clock::now()).epoch;
 candidate=2;assert(until([&](auto now){scoped_tick(now,true);},[&](auto now){return guest.observed_host_mission(now)==2;}));candidate=1;
 assert(until([&](auto now){scoped_tick(now,true);},[&](auto now){return guest.observed_host_mission(now)==1&&host.route_candidate_revision(1,now)&&host.route_candidate_revision(1,now)!=first;}));
 scoped_event={host.identity(),attempt,1,1,1,Clock::now(),false,first};auto deadline=Clock::now()+std::chrono::milliseconds(750);while(Clock::now()<deadline){scoped_tick(Clock::now(),true);assert(!guest.verified_mission_result(Clock::now()).status);std::this_thread::sleep_for(std::chrono::milliseconds(25));}
 const auto current=host.route_candidate_revision(1,Clock::now());scoped_event={};assert(until([&](auto now){scoped_tick(now,false);},[&](auto now){return !guest.story(now).active&&!host.story(now).active;}));
 scoped_event={host.identity(),attempt,2,1,2,Clock::now(),false,current};assert(until([&](auto now){scoped_tick(now,false);},[&](auto now){auto x=guest.verified_mission_result(now);return x.status==2&&x.candidate_revision==current&&x.epoch==attempt;}));
 scoped_event={};assert(until([&](auto now){scoped_tick(now,true);},[&](auto now){return guest.story(now).active&&guest.story(now).epoch!=attempt&&!guest.verified_mission_result(now).status;}));
 std::cout<<"Actual legacy and revision-bound C++ -> Go -> C++ outcome, A-B-A rejection, post-transition and retry rollover PASS\n";
}
