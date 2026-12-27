// SPDX-License-Identifier: GPL-3.0-only
// Actual loopback relay -> actual C++ actor parser, local visual/combat gate.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
using namespace std::chrono;
int main(int argc,char** argv){
 if(argc!=2&&argc!=3)return 2;const auto port=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));assert(port>=1024&&port<=65535&&port!=27890&&port!=27891);
#ifdef _WIN32
 WSADATA wsa{};assert(WSAStartup(MAKEWORD(2,2),&wsa)==0);
#endif
 sockaddr_in addr{};addr.sin_family=AF_INET;addr.sin_port=htons(uint16_t(port));assert(inet_pton(AF_INET,"127.0.0.1",&addr.sin_addr)==1);
 auto make=[&](){Socket fd=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);assert(fd!=invalid&&connect(fd,reinterpret_cast<const sockaddr*>(&addr),sizeof(addr))==0&&nonblocking(fd));return fd;};
 Socket host=make(),guest=make();const uint64_t host_id=10001,guest_id=10002;Pose own{10,20,3,0};
 auto send_bytes=[](Socket fd,const auto& data){assert(send(fd,reinterpret_cast<const char*>(data.data()),static_cast<int>(data.size()),0)==static_cast<int>(data.size()));};
 auto receive=[&](Socket fd,std::string_view magic,auto parse){std::array<uint8_t,65536> data{};const auto stop=Clock::now()+seconds(1);while(Clock::now()<stop){auto n=recv(fd,reinterpret_cast<char*>(data.data()),static_cast<int>(data.size()),0);if(n>=8&&std::memcmp(data.data(),magic.data(),8)==0&&parse(data.data(),size_t(n)))return true;std::this_thread::sleep_for(milliseconds(1));}return false;};
 auto pose_in=[&](Socket fd,uint64_t id){send_bytes(fd,packet(id,1,own));assert(receive(fd,"LLN3DN00",[&](const uint8_t* d,size_t n){return n==Packet{}.size()&&get64(d+8)==id;}));};
 pose_in(host,host_id);send_bytes(host,story_sample_sequenced(host_id,true,1));HostStoryState authority{};assert(receive(host,"LLS1DN00",[&](const uint8_t* d,size_t n){return parse_host_story(d,n,authority)&&authority.id==host_id&&authority.active;}));
 pose_in(guest,guest_id);send_bytes(guest,story_sample_sequenced(guest_id,false,1));HostStoryState guest_authority{};assert(receive(guest,"LLS1DN00",[&](const uint8_t* d,size_t n){return parse_host_story(d,n,guest_authority)&&guest_authority.id==host_id&&guest_authority.epoch==authority.epoch&&guest_authority.active;}));
 send_bytes(host,mission_candidate_packet(host_id,authority.epoch,1,1));HostMissionCandidate candidate{};assert(receive(host,"LLS3DN00",[&](const uint8_t* d,size_t n){return parse_host_mission_candidate(d,n,candidate)&&candidate.id==host_id&&candidate.candidate==1&&candidate.seq;}));
 MissionCoordinate a{17,{10,20,3,0}},b{18,{12,20,3,0}},moved=a;moved.pose.x=40;
 auto host_update=[&](uint32_t seq,std::vector<MissionCoordinate> points){send_bytes(host,mission_coordinate_packet(host_id,authority.epoch,seq,points.empty()?0:1,points.empty()?0:candidate.seq,points));MissionCoordinateSnapshot out{};assert(receive(host,"LLSBDN00",[&](const uint8_t* d,size_t n){return parse_mission_coordinates(d,n,out)&&out.id==host_id&&out.epoch==authority.epoch;}));return out;};
 uint32_t guest_seq=0;auto guest_poll=[&](){send_bytes(guest,mission_coordinate_packet(guest_id,authority.epoch,++guest_seq,0,0,{}));MissionCoordinateSnapshot out{};assert(receive(guest,"LLSBDN00",[&](const uint8_t* d,size_t n){return parse_mission_coordinates(d,n,out)&&out.id==host_id&&out.epoch==authority.epoch;}));return out;};
 GuestMissionVisualGate gate;GuestMissionVisualStamp stamp{guest_id,host_id,authority.epoch,candidate.seq,100,0};auto t=Clock::now();gate.frame(true,stamp,t);gate.frame(true,stamp,t+milliseconds(1));std::this_thread::sleep_for(milliseconds(2));
 MissionCoordinateMarkers markers;HostMissionRoute route{};std::unordered_map<uint32_t,Pose> native;uint32_t next=100;auto create=[&](Pose p){native[next]=p;return next++;};auto owned=[&](uint32_t h,Pose p){return native.contains(h)&&near_coordinate(native[h],p);};auto update=[&](uint32_t h,Pose p){native[h]=p;};auto remove=[&](uint32_t h){native.erase(h);};
 MissionCoordinateSnapshot cache{};auto consume=[&](MissionCoordinateSnapshot sample){auto at=Clock::now();assert(accept_mission_coordinates(cache,sample,guest_authority,at));gate.frame(true,stamp,at);markers.tick(gate.allows(cache.id,cache.epoch,cache.candidate_revision,cache.seen,at),cache,route,at,create,owned,update,remove);};
 const auto first=Clock::now();auto applied=host_update(1,{a,b});assert(applied.points.size()==2);auto guest_a=guest_poll();consume(guest_a);assert(native.contains(100)&&native.contains(101)&&native[100].x==10);
 assert(Clock::now()-first<milliseconds(140));auto withdrawn=host_update(3,{moved,b});
 if(argc==3){assert(withdrawn.points.size()==2&&withdrawn.points[0].pose.x==10);std::this_thread::sleep_for(milliseconds(170));auto delayed=host_update(2,{a,b});assert(delayed.revision!=guest_a.revision&&delayed.points[0].pose.x==10);consume(guest_poll());assert(native.contains(100)&&native[100].x==10);std::cout<<"Original relay delayed older objective marker resurrected REPRO\n";close_socket(host);close_socket(guest);return 0;}
 assert(withdrawn.points.size()==1&&withdrawn.points[0].serial==18&&withdrawn.revision!=guest_a.revision);consume(guest_poll());assert(!native.contains(100)&&native.contains(101));
 std::this_thread::sleep_for(milliseconds(170));auto delayed=host_update(2,{a,b});assert(delayed.points.size()==1&&delayed.points[0].serial==18&&delayed.revision==withdrawn.revision);assert(!accept_mission_coordinates(cache,guest_poll(),guest_authority,Clock::now()));assert(!native.contains(100)&&native.contains(101));
 auto at=Clock::now();gate.frame(false,stamp,at);markers.tick(false,cache,route,at,create,owned,update,remove);assert(native.empty());++stamp.ped;at+=milliseconds(1);gate.frame(true,stamp,at);gate.frame(true,stamp,at+milliseconds(1));std::this_thread::sleep_for(milliseconds(3));auto current=host_update(4,{moved,b});assert(current.points.size()==2&&current.points[0].pose.x==40);consume(guest_poll());assert(native.size()==2&&native.contains(102)&&native[102].x==40);
 close_socket(host);close_socket(guest);
#ifdef _WIN32
 WSACleanup();
#endif
 std::cout<<"Actual relay coordinate ordering: old marker withdrawn, delayed replay denied, fresh scene requalified PASS\n";
}
