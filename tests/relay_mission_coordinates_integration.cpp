// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){
 auto t=Clock::now();HostStoryState story{10,7,true,t};MissionCoordinateObservation observer;observer.available(true);
 observer.frame(true,story,1,5,t);observer.observe("roman1",10,{10,2,3,0},t);observer.observe("ROMAN1",11,{11,2,3,0},t);observer.observe("main",12,{12,2,3,0},t);
 auto read=[](uint32_t h,Pose& p){p={float(h),2,3,0};return h==10?CoordinateVisibility::Visible:CoordinateVisibility::Hidden;};
 auto points=observer.snapshot(read);assert(points.size()==1&&points[0].pose.x==10);uint32_t old=points[0].serial;
 observer.observe("main",10,{10,2,3,0},t);assert(observer.snapshot(read).empty()); // unrelated reuse retires old ref
 observer.observe("roman1",10,{10,2,3,0},t);points=observer.snapshot(read);assert(points.size()==1&&points[0].serial!=old);
 observer.forget(10);assert(observer.snapshot(read).empty());observer.observe("roman1",10,{10,2,3,0},t);
 observer.frame(true,story,2,6,t);assert(observer.snapshot(read).empty());observer.frame(true,story,1,7,t);assert(observer.snapshot(read).empty());
 observer.observe("roman1",10,{9,2,3,0},t);assert(observer.snapshot(read).empty()); // unrelated returned coordinate cannot leak
 observer.observe("roman1",10,{10,2,3,0},t);assert(observer.snapshot(read).size()==1);observer.frame(true,story,1,7,t+std::chrono::milliseconds(501));assert(observer.snapshot(read).empty());
 observer.observe("roman1",10,{10,2,3,0},t+std::chrono::milliseconds(501));assert(observer.snapshot(read).size()==1);observer.frame(false,story,1,7,t+std::chrono::milliseconds(501));assert(observer.snapshot(read).empty());
 observer.observe("roman1",10,{10,2,3,0},t);observer.frame(true,story,1,7,t);assert(observer.snapshot(read).empty()); // no capture when guest/inactive
 observer.available(false);observer.observe("roman1",10,{10,2,3,0},t);observer.frame(true,story,1,7,t);assert(observer.snapshot(read).empty());
 points={{1,{1,2,3,0}},{2,{4,5,6,0}}};auto b=mission_coordinate_packet(10,7,9,1,5,points);assert(b.size()==64);std::memcpy(b.data(),"LLSBDN00",8);MissionCoordinateSnapshot v{};
 assert(parse_mission_coordinates(b.data(),b.size(),v)&&v.candidate_revision==5&&v.points.size()==2);v.seen=t;
 b[25]=0;MissionCoordinateSnapshot invalid{};assert(!parse_mission_coordinates(b.data(),b.size(),invalid));b[25]=1;
 b[31]=0;assert(!parse_mission_coordinates(b.data(),b.size(),invalid));b[31]=5;
 actor_put32(b.data()+48,1);assert(!parse_mission_coordinates(b.data(),b.size(),invalid));actor_put32(b.data()+48,2);
 actor_put32(b.data()+52,0x7fc00000);assert(!parse_mission_coordinates(b.data(),b.size(),invalid));actor_put32(b.data()+52,fbits(4.f));
 assert(!parse_mission_coordinates(b.data(),b.size()-1,invalid));HostMissionCandidate mc{10,7,5,1,t};MissionCoordinateSnapshot stored{};
 assert(accept_mission_coordinates(stored,v,story,t)&&coordinate_candidate_matches(stored,story,mc,t));mc.candidate=2;mc.seq=6;restrict_coordinates(stored,story,mc,t);assert(stored.points.empty());
 mc.candidate=1;mc.seq=7;assert(!accept_mission_coordinates(stored,v,story,t));
 // The renderer owns only its own markers. Host route duplication is suppressed;
 // a reused local native handle is abandoned, never updated/deleted.
 MissionCoordinateMarkers markers;HostMissionRoute route{};std::unordered_map<uint32_t,Pose> native{{100,{9,9,9,0}}};uint32_t next=200;unsigned removals=0,updates=0;
 auto create=[&](Pose p){native.emplace(next,p);return next++;};auto owned=[&](uint32_t h,Pose p){auto i=native.find(h);return i!=native.end()&&near_coordinate(i->second,p);};
 auto update=[&](uint32_t h,Pose p){assert(h!=100);native[h]=p;++updates;};auto remove=[&](uint32_t h){assert(h!=100);native.erase(h);++removals;};
 markers.tick(true,v,route,t,create,owned,update,remove);assert(native.size()==3&&native.contains(200)&&native.contains(201));
 v.points[0].pose.x=3;v.seen=t+std::chrono::milliseconds(300);markers.tick(true,v,route,v.seen,create,owned,update,remove);assert(updates==1&&native[200].x==3);
 native[201]={99,99,99,0};v.seen+=std::chrono::milliseconds(300);markers.tick(true,v,route,v.seen,create,owned,update,remove);assert(native.contains(201)&&native[201].x==99&&!native.contains(202)&&removals==0);
 route.id=v.id;route.epoch=v.epoch;route.verified=route.present=true;route.candidate_revision=v.candidate_revision;route.pose=v.points[0].pose;
 markers.tick(true,v,route,v.seen,create,owned,update,remove);assert(!native.contains(200)&&removals==1); // existing route marker not touched
 markers.tick(false,v,route,v.seen,create,owned,update,remove);assert(!native.contains(202)&&native.contains(100)&&native.contains(201)&&next==202);
 // Creation failure remains latched even if an overlapping route masks/unmasks the same serial.
 MissionCoordinateMarkers failed;unsigned attempts=0;HostMissionRoute none{};auto fail_create=[&](Pose){++attempts;return uint32_t(0);};
 v.points={{3,{1,2,3,0}}};failed.tick(true,v,none,v.seen,fail_create,owned,update,remove);failed.tick(true,v,none,v.seen,fail_create,owned,update,remove);assert(attempts==1);
 route.pose=v.points[0].pose;failed.tick(true,v,route,v.seen,fail_create,owned,update,remove);failed.tick(true,v,none,v.seen,fail_create,owned,update,remove);assert(attempts==1);
 v.points.clear();failed.tick(true,v,none,v.seen,fail_create,owned,update,remove);v.points={{4,{1,2,3,0}}};failed.tick(true,v,none,v.seen,fail_create,owned,update,remove);assert(attempts==2);
 if(argc==1){std::cout<<"Pure script scope, hidden/removal, candidate-bound coordinate wire, local marker ownership/route dedup PASS\n";return 0;}
 if(argc!=2)return 2;
 const unsigned port=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));if(!port||port==27890||port==27891||port>65535)return 2;
 Client host,guest;Pose a{10,10,5,0},g{15,15,5,0};uint8_t candidate=1;std::vector<MissionCoordinate> current{{1,{50,60,8,0}},{2,{70,80,9,0}}};
 auto until=[&](auto tick,auto check){auto deadline=Clock::now()+std::chrono::seconds(8);while(Clock::now()<deadline){auto now=Clock::now();tick(now);if(check(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(25));}return false;};
 auto host_only=[&](auto now){host.tick(a,now,"127.0.0.1",port);host.send_story_sample(true,now);host.send_mission_candidate(candidate,now);};
 assert(until(host_only,[&](auto now){return host.connected(now)&&host.story(now).id==host.identity()&&host.route_candidate_revision(candidate,now);}));
 auto both=[&](auto now,bool active){host.tick(a,now,"127.0.0.1",port);host.send_story_sample(active,now);host.send_mission_candidate(candidate,now);guest.tick(g,now,"127.0.0.1",port);guest.send_story_sample(false,now);guest.send_mission_candidate(0,now);};
 auto publish=[&](auto now){both(now,true);host.send_mission_coordinates(candidate,current,now);guest.send_mission_coordinates(candidate,{{3,{999,999,1,0}}},now);host.send_verified_mission_route(true,candidate,{100,100,8,0},now);guest.send_verified_mission_route(false,0,{},now);};
 assert(until(publish,[&](auto now){auto x=guest.mission_coordinates(now);return guest.connected(now)&&x.id==host.identity()&&x.points.size()==2&&x.points[0].pose.x==50&&guest.mission_route(now).present;}));
 auto rev=guest.mission_coordinates(Clock::now()).candidate_revision;current.erase(current.begin());
 assert(until(publish,[&](auto now){auto x=guest.mission_coordinates(now);return x.points.size()==1&&x.points[0].serial==2;}));
 candidate=2;current.clear();assert(until(publish,[&](auto now){return guest.observed_host_mission(now)==2&&guest.mission_coordinates(now).points.empty();}));
 candidate=1;current={{3,{90,91,9,0}}};assert(until(publish,[&](auto now){auto x=guest.mission_coordinates(now);return x.points.size()==1&&x.candidate_revision!=rev&&x.points[0].pose.x==90;}));
 const auto epoch=guest.story(Clock::now()).epoch;
 assert(until([&](auto now){both(now,false);},[&](auto now){return !guest.story(now).active&&guest.story(now).epoch!=epoch&&guest.mission_coordinates(now).points.empty();}));
 guest.disconnect();assert(guest.mission_coordinates(Clock::now()).points.empty());
 std::cout<<"Actual C++ -> Go -> C++ coordinate/route coexistence, removal, candidate revision and epoch teardown PASS\n";
}
