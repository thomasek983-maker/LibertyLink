// SPDX-License-Identifier: GPL-3.0-only
// Actual private loopback relay regression. No GTA or fixed default ports.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
using namespace std::chrono;
int main(int argc,char** argv){
 if(argc!=3)return 2;
 const unsigned port=unsigned(std::strtoul(argv[1],nullptr,10));
 const std::string_view mode=argv[2];
 if(port<1024||port>65535||port==27890||port==27891||(mode!="legacy"&&mode!="verified"))return 2;
 const bool verified=mode=="verified";
#ifdef _WIN32
 WSADATA ws{};assert(WSAStartup(MAKEWORD(2,2),&ws)==0);
#endif
 auto dial=[&](){
  Socket s=socket(AF_INET,SOCK_DGRAM,0);assert(s!=invalid);
  sockaddr_in a{};a.sin_family=AF_INET;a.sin_port=htons(uint16_t(port));
  assert(inet_pton(AF_INET,"127.0.0.1",&a.sin_addr)==1);
  assert(connect(s,reinterpret_cast<sockaddr*>(&a),sizeof(a))==0&&nonblocking(s));return s;
 };
 auto write=[](Socket s,const auto& bytes){assert(send(s,reinterpret_cast<const char*>(bytes.data()),int(bytes.size()),0)==int(bytes.size()));};
 auto read=[](Socket s,std::string_view prefix){
  auto until=Clock::now()+seconds(2);
  while(Clock::now()<until){
   std::array<uint8_t,1200> b{};auto n=recv(s,reinterpret_cast<char*>(b.data()),int(b.size()),0);
   if(n>=int(prefix.size())&&!std::memcmp(b.data(),prefix.data(),prefix.size()))return std::vector<uint8_t>(b.begin(),b.begin()+n);
   if(n<0)std::this_thread::sleep_for(milliseconds(5));
  }
  assert(false&&"relay response timeout");return std::vector<uint8_t>{};
 };
 auto response=[&](Socket s){auto b=read(s,verified?"LLS7DN":"LLS7DN");MissionResult r{};
  assert(b.size()==(verified?verified_mission_result_size:mission_result_size)&&parse_mission_result(b.data(),b.size(),r));return r;
 };
 const uint64_t hid=100,gid=200,lid=300;
 const Socket host=dial(),guest=dial();
 Pose p{10,10,5,0};
 write(host,packet(hid,1,p));read(host,"LLN3DN00");
 auto story=[&](bool active,uint32_t seq){
  write(host,story_sample_sequenced(hid,active,seq));auto b=read(host,"LLS1DN00");
  HostStoryState s{};assert(parse_host_story(b.data(),b.size(),s));s.seen=Clock::now();return s;
 };
 auto authority=story(true,1);assert(authority.id==hid&&authority.active&&authority.epoch);
 const auto epoch=authority.epoch;
 HostMissionCandidate witness{};
 write(host,mission_candidate_packet(hid,epoch,1,2));auto c=read(host,"LLS3DN00");
 assert(parse_host_mission_candidate(c.data(),c.size(),witness)&&witness.candidate==2&&witness.seq);witness.seen=Clock::now();
 write(guest,packet(gid,1,p));read(guest,"LLN3DN00");
 MissionResult event{hid,epoch,19,2,1,Clock::now(),false,verified?witness.seq:0};
 auto send_event=[&](){if(verified)write(host,verified_mission_result_packet(hid,event));else write(host,mission_result_packet(hid,event));};
 auto poll=[&](Socket s,uint64_t id){if(verified)write(s,verified_mission_result_packet(id));else write(s,mission_result_packet(id));return response(s);};
 send_event();auto initial=response(host);assert(initial.status==1&&!initial.terminal_only);
 auto delayed=poll(guest,gid);assert(delayed.status==1&&!delayed.terminal_only&&delayed.epoch==epoch);
 close_socket(guest);
 // Keep the host alive in the immediate inactive epoch past presentation TTL.
 auto end=Clock::now()+milliseconds(8300);uint32_t seq=2;
 while(Clock::now()<end){
  std::this_thread::sleep_for(milliseconds(300));write(host,packet(hid,seq,p));authority=story(false,seq++);
  assert(!authority.active&&authority.id==hid&&authority.epoch==next_story_epoch(epoch));
 }
 // A new registered endpoint has no previous candidate witness or cache.
 const Socket late=dial();write(late,packet(lid,1,p));read(late,"LLN3DN00");
 auto expired=poll(late,lid);
 assert(expired.status==1&&expired.terminal_only&&expired.id==hid&&expired.epoch==epoch&&expired.seq==19&&expired.candidate_revision==event.candidate_revision);
 const auto now=Clock::now();MissionResult cache{};
 assert(accept_relay_mission_result(cache,expired,authority,{},now)&&cache.terminal_only);
 witness.seen=now; // even a delayed valid candidate cannot resurrect presentation
 assert(!accept_relay_mission_result(cache,delayed,authority,witness,now)&&cache.terminal_only);
 send_event();auto repeated=response(host);assert(repeated.terminal_only&&repeated.seq==19);
 assert(accept_relay_mission_result(cache,repeated,authority,{},Clock::now())&&cache.seen==now);
 std::this_thread::sleep_for(milliseconds(30));authority=story(true,seq);
 assert(authority.active&&authority.epoch!=epoch);
 assert(!accept_relay_mission_result(cache,expired,authority,{},Clock::now()));
 auto cleared=poll(late,lid);assert(!cleared.status);
 close_socket(host);close_socket(late);
#ifdef _WIN32
 WSACleanup();
#endif
 std::cout<<"REAL RELAY "<<mode<<": expired inactive receipt, late new endpoint, delayed packet, replay and fresh retry PASS\n";
}
