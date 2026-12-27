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
 const Pose a{10,20,3,0},moved{40,20,3,0};
 auto host_update=[&](uint32_t seq,bool present,Pose p){send_bytes(host,verified_mission_route_sample(host_id,authority.epoch,seq,present?1:0,present?candidate.seq:0,p));HostMissionRoute out{};assert(receive(host,"LLS6DN01",[&](const uint8_t* d,size_t n){return parse_mission_route(d,n,out)&&out.id==host_id&&out.epoch==authority.epoch;}));return out;};
 uint32_t guest_seq=0;auto guest_poll=[&](){send_bytes(guest,verified_mission_route_sample(guest_id,authority.epoch,++guest_seq,0,0,{}));HostMissionRoute out{};assert(receive(guest,"LLS6DN01",[&](const uint8_t* d,size_t n){return parse_mission_route(d,n,out)&&out.id==host_id&&out.epoch==authority.epoch;}));return out;};
 GuestMissionVisualGate gate;GuestMissionVisualStamp stamp{guest_id,host_id,authority.epoch,candidate.seq,100,0};auto t=Clock::now();gate.frame(true,stamp,t);gate.frame(true,stamp,t+milliseconds(1));std::this_thread::sleep_for(milliseconds(3));
 MissionCoordinateMarkers markers;HostMissionRoute cache{};std::unordered_map<uint32_t,Pose> native;uint32_t next=100;auto create=[&](Pose p){native[next]=p;return next++;};auto owned=[&](uint32_t h,Pose p){return native.contains(h)&&near_coordinate(native[h],p);};auto update=[&](uint32_t h,Pose p){native[h]=p;};auto remove=[&](uint32_t h){native.erase(h);};
 auto render=[&](auto now){gate.frame(true,stamp,now);markers.tick(gate.allows(cache.id,cache.epoch,cache.candidate_revision,cache.seen,now),route_marker_snapshot(cache),{},now,create,owned,update,remove);};
 MissionRouteAgeRequest request;
 auto query=[&](Socket fd,uint64_t member,uint32_t seq){auto start=Clock::now();request.begin(member,guest_authority,seq,start);send_bytes(fd,verified_mission_route_sample(member,authority.epoch,seq,0,0,{},true));HostMissionRoute out{};assert(receive(fd,"LLS6DN02",[&](const uint8_t* d,size_t n){return parse_mission_route(d,n,out)&&out.request==seq&&out.requester==member;}));return out;};
 auto initial=host_update(1,true,a);assert(initial.present);
 if(argc==3){Client late;auto stop=Clock::now()+milliseconds(600);while(Clock::now()<stop){auto now=Clock::now();late.tick(own,now,"127.0.0.1",port);late.send_story_sample(false,now);late.send_mission_candidate(0,now);late.send_verified_mission_route(false,0,{},now);std::this_thread::sleep_for(milliseconds(15));}auto now=Clock::now();assert(late.connected(now)&&late.story(now).id==host_id&&!late.mission_route(now).present);close_socket(host);close_socket(guest);std::cout<<"New native route Client against actual old relay remains fail closed PASS\n";return 0;}
 auto first=query(guest,guest_id,++guest_seq);auto at=Clock::now();assert(request.accept(cache,first,guest_authority,at));render(at);assert(native.size()==1&&native[100].x==10);
 auto latest=host_update(3,true,moved);assert(!latest.present&&latest.revision!=initial.revision);auto withdrawn=query(guest,guest_id,++guest_seq);at=Clock::now();assert(request.accept(cache,withdrawn,guest_authority,at));render(at);assert(native.empty());
 // The scene stays drawn, as in a game: one late wake-up on a busy machine must
 // not count as the guest having left it (250 ms between frames).
 for(int i=0;i<14;++i){wait_live(milliseconds(20));gate.frame(true,stamp,Clock::now());}
 auto delayed=host_update(2,true,a);assert(!delayed.present&&delayed.revision==latest.revision);assert(!request.accept(cache,query(guest,guest_id,++guest_seq),guest_authority,Clock::now())&&native.empty());
 // Two current frames before the fresh publication, never after its receipt.
 {const auto q=Clock::now();gate.frame(true,stamp,q);gate.frame(true,stamp,q+milliseconds(1));std::this_thread::sleep_for(milliseconds(3));}
 auto current=host_update(4,true,moved);assert(current.present&&current.pose.x==40);auto fresh=query(guest,guest_id,++guest_seq);auto wrong=fresh;wrong.requester++;assert(!request.accept(cache,wrong,guest_authority,Clock::now()));wrong=fresh;wrong.epoch++;assert(!request.accept(cache,wrong,guest_authority,Clock::now()));at=Clock::now();assert(request.accept(cache,fresh,guest_authority,at));render(at);assert(native.size()==1&&native[101].x==40);const auto seen=cache.seen;assert(!request.accept(cache,fresh,guest_authority,at+milliseconds(10))&&cache.seen==seen);
 // Requalify a new local scene after an unchanged cached host destination.
 wait_live(milliseconds(950));at=Clock::now();gate.frame(false,stamp,at);markers.tick(false,route_marker_snapshot(cache),{},at,create,owned,update,remove);assert(native.empty());++stamp.ped;at+=milliseconds(1);gate.frame(true,stamp,at);gate.frame(true,stamp,at+milliseconds(1));std::this_thread::sleep_for(milliseconds(3));cache={};auto stale=query(guest,guest_id,++guest_seq);assert(stale.present&&stale.source_age_ms>=900);at=Clock::now();assert(!accept_mission_route(cache,stale,guest_authority,at));assert(request.accept(cache,stale,guest_authority,at));render(at);assert(native.empty());
 auto old=guest_poll();assert(old.present&&!old.age_stamped&&old.pose.x==40);request.begin(guest_id,guest_authority,++guest_seq,at);assert(!request.accept(cache,old,guest_authority,at));assert(!request.accept(cache,stale,guest_authority,at));
 // The same old source revision expires under the native marker's 1500ms
 // budget even though legacy relay retention is longer. No revival.
 wait_live(milliseconds(600));auto expired=query(guest,guest_id,++guest_seq);assert(!expired.present&&expired.revision==stale.revision);assert(request.accept(cache,expired,guest_authority,Clock::now())&&native.empty());
 heartbeat();current=host_update(5,true,moved);assert(current.present);auto after=query(guest,guest_id,++guest_seq);assert(request.accept(cache,after,guest_authority,Clock::now()));
 // A new response held until source age + actual local round trip is stale.
 wait_live(milliseconds(280));current=host_update(6,true,a);wait_live(milliseconds(450));auto held=query(guest,guest_id,++guest_seq);assert(held.source_age_ms>=400);wait_live(milliseconds(1150));assert(request.accept(cache,held,guest_authority,Clock::now())&&!cache.present);
 // New endpoint/identity after reconnect cannot consume a previous query
 // even if its sequence number repeats. Refresh real host authority first.
 heartbeat();current=host_update(7,true,moved);assert(current.present);
 close_socket(guest);guest=make();const uint64_t late_id=10003;pose_in(guest,late_id);send_bytes(guest,story_sample_sequenced(late_id,false,1));assert(receive(guest,"LLS1DN00",[&](const uint8_t* d,size_t n){return parse_host_story(d,n,guest_authority)&&guest_authority.id==host_id;}));request={};cache={};auto rejoin=query(guest,late_id,1);assert(!request.accept(cache,first,guest_authority,Clock::now()));assert(request.accept(cache,rejoin,guest_authority,Clock::now())&&cache.present&&cache.pose.x==40);
 close_socket(host);close_socket(guest);
#ifdef _WIN32
 WSACleanup();
#endif
 std::cout<<"Actual route order/age: changed destination withdrawn, older replay denied, fresh marker, late source/TTL/RTT/reconnect and legacy wire PASS\n";
}
