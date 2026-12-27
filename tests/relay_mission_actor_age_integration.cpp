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
 if(argc!=2&&argc!=3)return 2;const bool old_relay=argc==3&&std::string_view(argv[2])=="old";const auto port=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));assert(port>=1024&&port<=65535&&port!=27890&&port!=27891);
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
 // These fixtures deliberately stop the object stream, not the live players
 // or their unchanged mission candidate. Keep the actual normal heartbeat
 // channels alive while withholding a camera/actor/coordinate observation.
 uint32_t host_pose_seq=1,guest_pose_seq=1,host_story_seq=1,host_candidate_seq=1;auto last_heartbeat=Clock::now();
 auto heartbeat=[&](){
  // An explicit refresh after wait_live may already have renewed this lease.
  // Respect the relay pose/story/candidate upload spacing; never send twice.
  if(Clock::now()-last_heartbeat<milliseconds(300))return;
  send_bytes(host,packet(host_id,++host_pose_seq,own));assert(receive(host,"LLN3DN00",[&](const uint8_t* d,size_t n){return n==Packet{}.size()&&get64(d+8)==host_id&&actor_get32(d+16)==host_pose_seq;}));
  send_bytes(guest,packet(guest_id,++guest_pose_seq,own));assert(receive(guest,"LLN3DN00",[&](const uint8_t* d,size_t n){return n==Packet{}.size()&&get64(d+8)==guest_id&&actor_get32(d+16)==guest_pose_seq;}));
  HostStoryState renewed{};send_bytes(host,story_sample_sequenced(host_id,true,++host_story_seq));assert(receive(host,"LLS1DN00",[&](const uint8_t* d,size_t n){return parse_host_story(d,n,renewed)&&renewed.id==host_id&&renewed.epoch==authority.epoch&&renewed.active;}));authority=renewed;
  HostMissionCandidate current{};send_bytes(host,mission_candidate_packet(host_id,authority.epoch,++host_candidate_seq,1));assert(receive(host,"LLS3DN00",[&](const uint8_t* d,size_t n){return parse_host_mission_candidate(d,n,current)&&current.id==host_id&&current.epoch==authority.epoch&&current.candidate==1&&current.seq==candidate.seq;}));candidate=current;
  last_heartbeat=Clock::now();
 };
 auto wait_live=[&](milliseconds delay){const auto end=Clock::now()+delay;while(Clock::now()<end){std::this_thread::sleep_until(std::min(end,last_heartbeat+milliseconds(350)));if(Clock::now()-last_heartbeat>=milliseconds(300))heartbeat();}};
 MissionActor a{17,42,ActorPed,uint8_t(ActorAlive|ActorVisual|ActorCombat),1,100,{10,20,3,0}},b=a;b.serial=18;b.pose.x=12;
 auto host_update=[&](uint32_t seq,std::vector<MissionActor> actors){send_bytes(host,verified_mission_actor_packet(host_id,authority.epoch,seq,actors.empty()?0:candidate.seq,actors));MissionActorSnapshot out{};assert(receive(host,"LLS8DN01",[&](const uint8_t* d,size_t n){return parse_mission_actor_snapshot(d,n,out)&&out.id==host_id&&out.epoch==authority.epoch;}));return out;};
 uint32_t guest_seq=0;auto guest_poll=[&](){send_bytes(guest,verified_mission_actor_packet(guest_id,authority.epoch,++guest_seq,0,{}));MissionActorSnapshot out{};assert(receive(guest,"LLS8DN01",[&](const uint8_t* d,size_t n){return parse_mission_actor_snapshot(d,n,out)&&out.id==host_id&&out.epoch==authority.epoch;}));return out;};
 auto original=host_update(1,{a,b});assert(original.actors.size()==2);
 const auto publication=Clock::now();
 if(old_relay){Client late;auto stop=Clock::now()+milliseconds(450);while(Clock::now()<stop){auto now=Clock::now();late.tick(own,now,"127.0.0.1",port);late.send_story_sample(false,now);late.send_mission_candidate(0,now);late.send_verified_mission_actors({},0,now);std::this_thread::sleep_for(milliseconds(15));}auto now=Clock::now();assert(late.connected(now)&&late.story(now).id==host_id&&late.verified_mission_actors(now).actors.empty());close_socket(host);close_socket(guest);std::cout<<"New native Client against actual old relay remains fail closed PASS\n";return 0;}
 wait_live(milliseconds(950));
 // A new local scene is qualified long after the cached host actor sample.
 GuestMissionVisualGate gate;GuestMissionVisualStamp stamp{guest_id,host_id,authority.epoch,candidate.seq,100,0};auto t=Clock::now();gate.frame(true,stamp,t);gate.frame(true,stamp,t+milliseconds(1));std::this_thread::sleep_for(milliseconds(3));
 MissionActorAgeRequest request;MissionActorSnapshot cache{};
 auto query=[&](Socket fd,uint64_t member,uint32_t seq){auto start=Clock::now();request.begin(member,guest_authority,seq,start);send_bytes(fd,verified_mission_actor_packet(member,authority.epoch,seq,0,{},true));MissionActorSnapshot out{};assert(receive(fd,"LLS8DN02",[&](const uint8_t* d,size_t n){return parse_mission_actor_snapshot(d,n,out)&&out.request==seq&&out.requester==member;}));return out;};
 auto stale=query(guest,guest_id,++guest_seq);assert(stale.actors.size()==2&&stale.source_age_ms>=900);auto at=Clock::now();assert(request.accept(cache,stale,guest_authority,at));gate.frame(true,stamp,at);assert(cache.seen<=publication&&at-cache.seen>=milliseconds(900));assert(!gate.allows(cache.id,cache.epoch,cache.candidate_revision,cache.seen,at));
 MissionHit event{};event.sender=guest_id;event.host=host_id;event.epoch=authority.epoch;event.seq=1;event.serial=17;event.damage=20;event.candidate=1;event.candidate_revision=candidate.seq;assert(!verified_actor_hit_matches(event,cache,at));
 // Old DN01 retains its wire compatibility, but a new age request never
 // accepts it (nor a delayed response for a prior query or different member).
 auto old=guest_poll();assert(old.actors.size()==2&&!old.age_stamped);request.begin(guest_id,guest_authority,++guest_seq,at);assert(!request.accept(cache,old,guest_authority,at));assert(!request.accept(cache,stale,guest_authority,at));
 auto current=host_update(2,{a,b});assert(current.revision!=original.revision);auto fresh=query(guest,guest_id,++guest_seq);assert(fresh.source_age_ms<200);auto wrong_member=fresh;wrong_member.requester++;assert(!request.accept(cache,wrong_member,guest_authority,Clock::now()));auto wrong_epoch=fresh;wrong_epoch.epoch++;assert(!request.accept(cache,wrong_epoch,guest_authority,Clock::now()));at=Clock::now();assert(request.accept(cache,fresh,guest_authority,at));gate.frame(true,stamp,at);assert(gate.allows(cache.id,cache.epoch,cache.candidate_revision,cache.seen,at));assert(verified_actor_hit_matches(event,cache,at));const auto seen=cache.seen;assert(!request.accept(cache,fresh,guest_authority,at+milliseconds(50))&&cache.seen==seen);
 // Withhold a genuinely new response until the conservative source+RTT
 // bound is stale. No old actor is revived even though request still matches.
 wait_live(milliseconds(170));current=host_update(3,{b});wait_live(milliseconds(450));auto delayed=query(guest,guest_id,++guest_seq);assert(delayed.source_age_ms>=400);wait_live(milliseconds(1150));assert(request.accept(cache,delayed,guest_authority,Clock::now())&&cache.actors.empty());
 // A new host observation is needed after expiration; keep authority alive.
 heartbeat();current=host_update(4,{b});assert(current.actors.size()==1);
 // Reconnect/new member uses fresh bounded request identity; a prior replay
 // cannot answer the new endpoint even when sequence numbers repeat.
 close_socket(guest);guest=make();const uint64_t late_id=10003;pose_in(guest,late_id);send_bytes(guest,story_sample_sequenced(late_id,false,1));assert(receive(guest,"LLS1DN00",[&](const uint8_t* d,size_t n){return parse_host_story(d,n,guest_authority)&&guest_authority.id==host_id;}));request={};cache={};auto rejoin=query(guest,late_id,1);assert(!request.accept(cache,stale,guest_authority,Clock::now()));assert(request.accept(cache,rejoin,guest_authority,Clock::now()));assert(cache.actors.size()==1&&cache.actors[0].serial==18);
 close_socket(host);close_socket(guest);
#ifdef _WIN32
 WSACleanup();
#endif
 std::cout<<"Actual relay actor age/echo: old cached sample denied after local requalification, verified fresh/hit, legacy wire, one-shot reply and reconnect PASS\n";
}
