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
 MissionCheckpoint a{{10,20,3,0},2,20,40,60},b{{50,20,3,0},2,20,40,60};
 auto host_update=[&](uint32_t seq,std::vector<MissionCheckpoint> pts){send_bytes(host,mission_checkpoint_packet(host_id,authority.epoch,seq,pts.empty()?0:1,pts.empty()?0:candidate.seq,pts));MissionCheckpointSnapshot out{};assert(receive(host,"LLSKDN00",[&](const uint8_t* d,size_t n){return parse_mission_checkpoints(d,n,out)&&out.id==host_id&&out.epoch==authority.epoch;}));return out;};
 uint32_t guest_seq=0;auto guest_poll=[&](){send_bytes(guest,mission_checkpoint_packet(guest_id,authority.epoch,++guest_seq,0,0,{}));MissionCheckpointSnapshot out{};assert(receive(guest,"LLSKDN00",[&](const uint8_t* d,size_t n){return parse_mission_checkpoints(d,n,out)&&out.id==host_id&&out.epoch==authority.epoch;}));return out;};
 auto original=host_update(1,{a});assert(original.points.size()==1);const auto publication=Clock::now();
 if(argc==3){auto old=guest_poll();assert(old.points.size()==1&&!old.age_stamped);Client late;auto stop=Clock::now()+milliseconds(300);while(Clock::now()<stop){auto now=Clock::now();late.tick(own,now,"127.0.0.1",port);late.send_story_sample(false,now);late.send_mission_candidate(0,now);late.send_mission_checkpoints(0,{},now);std::this_thread::sleep_for(milliseconds(10));}auto now=Clock::now();assert(late.connected(now)&&late.story(now).id==host_id&&late.mission_checkpoints(now).points.empty());close_socket(host);close_socket(guest);std::cout<<"New native checkpoint Client against old relay remains fail closed PASS\n";return 0;}
 std::this_thread::sleep_for(milliseconds(170));GuestMissionVisualGate gate;GuestMissionVisualStamp stamp{guest_id,host_id,authority.epoch,candidate.seq,100,0};auto t=Clock::now();gate.frame(true,stamp,t);gate.frame(true,stamp,t+milliseconds(1));std::this_thread::sleep_for(milliseconds(4));
 MissionCheckpointSnapshot cache{};MissionCheckpointAgeRequest request;unsigned draws=0;auto render=[&](auto now){gate.frame(true,stamp,now);draw_mission_checkpoints(gate.allows(cache.id,cache.epoch,cache.candidate_revision,cache.seen,now),cache,own,now,[&](const auto&){++draws;});};
 auto query=[&](Socket fd,uint64_t member,uint32_t seq){auto start=Clock::now();request.begin(member,guest_authority,seq,start);send_bytes(fd,mission_checkpoint_packet(member,authority.epoch,seq,0,0,{},true));MissionCheckpointSnapshot out{};assert(receive(fd,"LLSKDN01",[&](const uint8_t* d,size_t n){return parse_mission_checkpoints(d,n,out)&&out.request==seq&&out.requester==member;}));return out;};
 auto stale=query(guest,guest_id,++guest_seq);assert(stale.points.size()==1&&stale.source_age_ms>=150);auto at=Clock::now();assert(!accept_mission_checkpoints(cache,stale,guest_authority,at));assert(request.accept(cache,stale,guest_authority,at));render(at);assert(cache.seen<=publication&&draws==0);
 auto old=guest_poll();assert(!old.age_stamped&&old.points.size()==1);request.begin(guest_id,guest_authority,++guest_seq,at);assert(!request.accept(cache,old,guest_authority,at)&&!request.accept(cache,stale,guest_authority,at));
 auto current=host_update(2,{b});assert(current.points.size()==1);auto fresh=query(guest,guest_id,++guest_seq);assert(fresh.source_age_ms<80);auto wrong=fresh;wrong.requester++;assert(!request.accept(cache,wrong,guest_authority,Clock::now()));wrong=fresh;wrong.epoch++;assert(!request.accept(cache,wrong,guest_authority,Clock::now()));at=Clock::now();assert(request.accept(cache,fresh,guest_authority,at));render(at);assert(draws==1&&same_checkpoint(cache.points[0],b));const auto seen=cache.seen;assert(!request.accept(cache,fresh,guest_authority,at+milliseconds(1))&&cache.seen==seen);
 // No equal response can extend its source time; an equal aged empty can
 // retire an existing positive observation, but no replay restores it.
 {auto proof=cache;MissionCheckpointAgeRequest check;check.begin(guest_id,guest_authority,fresh.request,at);assert(!check.accept(proof,fresh,guest_authority,at+milliseconds(1))&&proof.seen==seen);auto gone=fresh;gone.points.clear();gone.candidate=0;gone.candidate_revision=0;gone.source_age_ms=0;check.begin(guest_id,guest_authority,gone.request,at);assert(check.accept(proof,gone,guest_authority,at+milliseconds(1))&&proof.points.empty()&&proof.seen==seen);check.begin(guest_id,guest_authority,fresh.request,at);assert(!check.accept(proof,fresh,guest_authority,at+milliseconds(1))&&proof.points.empty());}

 // New cached source aged 170ms, plus actual held reply 260ms >400.
 std::this_thread::sleep_for(milliseconds(80));current=host_update(3,{a});assert(current.points.size()==1);std::this_thread::sleep_for(milliseconds(170));auto held=query(guest,guest_id,++guest_seq);assert(held.source_age_ms>=150);std::this_thread::sleep_for(milliseconds(260));at=Clock::now();assert(request.accept(cache,held,guest_authority,at)&&cache.points.empty());render(at);assert(draws==1);
 auto expired=query(guest,guest_id,++guest_seq);assert(expired.points.empty()&&!expired.source_age_ms);assert(request.accept(cache,expired,guest_authority,Clock::now())&&cache.points.empty());
 // A new local identity cannot consume the old reply; actual fresh source is needed.
 current=host_update(4,{b});assert(current.points.size()==1);close_socket(guest);guest=make();const uint64_t late_id=10003;pose_in(guest,late_id);send_bytes(guest,story_sample_sequenced(late_id,false,1));assert(receive(guest,"LLS1DN00",[&](const uint8_t* d,size_t n){return parse_host_story(d,n,guest_authority)&&guest_authority.id==host_id;}));request={};cache={};auto rejoin=query(guest,late_id,1);assert(!request.accept(cache,stale,guest_authority,Clock::now()));assert(request.accept(cache,rejoin,guest_authority,Clock::now())&&cache.points.size()==1&&same_checkpoint(cache.points[0],b));
 close_socket(host);close_socket(guest);
#ifdef _WIN32
 WSACleanup();
#endif
 std::cout<<"Actual checkpoint source age + one-shot echo, post-requalification draw, held expiry, legacy and reconnect PASS\n";
}
