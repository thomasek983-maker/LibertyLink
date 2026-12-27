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
 MissionActor a{17,42,ActorPed,uint8_t(ActorAlive|ActorVisual|ActorCombat),1,100,{10,20,3,0}},b=a;b.serial=18;b.pose.x=12;auto dead=a;dead.flags=0;dead.health=0;
 auto host_update=[&](uint32_t seq,std::vector<MissionActor> actors){send_bytes(host,verified_mission_actor_packet(host_id,authority.epoch,seq,actors.empty()?0:candidate.seq,actors));MissionActorSnapshot out{};assert(receive(host,"LLS8DN01",[&](const uint8_t* d,size_t n){return parse_mission_actor_snapshot(d,n,out)&&out.id==host_id&&out.epoch==authority.epoch;}));return out;};
 uint32_t guest_seq=0;auto guest_poll=[&](){send_bytes(guest,verified_mission_actor_packet(guest_id,authority.epoch,++guest_seq,0,{}));MissionActorSnapshot out{};assert(receive(guest,"LLS8DN01",[&](const uint8_t* d,size_t n){return parse_mission_actor_snapshot(d,n,out)&&out.id==host_id&&out.epoch==authority.epoch;}));return out;};
 GuestMissionVisualGate gate;GuestMissionVisualStamp stamp{guest_id,host_id,authority.epoch,candidate.seq,100,0};auto t=Clock::now();gate.frame(true,stamp,t);gate.frame(true,stamp,t+milliseconds(1));std::this_thread::sleep_for(milliseconds(2));
 MissionActorReplicas replicas;unsigned a_created=0,a_released=0,a_hit=0,b_created=0;auto create=[&](const MissionActor& v,bool& pending){pending=true;if(v.serial==17)++a_created;else if(v.serial==18)++b_created;else assert(false);return v.serial+1000;};auto usable=[](uint8_t,uint32_t,uint32_t){return true;};auto move=[](uint32_t,const MissionActor&){};auto release=[&](uint8_t,uint32_t h,uint32_t){if(h==1017)++a_released;};auto release_model=[](uint32_t){};auto inspect=[&](uint32_t h,const MissionActor&,uint16_t&){if(h==1017)++a_hit;};
 MissionActorSnapshot cache{};auto consume=[&](MissionActorSnapshot sample){auto at=Clock::now();assert(accept_mission_actors(cache,sample,guest_authority,at));gate.frame(true,stamp,at);replicas.tick(gate.allows(cache.id,cache.epoch,cache.candidate_revision,cache.seen,at),cache,own,at,create,usable,move,release,release_model);replicas.inspect_combat(cache,inspect);};
 const auto first=Clock::now();auto applied=host_update(1,{a,b});assert(applied.actors.size()==2);auto guest_a=guest_poll();consume(guest_a);assert(a_created==1&&a_hit==1);
 // Newest dead A observation comes too early for normal publication. It
 // must still withdraw A and preserve the byte-identical living B record.
 assert(Clock::now()-first<milliseconds(140));auto withdrawn=host_update(3,{dead,b});assert(withdrawn.actors.size()==1&&withdrawn.actors[0].serial==18&&withdrawn.revision!=guest_a.revision);consume(guest_poll());assert(a_released==1&&a_hit==1&&!replicas.uses_ped(1017));
 std::this_thread::sleep_for(milliseconds(170));auto delayed=host_update(2,{a,b});assert(delayed.actors.size()==1&&delayed.actors[0].serial==18&&delayed.revision==withdrawn.revision);auto old=guest_poll();assert(!accept_mission_actors(cache,old,guest_authority,Clock::now()));assert(a_created==1&&a_hit==1);
 // Local death/reload clears visual scope, a fresh post-qualification B
 // heartbeat recreates only B. Dead A is never a combat/visual replica.
 auto at=Clock::now();gate.frame(false,stamp,at);replicas.tick(false,cache,own,at,create,usable,move,release,release_model);++stamp.ped;at+=milliseconds(1);gate.frame(true,stamp,at);gate.frame(true,stamp,at+milliseconds(1));std::this_thread::sleep_for(milliseconds(100));
 auto current=host_update(4,{dead,b});assert(current.actors.size()==2&&current.actors[0].flags==0);consume(guest_poll());assert(a_created==1&&a_released==1&&a_hit==1&&b_created==1&&replicas.uses_ped(1018));
 close_socket(host);close_socket(guest);
#ifdef _WIN32
 WSACleanup();
#endif
 std::cout<<"Actual relay actor reorder: dead A withdrawn, stale replay denied, unchanged B restored after guest scene recovery PASS\n";
}
