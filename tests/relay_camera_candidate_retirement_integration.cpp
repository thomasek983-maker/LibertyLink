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
#ifdef _WIN32
 WSADATA w{};assert(WSAStartup(MAKEWORD(2,2),&w)==0);
#endif
 auto socket_for=[&](){auto s=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);assert(s!=invalid&&nonblocking(s));sockaddr_in a{};a.sin_family=AF_INET;a.sin_port=htons(uint16_t(port));assert(inet_pton(AF_INET,"127.0.0.1",&a.sin_addr)==1&&connect(s,reinterpret_cast<sockaddr*>(&a),sizeof(a))==0);return s;};
 auto emit=[](Socket s,const auto& b){assert(send(s,reinterpret_cast<const char*>(b.data()),int(b.size()),0)==int(b.size()));};
 auto receive=[](Socket s,int ms,auto consume){auto end=Clock::now()+std::chrono::milliseconds(ms);while(Clock::now()<end){std::array<uint8_t,1200>b{};auto n=recv(s,reinterpret_cast<char*>(b.data()),int(b.size()),0);if(n>=0&&consume(b.data(),size_t(n)))return true;std::this_thread::sleep_for(std::chrono::milliseconds(1));}return false;};
 Pose p{10,20,3,0};const uint64_t host=101,late=102;auto hs=socket_for(),gs=socket_for();
 auto register_peer=[&](Socket s,uint64_t who){emit(s,packet(who,1,p));assert(receive(s,150,[&](auto b,auto n){return n==Packet{}.size()&&!std::memcmp(b,"LLN3DN00",8)&&get64(b+8)==who;}));};
 register_peer(hs,host);emit(hs,story_sample_sequenced(host,true,1));HostStoryState h{};
 assert(receive(hs,150,[&](auto b,auto n){return parse_host_story(b,n,h)&&h.id==host&&h.active;}));
 auto set_candidate=[&](uint32_t seq,uint8_t candidate){emit(hs,mission_candidate_packet(host,h.epoch,seq,candidate));HostMissionCandidate v{};assert(receive(hs,150,[&](auto b,auto n){return parse_host_mission_candidate(b,n,v)&&v.id==host&&v.epoch==h.epoch&&v.candidate==candidate;}));};
 set_candidate(1,1);
 SceneCamera camera{host,h.epoch,1,1,{10,20,3,0,0,0,45},{}};
 emit(hs,scene_camera_packet("LLSCUP01",camera));SceneCamera observed{};
 assert(receive(hs,150,[&](auto b,auto n){return parse_scene_camera(b,n,"LLSCDN01",observed)&&observed.candidate==1;}));
 const auto first=Clock::now();
 std::this_thread::sleep_for(std::chrono::milliseconds(270));set_candidate(2,0);
 std::this_thread::sleep_for(std::chrono::milliseconds(270));set_candidate(3,1);
 // No new host camera sample was sent through both candidate transitions.
 // A newly registered guest must not see the old positive scene.
 register_peer(gs,late);
 assert(Clock::now()-first<std::chrono::milliseconds(700));
 emit(gs,scene_camera_packet("LLSCUP01",SceneCamera{late,h.epoch,1,0,{},{}}));
 SceneCamera late_camera{};
 if(!receive(gs,100,[&](auto b,auto n){return parse_scene_camera(b,n,"LLSCDN01",late_camera);})||late_camera.candidate!=0||late_camera.seq!=1){
  std::cerr<<"old camera payload resurrected after observed ambiguous candidate and late join\n";return 1;
 }
 // Updated receiver demotes a previous positive sample at the same sequence,
 // retains its original age, and rejects subsequent equal-sequence replay.
 auto t=Clock::now();h.seen=t;SceneCamera existing=camera;existing.seen=t-std::chrono::milliseconds(400);
 auto original_age=existing.seen;
 assert(accept_scene_camera(existing,late_camera,h,t)&&!existing.candidate&&existing.seen==original_age);
 assert(!accept_scene_camera(existing,camera,h,t));
 HostMissionCandidate ambiguous{host,h.epoch,2,0,t};
 auto newer=camera;newer.seq=2;
 assert(accept_scene_camera(existing,newer,h,t));
 restrict_scene_camera_candidate(existing,h,ambiguous,t);
 assert(!existing.candidate&&existing.seq==2);
 // Fresh host-side observation (not a replay) can recover.
 emit(hs,scene_camera_packet("LLSCUP01",camera)); // retired seq=1
 emit(gs,scene_camera_packet("LLSCUP01",SceneCamera{late,h.epoch,2,0,{},{}}));
 assert(!receive(gs,50,[&](auto b,auto n){SceneCamera v{};return parse_scene_camera(b,n,"LLSCDN01",v)&&v.candidate!=0;}));
 camera.seq=2;emit(hs,scene_camera_packet("LLSCUP01",camera));
 assert(receive(hs,100,[&](auto b,auto n){SceneCamera v{};return parse_scene_camera(b,n,"LLSCDN01",v)&&v.candidate==1&&v.seq==2;}));
 emit(gs,scene_camera_packet("LLSCUP01",SceneCamera{late,h.epoch,3,0,{},{}}));
 assert(receive(gs,100,[&](auto b,auto n){SceneCamera v{};return parse_scene_camera(b,n,"LLSCDN01",v)&&v.candidate==1&&v.seq==2;}));
 close_socket(hs);close_socket(gs);
#ifdef _WIN32
 WSACleanup();
#endif
 std::cout<<"Retired candidate camera did not resurrect for late guest\n";
}
