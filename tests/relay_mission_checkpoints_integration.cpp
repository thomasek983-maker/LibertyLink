#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){
 auto t=Clock::now();HostStoryState h{};h.id=100;h.epoch=5;h.active=true;h.seen=t;HostMissionCandidate m{};m.id=h.id;m.epoch=h.epoch;m.candidate=1;m.seq=10;m.seen=t;
 MissionCheckpointObservation o;o.available(true);o.frame(true,h,1,10,t);o.observe("roman1",{10,20,3,0},2,20,40,60,t);o.observe("roman1",{10,20,3,0},2,20,40,60,t);o.observe("Roman2",{12,20,3,0},2,20,40,60,t);o.observe("roman1",{10,20,3,0},2,256,40,60,t);o.observe("roman1",{10,20,3,0},101,20,40,60,t);assert(o.snapshot(t).size()==1);auto points=o.snapshot(t);
 assert(o.snapshot(t+std::chrono::milliseconds(200)).empty());o.frame(true,h,1,10,t);o.observe("roman1",{10,20,3,0},2,20,40,60,t);o.frame(true,h,1,11,t);assert(o.snapshot(t).empty());
 auto b=mission_checkpoint_packet(100,5,1,1,10,points);assert(b.size()==52);std::memcpy(b.data(),"LLSKDN00",8);MissionCheckpointSnapshot v{};assert(parse_mission_checkpoints(b.data(),b.size(),v)&&v.points[0].r==20&&v.points[0].radius==2);b[51]=1;assert(!parse_mission_checkpoints(b.data(),b.size(),v));b[51]=0;
 MissionCheckpointSnapshot cur{};assert(accept_mission_checkpoints(cur,v,h,t));assert(checkpoint_candidate_matches(cur,h,m,t));int count=0;auto draw=[&](auto){++count;};draw_mission_checkpoints(true,cur,{10,20,3,0},t,draw);assert(count==1);draw_mission_checkpoints(true,cur,{300,20,3,0},t,draw);draw_mission_checkpoints(true,cur,{10,20,3,0},t+std::chrono::milliseconds(400),draw);draw_mission_checkpoints(false,cur,{10,20,3,0},t,draw);assert(count==1);m.seq=11;restrict_checkpoints(cur,h,m,t);assert(cur.points.empty());assert(!accept_mission_checkpoints(cur,v,h,t));
 std::cout<<"Checkpoint actual draw observation, wire, scope, expiry and distance PASS\n";
 if(argc==1)return 0;if(argc!=2)return 2;const auto port=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));assert(port&&port!=27890&&port!=27891);Client host,guest;Pose p{10,20,3,0};uint8_t candidate=1;bool publish=true;
 auto tick=[&](auto now){for(auto* c:{&host,&guest}){c->tick(p,now,"127.0.0.1",port);c->send_story_sample(c==&host,now);c->send_mission_candidate(c==&host?candidate:0,now);}host.send_mission_checkpoints(candidate,publish?points:std::vector<MissionCheckpoint>{},now);guest.send_mission_checkpoints(0,{},now);};
 auto until=[&](auto check){auto deadline=Clock::now()+std::chrono::seconds(6);while(Clock::now()<deadline){auto now=Clock::now();tick(now);if(check(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(25));}return false;};
 assert(until([&](auto now){auto cp=guest.mission_checkpoints(now);return cp.candidate==1&&cp.points.size()==1&&cp.points[0].g==40;}));auto rev=guest.mission_checkpoints(Clock::now()).candidate_revision;candidate=2;assert(until([&](auto now){return guest.mission_checkpoints(now).candidate==2;}));candidate=1;assert(until([&](auto now){auto c=guest.mission_checkpoints(now);return c.candidate==1&&c.candidate_revision!=rev;}));publish=false;assert(until([&](auto now){auto c=guest.mission_checkpoints(now);return c.id&&c.points.empty();}));std::cout<<"Actual relay world checkpoint candidate retry and withdrawal PASS\n";
}
