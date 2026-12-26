// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){
 auto t=Clock::now();
 MissionActorObservation observation;HostStoryState idle{1,1,false,t},active{1,2,true,t};observation.available(true);
 observation.frame(1,idle,true,1,1,t);observation.observe("ROMAN1",ActorPed,10,20,t);
 observation.frame(1,active,true,1,1,t);
 auto read=[](const MissionActorRef& r,MissionActor& a){assert(r.entity==10&&r.blip==20);a.model=42;a.flags=ActorAlive|ActorVisual;a.pose={10,15,4,0};a.health=100;return ActorVisibility::Visible;};
 auto hidden=[](const MissionActorRef&,MissionActor&){return ActorVisibility::Hidden;};
 assert(observation.snapshot(1,read).empty());
 observation.observe("ROMAN1",ActorPed,10,20,t);observation.observe("unknown",ActorCar,11,21,t);
 auto published=observation.snapshot(1,read);assert(published.size()==1&&published[0].candidate==1);const auto serial=published[0].serial;
 assert(observation.snapshot(1,hidden).empty());assert(observation.snapshot(1,read).size()==1); // temporarily hidden then shown
 observation.observe("unrelated",ActorPed,10,20,t);assert(observation.snapshot(1,read).empty()&&!observation.reference(serial,1,t).entity);
 observation.observe("roman1",ActorPed,10,20,t);assert(observation.snapshot(1,read).front().serial!=serial);
 observation.frame(1,active,true,2,2,t);assert(observation.snapshot(2,read).empty());
 observation.frame(1,active,true,1,3,t);assert(observation.snapshot(1,read).empty());
 observation.observe("roman1",ActorPed,10,20,t);observation.forget(20);assert(observation.snapshot(1,read).empty());
 observation.observe("roman1",ActorPed,10,20,t);observation.frame(1,active,true,1,3,t+std::chrono::milliseconds(501));assert(observation.snapshot(1,read).empty());
 observation.frame(2,active,true,1,3,t);assert(observation.snapshot(1,read).empty());
 auto encoded=verified_mission_actor_packet(1,2,7,3,published);assert(encoded.size()==64);std::memcpy(encoded.data(),"LLS8DN01",8);MissionActorSnapshot verified{};
 assert(parse_mission_actor_snapshot(encoded.data(),encoded.size(),verified)&&verified.candidate_revision==3);verified.seen=t;
 HostMissionCandidate mc{1,2,3,1,t};assert(mission_actor_candidate_matches(verified,active,mc,t));mc.seq=4;assert(!mission_actor_candidate_matches(verified,active,mc,t));
 assert(!parse_mission_actor_snapshot(encoded.data(),encoded.size()-1,verified));assert(verified_mission_actor_packet(1,2,7,0,published).empty());
 parse_mission_actor_snapshot(encoded.data(),encoded.size(),verified);verified.seen=t;
 MissionCoordinateMarkers markers;HostMissionRoute route{};std::unordered_map<uint32_t,Pose> native;uint32_t next=100;unsigned removed=0;
 auto make=[&](Pose p){native[next]=p;return next++;};auto owned=[&](uint32_t h,Pose p){return native.contains(h)&&near_coordinate(native[h],p);};auto update=[&](uint32_t h,Pose p){native[h]=p;};auto erase=[&](uint32_t h){assert(h!=100);native.erase(h);++removed;};
 markers.tick(true,actor_marker_snapshot(verified),route,t,make,owned,update,erase);assert(native.contains(100));native[100]={9,9,9,0};markers.tick(true,actor_marker_snapshot(verified),route,t,make,owned,update,erase);assert(next==101&&native[100].x==9&&removed==0);
 MissionActorSnapshot state{1,2,1,published,t};
 // An actor-only relay without a real LLS3 publication retains compatibility.
 auto filtered=state;
 HostMissionCandidate unnegotiated{1,2,0,0,t};
 restrict_mission_actor_candidate(filtered,active,unnegotiated,t);assert(filtered.actors.size()==1);
 auto requires_verified=verified;restrict_mission_actor_candidate(requires_verified,active,unnegotiated,t);assert(requires_verified.actors.empty());
 HostMissionCandidate published_candidate{1,2,0xffffffffu,1,t};assert(!accept_host_mission_candidate(published_candidate,unnegotiated,active,t)&&published_candidate.seq==0xffffffffu);
 HostMissionCandidate explicit_unknown{1,2,1,0,t};assert(accept_host_mission_candidate(published_candidate,explicit_unknown,active,t));auto explicit_filtered=state;restrict_mission_actor_candidate(explicit_filtered,active,published_candidate,t);assert(explicit_filtered.actors.empty());
 HostMissionCandidate mismatching{1,2,7,2,t};
 restrict_mission_actor_candidate(filtered,active,mismatching,t);assert(filtered.actors.empty()&&filtered.revision==state.revision);
 assert(!accept_mission_actors(filtered,state,active,t)); // pruned but same revision cannot return
 auto stale_candidate=mismatching;stale_candidate.candidate=1;filtered=state;
 restrict_mission_actor_candidate(filtered,active,stale_candidate,t+std::chrono::seconds(3));assert(filtered.actors.empty()&&filtered.revision==state.revision);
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

 if(argc==1){std::cout<<"Pure objective actor scope, hidden/reuse, marker ownership, verified wire and visual lifecycle PASS\n";return 0;}
 if(argc!=2)return 2;
 const unsigned port=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));if(!port||port==27890||port==27891||port>65535)return 2;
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
 // New native actors never use unverified v1 snapshots, but v1 relay interoperability remains tested above.
 uint8_t candidate=1;auto latest=[&](auto now){host.tick(a,now,"127.0.0.1",port);host.send_story_sample(true,now);host.send_mission_candidate(candidate,now);guest.tick(g,now,"127.0.0.1",port);guest.send_story_sample(false,now);guest.send_mission_candidate(0,now);};
 assert(until(latest,[&](auto now){return host.route_candidate_revision(candidate,now)!=0;}));
 auto v2=[&](auto now){latest(now);host.send_verified_mission_actors(published,candidate,now);guest.send_verified_mission_actors({},0,now);host.send_verified_mission_route(true,candidate,{77,78,8,0},now);guest.send_verified_mission_route(false,0,{},now);host.send_mission_coordinates(candidate,{{8,{65,66,8,0}}},now);guest.send_mission_coordinates(0,{},now);};
 assert(until(v2,[&](auto now){return guest.verified_mission_actors(now).actors.size()==1&&guest.mission_route(now).present&&guest.mission_coordinates(now).points.size()==1;}));
 const auto prior=guest.verified_mission_actors(Clock::now()).candidate_revision;candidate=2;
 assert(until(v2,[&](auto now){return guest.observed_host_mission(now)==2&&guest.verified_mission_actors(now).actors.empty();}));
 candidate=1;assert(until(v2,[&](auto now){auto x=guest.verified_mission_actors(now);return x.actors.size()==1&&x.candidate_revision!=prior;}));
 assert(until([&](auto now){both(now,false);},[&](auto now){return !guest.story(now).active&&guest.verified_mission_actors(now).actors.empty();}));
 std::cout<<"Actual legacy and verified objective actor/route/coordinate UDP snapshot, candidate change, clear and epoch teardown PASS\n";
}
