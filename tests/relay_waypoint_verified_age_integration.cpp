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
 auto legacy=[&](Socket fd,uint64_t member,uint32_t seq,bool present,Pose p){send_bytes(fd,waypoint_sample(member,seq,present,p));HostWaypoint out{};assert(receive(fd,"LLS2DN00",[&](const uint8_t* d,size_t n){return parse_host_waypoint(d,n,out)&&out.id==host_id;}));return out;};
 if(argc==3){auto old=legacy(host,host_id,1,true,{12,34,5,0});assert(old.present);Client late;auto stop=Clock::now()+milliseconds(450);while(Clock::now()<stop){auto now=Clock::now();late.tick(own,now,"127.0.0.1",port);late.send_story_sample(false,now);late.send_waypoint(false,{},now);std::this_thread::sleep_for(milliseconds(10));}auto now=Clock::now();assert(late.connected(now)&&late.story(now).id==host_id&&!late.waypoint(now).present);close_socket(host);close_socket(guest);std::cout<<"New native waypoint Client against old relay fail closed PASS\n";return 0;}
 WaypointAgeRequest request;HostWaypoint cache{};auto query=[&](Socket fd,uint64_t member,uint32_t seq,bool present,Pose p,const HostStoryState& h){request.begin(member,h,seq,Clock::now());send_bytes(fd,verified_waypoint_sample(member,h.epoch,seq,present,p));HostWaypoint out{};assert(receive(fd,"LLS2DN01",[&](const uint8_t* d,size_t n){return parse_host_waypoint(d,n,out)&&out.request==seq&&out.requester==member&&out.epoch==h.epoch;}));return out;};
 auto original=query(host,host_id,1,true,{12,34,5,0},authority);assert(original.present);const auto publication=Clock::now();
 // A genuinely late guest does not restamp the old source as new. Keep host
 // identity/candidate fresh, but stop waypoint upload entirely.
 uint32_t hp=1,gp=1,hs=1;auto heartbeat=[&](){send_bytes(host,packet(host_id,++hp,own));assert(receive(host,"LLN3DN00",[&](const uint8_t* d,size_t n){return n==Packet{}.size()&&get64(d+8)==host_id&&waypoint_get32(d+16)==hp;}));send_bytes(guest,packet(guest_id,++gp,own));assert(receive(guest,"LLN3DN00",[&](const uint8_t* d,size_t n){return n==Packet{}.size()&&get64(d+8)==guest_id&&waypoint_get32(d+16)==gp;}));send_bytes(host,story_sample_sequenced(host_id,authority.active,++hs));HostStoryState current{};assert(receive(host,"LLS1DN00",[&](const uint8_t* d,size_t n){return parse_host_story(d,n,current)&&current.id==host_id&&current.epoch==authority.epoch;}));authority=current;};
 std::this_thread::sleep_for(milliseconds(400));heartbeat();std::this_thread::sleep_for(milliseconds(400));heartbeat();
 uint32_t gs=0;auto stale=query(guest,guest_id,++gs,false,{},guest_authority);assert(stale.present&&stale.source_age_ms>=750);auto at=Clock::now();assert(!accept_host_waypoint(cache,stale,guest_authority,at));assert(request.accept(cache,stale,guest_authority,at)&&cache.seen<=publication);
 PeerMapMarkers marks;std::unordered_map<uint32_t,Pose> native;uint32_t next=100;auto render=[&](auto now){std::array<Remote,1> peers{};if(cache.present){peers[0].id=cache.id;peers[0].goal=cache.pose;peers[0].seen=cache.seen;}marks.tick(peers,true,now,[&](Pose p){native[next]=p;return next++;},[&](uint32_t k,Pose p){native[k]=p;},[&](uint32_t k){native.erase(k);},[&](uint32_t k){return native.contains(k);},[&](uint32_t k,Pose p){return native.contains(k)&&near_coordinate(native[k],p);});};render(at);assert(native.size()==1);
 auto old=legacy(guest,guest_id,++gs,false,{});assert(old.present&&!old.age_stamped);request.begin(guest_id,guest_authority,++gs,at);assert(!request.accept(cache,old,guest_authority,at)&&!request.accept(cache,stale,guest_authority,at));
 auto equal=query(guest,guest_id,++gs,false,{},guest_authority);auto seen=cache.seen;assert(!request.accept(cache,equal,guest_authority,Clock::now())&&cache.seen==seen);
 // Receive an actual cached source then hold the reply beyond the conservative
 // 3s total bound while only membership/story heartbeats continue.
 for(int i=0;i<2;++i){std::this_thread::sleep_for(milliseconds(400));heartbeat();}
 auto held=query(guest,guest_id,++gs,false,{},guest_authority);assert(held.present&&held.source_age_ms>=1500);
 for(int i=0;i<4;++i){std::this_thread::sleep_for(milliseconds(400));heartbeat();}
 at=Clock::now();assert(request.accept(cache,held,guest_authority,at)&&!cache.present);render(at);assert(native.empty());
 auto preEdge=query(host,host_id,2,true,{21,34,5,0},authority);assert(preEdge.present);auto beforeEdge=query(guest,guest_id,++gs,false,{},guest_authority);assert(request.accept(cache,beforeEdge,guest_authority,Clock::now())&&cache.present);render(Clock::now());assert(native.size()==1&&native.begin()->second.x==21);std::this_thread::sleep_for(milliseconds(35));
 // Epoch changes while the host stays connected: old retained marker must
 // disappear immediately, and old epoch uploads cannot restore it.
 send_bytes(host,story_sample_sequenced(host_id,false,++hs));HostStoryState changed{};assert(receive(host,"LLS1DN00",[&](const uint8_t* d,size_t n){return parse_host_story(d,n,changed)&&changed.id==host_id&&!changed.active&&changed.epoch!=authority.epoch;}));send_bytes(guest,story_sample_sequenced(guest_id,false,2));assert(receive(guest,"LLS1DN00",[&](const uint8_t* d,size_t n){return parse_host_story(d,n,guest_authority)&&guest_authority.id==host_id&&guest_authority.epoch==changed.epoch;}));
 send_bytes(host,verified_waypoint_sample(host_id,authority.epoch,3,true,{66,34,5,0}));auto empty=query(guest,guest_id,++gs,false,{},guest_authority);assert(!empty.present&&!empty.seq);cache={};assert(request.accept(cache,empty,guest_authority,Clock::now()));render(Clock::now());assert(native.empty());authority=changed;
 auto current=query(host,host_id,2,true,{42,34,5,0},authority);assert(current.present&&current.pose.x==42);auto fresh=query(guest,guest_id,++gs,false,{},guest_authority);auto wrong=fresh;wrong.requester++;assert(!request.accept(cache,wrong,guest_authority,Clock::now()));wrong=fresh;wrong.epoch++;assert(!request.accept(cache,wrong,guest_authority,Clock::now()));at=Clock::now();assert(request.accept(cache,fresh,guest_authority,at));render(at);assert(native.size()==1&&native.begin()->second.x==42);assert(!request.accept(cache,fresh,guest_authority,at));
 auto newer=query(host,host_id,3,true,{70,34,5,0},authority);assert(!newer.present&&newer.seq==3);std::this_thread::sleep_for(milliseconds(275));auto revived=query(host,host_id,2,true,{42,34,5,0},authority);assert(!revived.present&&revived.seq==3);newer=query(host,host_id,4,true,{70,34,5,0},authority);assert(newer.present&&newer.pose.x==70);
 close_socket(guest);guest=make();const uint64_t late_id=10003;pose_in(guest,late_id);send_bytes(guest,story_sample_sequenced(late_id,false,1));assert(receive(guest,"LLS1DN00",[&](const uint8_t* d,size_t n){return parse_host_story(d,n,guest_authority)&&guest_authority.id==host_id;}));request={};cache={};auto rejoin=query(guest,late_id,1,false,{},guest_authority);assert(!request.accept(cache,fresh,guest_authority,Clock::now()));assert(request.accept(cache,rejoin,guest_authority,Clock::now())&&cache.present&&cache.pose.x==70);assert(legacy(guest,late_id,2,false,{}).present);
 std::cout<<"Actual waypoint age, epoch, stale/replay, map removal, latest sequence, reconnect and legacy PASS\n";
 close_socket(host);close_socket(guest);
#ifdef _WIN32
 WSACleanup();
#endif
}
