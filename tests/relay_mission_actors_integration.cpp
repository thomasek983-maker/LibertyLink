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
 auto t=Clock::now();
 MissionActorObservation observation;HostStoryState idle{1,1,false,t},active{1,2,true,t};
 observation.frame(1,idle,true,false);
 observation.observe("ROMAN1",ActorPed,10,20);observation.observe("unknown",ActorCar,11,21);
 observation.frame(1,active,true,true);
 auto read=[](const MissionActorRef& r,MissionActor& a){assert(r.entity==10&&r.blip==20);a.model=42;a.flags=ActorAlive|ActorVisual;a.pose={10,15,4,0};a.health=100;return true;};
 auto published=observation.snapshot(1,read);assert(published.size()==1&&published[0].candidate==1);
 observation.forget(20);assert(observation.snapshot(1,read).empty());
 observation.observe("roman1",ActorPed,10,20);observation.frame(2,active,true,true);assert(observation.snapshot(1,read).empty());

 MissionActorSnapshot state{1,2,1,published,t};
 // An actor-only relay without a real LLS3 publication retains compatibility.
 auto filtered=state;
 HostMissionCandidate unnegotiated{1,2,0,0,t};
 reconcile_mission_actor_candidate(filtered,unnegotiated,t);assert(filtered.actors.size()==1);
 HostMissionCandidate mismatching{1,2,7,2,t};
 reconcile_mission_actor_candidate(filtered,mismatching,t);assert(filtered.actors.empty()&&filtered.revision==state.revision);
 assert(!accept_mission_actors(filtered,state,active,t)); // pruned but same revision cannot return
 auto stale_candidate=mismatching;stale_candidate.candidate=1;filtered=state;
 reconcile_mission_actor_candidate(filtered,stale_candidate,t+std::chrono::seconds(3));assert(filtered.actors.empty()&&filtered.revision==state.revision);
 MissionActorReplicas replicas;int creates=0,moves=0,releases=0,model_releases=0;
 auto create=[&](const MissionActor&,bool& pending){pending=true;++creates;return uint32_t(88);};
 auto usable=[](uint8_t kind,uint32_t h,uint32_t model){return kind==ActorPed&&h==88&&model==42;};
 auto move=[&](uint32_t h,const MissionActor&){assert(h==88);++moves;};
 auto release=[&](uint8_t kind,uint32_t h,uint32_t model){assert(kind==ActorPed&&h==88&&model==42);++releases;};
 auto release_model=[&](uint32_t model){assert(model==42);++model_releases;};
 replicas.tick(true,state,{10,15,4,0},t,create,usable,move,release,release_model);
 assert(creates==1&&moves==1&&model_releases==1&&releases==0);
 state.actors[0].flags=0;state.actors[0].health=0;
 replicas.tick(true,state,{10,15,4,0},t+std::chrono::milliseconds(300),create,usable,move,release,release_model);
 assert(releases==1&&creates==1);

 Client host,guest;Pose a{10,10,5,0},g{15,15,5,0};
 auto until=[&](auto tick,auto check){auto deadline=Clock::now()+std::chrono::seconds(6);while(Clock::now()<deadline){auto now=Clock::now();tick(now);if(check(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(25));}return false;};
 auto host_only=[&](auto now){host.tick(a,now,"127.0.0.1",port);host.send_story_sample(true,now);};
 assert(until(host_only,[&](auto now){auto h=host.story(now);return host.connected(now)&&h.id==host.identity()&&h.active;}));
 auto both=[&](auto now,bool active){host.tick(a,now,"127.0.0.1",port);host.send_story_sample(active,now);guest.tick(g,now,"127.0.0.1",port);guest.send_story_sample(false,now);guest.send_mission_actors({},now);};
 assert(until([&](auto now){both(now,true);},[&](auto now){return guest.connected(now)&&guest.story(now).id==host.identity()&&guest.story(now).active;}));
 auto records=published;records.push_back({2,43,ActorCar,ActorAlive,1,900,{11,16,5,0}});
 assert(until([&](auto now){both(now,true);host.send_mission_actors(records,now);},[&](auto now){auto v=guest.mission_actors(now);return v.actors.size()==2&&v.actors[0].health==100&&v.actors[1].kind==ActorCar;}));
 records[0].flags=0;records[0].health=0;records[1].pose.x=55;
 assert(until([&](auto now){both(now,true);host.send_mission_actors(records,now);},[&](auto now){auto v=guest.mission_actors(now);return v.actors.size()==2&&v.actors[0].flags==0&&v.actors[1].pose.x==55;}));
 assert(until([&](auto now){both(now,true);host.send_mission_actors({},now);},[&](auto now){auto v=guest.mission_actors(now);return v.id==host.identity()&&v.revision>0&&v.actors.empty();}));
 assert(until([&](auto now){both(now,true);host.send_mission_actors(records,now);},[&](auto now){return guest.mission_actors(now).actors.size()==2;}));
 // A current script candidate and objective snapshot travel independently.
 // Keep the same active epoch; change the candidate while withholding the
 // next actor publication, as can happen with UDP loss or script transition.
 records[0].flags=ActorAlive|ActorVisual;records[0].health=100;
 auto candidate_frame=[&](auto now,uint8_t candidate,bool actors){
  both(now,true);host.send_mission_candidate(candidate,now);guest.send_mission_candidate(0,now);
  if(actors)host.send_mission_actors(records,now);
 };
 assert(until([&](auto now){candidate_frame(now,1,true);},[&](auto now){return guest.observed_host_mission(now)==1&&guest.mission_actors(now).actors.size()==2;}));
 const auto epoch=guest.story(Clock::now()).epoch;
 assert(until([&](auto now){candidate_frame(now,2,false);},[&](auto now){return guest.observed_host_mission(now)==2;}));
 auto now=Clock::now();assert(guest.story(now).active&&guest.story(now).epoch==epoch);
 assert(guest.mission_actors(now).actors.empty()&&"previous script actors survived current candidate change");
 for(auto& actor:records)actor.candidate=2;
 assert(until([&](auto t){candidate_frame(t,2,true);},[&](auto t){auto v=guest.mission_actors(t);return v.actors.size()==2&&v.actors[0].candidate==2;}));
 // A delayed previous-script publication with a newer actor revision is
 // still irrelevant to the currently observed candidate.
 const auto rev=guest.mission_actors(Clock::now()).revision;
 for(auto& actor:records)actor.candidate=1;
 assert(until([&](auto t){candidate_frame(t,2,true);},[&](auto t){auto v=guest.mission_actors(t);return int32_t(v.revision-rev)>0&&v.actors.empty();}));
 for(auto& actor:records)actor.candidate=2;
 assert(until([&](auto t){candidate_frame(t,2,true);},[&](auto t){return guest.mission_actors(t).actors.size()==2;}));
 // A known explicit unknown candidate also retires old objective visuals.
 assert(until([&](auto t){candidate_frame(t,0,false);},[&](auto t){return guest.observed_host_mission(t)==0;}));
 assert(guest.story(Clock::now()).epoch==epoch&&guest.mission_actors(Clock::now()).actors.empty());
 assert(until([&](auto t){candidate_frame(t,2,false);},[&](auto t){return guest.observed_host_mission(t)==2;}));
 // A later matching candidate does not resurrect the retired old revision.
 assert(guest.mission_actors(Clock::now()).actors.empty());
 assert(until([&](auto t){candidate_frame(t,2,true);},[&](auto t){return guest.mission_actors(t).actors.size()==2;}));
 assert(until([&](auto now){both(now,false);},[&](auto now){return !guest.story(now).active&&guest.mission_actors(now).actors.empty();}));
 std::cout<<"Explicit objective actor capture, replica lifecycle and real C++/Go UDP snapshot/update/clear/candidate transition/epoch teardown passed\n";
}
