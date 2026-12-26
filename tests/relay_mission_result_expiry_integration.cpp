// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
using namespace std::chrono;

int main(int argc,char** argv){
 if(argc!=2)return 2;
#ifdef _WIN32
 WSADATA ws{};assert(WSAStartup(MAKEWORD(2,2),&ws)==0);
#endif
 const unsigned port=unsigned(std::strtoul(argv[1],nullptr,10));
 auto dial=[&](){Socket s=socket(AF_INET,SOCK_DGRAM,0);assert(s!=invalid);sockaddr_in a{};a.sin_family=AF_INET;a.sin_port=htons(uint16_t(port));assert(inet_pton(AF_INET,"127.0.0.1",&a.sin_addr)==1);assert(connect(s,reinterpret_cast<sockaddr*>(&a),sizeof(a))==0&&nonblocking(s));return s;};
 auto write=[](Socket s,const auto& bytes){assert(send(s,reinterpret_cast<const char*>(bytes.data()),int(bytes.size()),0)==int(bytes.size()));};
 auto read=[](Socket s,std::string_view prefix){
  auto until=Clock::now()+seconds(2);
  while(Clock::now()<until){
   std::array<uint8_t,1200> b{};const auto n=recv(s,reinterpret_cast<char*>(b.data()),int(b.size()),0);
   if(n>=int(prefix.size())&&std::memcmp(b.data(),prefix.data(),prefix.size())==0)return std::vector<uint8_t>(b.begin(),b.begin()+n);
   if(n<0)std::this_thread::sleep_for(milliseconds(5));
  }
  assert(false&&"relay response timed out");return std::vector<uint8_t>{};
 };
 const Socket host=dial(),guest=dial();const uint64_t hid=100,gid=200;Pose p{10,10,5,0};
 write(host,packet(hid,1,p));read(host,"LLN3DN00");
 auto story=[&](bool active,uint32_t seq){write(host,story_sample_sequenced(hid,active,seq));auto b=read(host,"LLS1DN00");HostStoryState state{};assert(parse_host_story(b.data(),b.size(),state));return state;};
 auto authority=story(true,1);assert(authority.active&&authority.id==hid);const auto epoch=authority.epoch;
 write(guest,packet(gid,1,p));read(guest,"LLN3DN00");
 const MissionResult original{hid,epoch,19,1,1,Clock::now()};
 write(host,mission_result_packet(hid,original));read(host,"LLS7DN0");
 auto poll=[&](){write(guest,mission_result_packet(gid));return read(guest,"LLS7DN0");};
 auto old_packet=poll();MissionResult old{};assert(parse_mission_result(old_packet.data(),old_packet.size(),old)&&old.status==1&&!old.terminal_only);
 auto end=Clock::now()+milliseconds(8200);uint32_t seq=2;
 while(Clock::now()<end){
  std::this_thread::sleep_for(milliseconds(300));write(host,packet(hid,seq,p));write(guest,packet(gid,seq,p));authority=story(false,seq++);assert(!authority.active&&authority.id==hid&&authority.epoch==next_story_epoch(epoch));
 }
 auto expired_packet=poll();MissionResult expired{};
 assert(parse_mission_result(expired_packet.data(),expired_packet.size(),expired));
 // A late/rejoining client has no cached result. Deliver the actual relay
 // expiry response first, then the actual older UDP response out of order.
 MissionResult cache{};accept_mission_result(cache,expired,authority,Clock::now());
 assert(!accept_mission_result(cache,old,authority,Clock::now())&&"expired inactive mission result resurrected by delayed UDP response");
 assert(cache.terminal_only&&cache.status==1&&cache.epoch==epoch);
 std::this_thread::sleep_for(milliseconds(30));authority=story(true,seq);
 assert(authority.active&&authority.epoch!=epoch);
 assert(!accept_mission_result(cache,old,authority,Clock::now()));
 auto clear=poll();MissionResult clear_result{};assert(parse_mission_result(clear.data(),clear.size(),clear_result)&&!clear_result.status);
 close_socket(host);close_socket(guest);
#ifdef _WIN32
 WSACleanup();
#endif
 std::cout<<"Real relay inactive result expiry + delayed original response suppression + fresh attempt passed\n";
}
