// SPDX-License-Identifier: GPL-3.0-only
// Actual loopback relay -> actual C++ guest parser and native draw gate.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
using namespace std::chrono;
int main(int argc,char** argv){
 if(argc!=2)return 2;const auto port=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));assert(port>=1024&&port<=65535&&port!=27890&&port!=27891);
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
 MissionCheckpoint a{{10,20,3,0},2,20,40,60},b{{50,20,3,0},2,20,40,60};
 auto host_update=[&](uint32_t seq,std::vector<MissionCheckpoint> pts){send_bytes(host,mission_checkpoint_packet(host_id,authority.epoch,seq,pts.empty()?0:1,pts.empty()?0:candidate.seq,pts));MissionCheckpointSnapshot out{};assert(receive(host,"LLSKDN00",[&](const uint8_t* d,size_t n){return parse_mission_checkpoints(d,n,out)&&out.id==host_id&&out.epoch==authority.epoch;}));return out;};
 uint32_t guest_seq=0;auto guest_poll=[&](){send_bytes(guest,mission_checkpoint_packet(guest_id,authority.epoch,++guest_seq,0,0,{}));MissionCheckpointSnapshot out{};assert(receive(guest,"LLSKDN00",[&](const uint8_t* d,size_t n){return parse_mission_checkpoints(d,n,out)&&out.id==host_id&&out.epoch==authority.epoch;}));return out;};
 GuestMissionVisualGate gate;GuestMissionVisualStamp stamp{guest_id,host_id,authority.epoch,candidate.seq,100,0};auto t=Clock::now();gate.frame(true,stamp,t);gate.frame(true,stamp,t+milliseconds(1));std::this_thread::sleep_for(milliseconds(2));
 const auto first=Clock::now();auto applied=host_update(1,{a});assert(applied.points.size()==1&&same_checkpoint(applied.points[0],a));auto guest_a=guest_poll();MissionCheckpointSnapshot cache{};auto at=Clock::now();assert(accept_mission_checkpoints(cache,guest_a,guest_authority,at));unsigned draws=0;auto draw=[&](const MissionCheckpoint& v){++draws;assert(same_checkpoint(v,a));};gate.frame(true,stamp,at);draw_mission_checkpoints(gate.allows(cache.id,cache.epoch,cache.candidate_revision,cache.seen,at),cache,own,at,draw);assert(draws==1);
 // New B arrives inside rate window, so the prior checkpoint is withdrawn.
 assert(Clock::now()-first<milliseconds(60));auto withdrawn=host_update(3,{b});assert(withdrawn.points.empty()&&withdrawn.revision!=guest_a.revision);auto guest_clear=guest_poll();assert(guest_clear.points.empty());at=Clock::now();assert(accept_mission_checkpoints(cache,guest_clear,guest_authority,at));
 std::this_thread::sleep_for(milliseconds(100));auto delayed=host_update(2,{a});assert(delayed.points.empty()&&delayed.revision==withdrawn.revision);auto still_clear=guest_poll();at=Clock::now();assert(!accept_mission_checkpoints(cache,still_clear,guest_authority,at)&&cache.points.empty());
 // Guest dies/changes local ped, old equal reply cannot requalify. A fresh
 // legitimate host B heartbeat is the only checkpoint that draws afterwards.
 gate.frame(false,stamp,at);++stamp.ped;at+=milliseconds(1);gate.frame(true,stamp,at);gate.frame(true,stamp,at+milliseconds(1));assert(!gate.allows(cache.id,cache.epoch,candidate.seq,cache.seen,at+milliseconds(1)));std::this_thread::sleep_for(milliseconds(3));
 auto current=host_update(4,{b});assert(current.points.size()==1&&same_checkpoint(current.points[0],b));auto guest_b=guest_poll();at=Clock::now();assert(accept_mission_checkpoints(cache,guest_b,guest_authority,at));gate.frame(true,stamp,at);assert(gate.allows(cache.id,cache.epoch,cache.candidate_revision,cache.seen,at));draw_mission_checkpoints(true,cache,own,at,[&](const MissionCheckpoint& v){assert(same_checkpoint(v,b));++draws;});assert(draws==2);
 close_socket(host);close_socket(guest);
#ifdef _WIN32
 WSACleanup();
#endif
 std::cout<<"Actual relay checkpoint reordered A withdrawn, B heartbeat and guest respawn draw gate PASS\n";
}
