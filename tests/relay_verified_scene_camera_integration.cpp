#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){
 auto t=Clock::now();SceneCameraObservation o;o.available(true);o.scope(100,5,10);o.active("roman1",123,true);o.scripted("roman1",true);assert(o.verified_camera(1,10)==123);
 o.scope(100,5,11);assert(!o.verified_camera(1,11)&&o.local_scene());o.active("roman1",321,true);assert(!o.verified_camera(1,11));o.scripted("roman1",true);assert(o.verified_camera(1,11)==321);o.scope(0,0,0);assert(!o.verified_camera(1,11)&&o.local_scene());
 HostStoryState h{};h.id=100;h.epoch=5;h.active=true;h.seen=t;HostMissionCandidate m{};m.id=h.id;m.epoch=h.epoch;m.candidate=1;m.seq=10;m.seen=t;
 SceneCamera sample{100,5,1,1,{10,20,3,0,0,0,45},t,10,true},out{};
 auto b=verified_scene_camera_packet("LLSCDN02",sample);assert(parse_scene_camera(b.data(),b.size(),"LLSCDN02",out)&&out.candidate_revision==10&&out.verified);b[59]=0;assert(!parse_scene_camera(b.data(),b.size(),"LLSCDN02",out));
 SceneCamera cur{};assert(accept_scene_camera(cur,sample,h,t));assert(verified_scene_camera_matches(cur,h,m,t));m.seq=12;restrict_scene_camera_candidate(cur,h,m,t);assert(!cur.candidate&&cur.seq==1);sample.seq=2;assert(accept_scene_camera(cur,sample,h,t));restrict_scene_camera_candidate(cur,h,m,t);assert(!cur.candidate);sample.seq=3;sample.candidate_revision=12;assert(accept_scene_camera(cur,sample,h,t)&&verified_scene_camera_matches(cur,h,m,t));
 SceneCamera old=sample;old.seq=4;old.verified=false;old.candidate_revision=0;assert(!accept_scene_camera(cur,old,h,t));
 SceneCameraSpectator mirror;int creates=0,releases=0,applies=0;auto step=[&](SceneCamera s){mirror.tick(true,false,s,{10,20,3,0},t,[](uint32_t){return true;},[&](const SceneCamera&){++creates;return 99u;},[&](uint32_t,const SceneCamera&){++applies;},[&](uint32_t,bool restore){assert(restore);++releases;});};step(sample);step(sample);assert(creates==1&&applies==1);sample.candidate_revision=13;step(sample);assert(releases==1);step(sample);assert(creates==2);
 std::cout<<"Verified camera scope, wire, delayed revision, legacy downgrade and spectator retirement PASS\n";
 if(argc==1)return 0;if(argc!=2)return 2;const auto port=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));assert(port&&port!=27890&&port!=27891);
 Client host,guest,legacy;Pose p{10,20,3,0};sample={0,0,0,1,{10,20,3,0,0,0,45},{}};
 uint8_t candidate=1;bool send_camera=true;auto tick=[&](auto now){for(auto* c:{&host,&guest,&legacy}){c->tick(p,now,"127.0.0.1",port);c->send_story_sample(c==&host,now);c->send_mission_candidate(c==&host?candidate:0,now);}sample.candidate=candidate;sample.candidate_revision=host.route_candidate_revision(candidate,now);host.send_verified_scene_camera(send_camera?sample:SceneCamera{},now);guest.send_verified_scene_camera({},now);legacy.send_scene_camera({},now);};
 auto until=[&](auto check){auto deadline=Clock::now()+std::chrono::seconds(6);while(Clock::now()<deadline){auto now=Clock::now();tick(now);if(check(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(25));}return false;};
 assert(until([&](auto now){return guest.verified_scene_camera(now).candidate==1&&legacy.scene_camera(now).id&&!legacy.scene_camera(now).candidate;}));
 auto rev=guest.verified_scene_camera(Clock::now()).candidate_revision;candidate=2;assert(until([&](auto now){return guest.verified_scene_camera(now).candidate==2;}));candidate=1;assert(until([&](auto now){auto c=guest.verified_scene_camera(now);return c.candidate==1&&c.candidate_revision!=rev;}));send_camera=false;assert(until([&](auto now){auto c=guest.verified_scene_camera(now);return c.id&&!c.candidate;}));
 std::cout<<"Verified scene camera actual relay revision change, legacy isolation, and end PASS\n";
}
