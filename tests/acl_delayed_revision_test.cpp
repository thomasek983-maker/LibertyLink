// SPDX-License-Identifier: GPL-3.0-only
// Actual Client UDP receive + write path over a loopback-only fake relay.
// Synthetic frame time controls loss/reorder; no game, broadcasts, saves or other endpoint.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdio>
#include <thread>
using namespace llmp_native;
using namespace std::chrono_literals;

#ifdef _WIN32
using AddrLen=int;
#else
using AddrLen=socklen_t;
#endif
class Fixture {
 Socket fd=invalid;
 sockaddr_in peer{};
 bool have_peer=false;
 uint64_t who=0;
 uint32_t epoch=1;
 uint32_t revision=7;
 uint16_t configured=0;
 uint16_t supported;
 uint8_t version;
 bool answer_acl=true;
 unsigned mutations=0;
 Clock::time_point now=Clock::now();
 Client client;
 void emit(const uint8_t* data,size_t n) {
  assert(have_peer);
  assert(sendto(fd,reinterpret_cast<const char*>(data),int(n),0,reinterpret_cast<sockaddr*>(&peer),sizeof peer)==int(n));
 }
 void story() {
  std::array<uint8_t,24> frame{};std::memcpy(frame.data(),"LLS1DN00",8);
  put64(frame.data()+8,who);module_put32(frame.data()+16,epoch);
  emit(frame.data(),frame.size());
 }
 void drain() {
  std::this_thread::sleep_for(1ms);
  for(int i=0;i<256;++i) {
   std::array<uint8_t,1200> b{};sockaddr_in from{};AddrLen length=sizeof from;
   auto n=recvfrom(fd,reinterpret_cast<char*>(b.data()),int(b.size()),0,reinterpret_cast<sockaddr*>(&from),&length);
   if(n<0)break;
   assert(ntohl(from.sin_addr.s_addr)==INADDR_LOOPBACK);
   peer=from;have_peer=true;
   if(n==52&&!std::memcmp(b.data(),"LLN3UP00",8)) {
    who=get64(b.data()+8);std::memcpy(b.data(),"LLN3DN00",8);emit(b.data(),52);story();
   } else if(n==128&&!std::memcmp(b.data(),"LLA1UP00",8)) {
    assert(get64(b.data()+12)==who);
    if(b[9]!=uint8_t(ACLCommand::Poll)) {
     ++mutations;
     assert(b[9]==uint8_t(ACLCommand::SetDefault));
     const auto mask=get16(b.data()+10);assert(!(mask&~supported));
     if(configured!=mask){configured=mask;++revision;}
    }
    if(answer_acl)send_acl_state(revision,configured);
   }
  }
 }
public:
 explicit Fixture(uint8_t v):supported(v==1?aclLegacy:aclAll),version(v) {
 #ifdef _WIN32
  WSADATA w{};assert(WSAStartup(MAKEWORD(2,2),&w)==0);
 #endif
  fd=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);assert(fd!=invalid&&nonblocking(fd));
  sockaddr_in local{};local.sin_family=AF_INET;local.sin_addr.s_addr=htonl(INADDR_LOOPBACK);local.sin_port=0;
  assert(::bind(fd,reinterpret_cast<sockaddr*>(&local),sizeof local)==0);
  AddrLen length=sizeof local;assert(getsockname(fd,reinterpret_cast<sockaddr*>(&local),&length)==0);
  port=ntohs(local.sin_port);assert(port>=1024);
 }
 ~Fixture(){
  client.disconnect();close_socket(fd);
 #ifdef _WIN32
  WSACleanup();
 #endif
 }
 unsigned port=0;
 void tick(int frames=1) {
  for(int i=0;i<frames;++i){now+=50ms;client.tick({},now,"127.0.0.1",port);drain();}
 }
 void send_acl_state(uint32_t rev,uint16_t mask) {
  std::array<uint8_t,128> frame{};std::memcpy(frame.data(),"LLA1DN00",8);frame[8]=version;
  put16(frame.data()+10,supported);put16(frame.data()+12,mask);put16(frame.data()+14,mask);
  put64(frame.data()+16,who);module_put32(frame.data()+24,epoch);module_put32(frame.data()+28,rev);
  put64(frame.data()+32,who);frame[40]=1;put64(frame.data()+64,who);
  put16(frame.data()+72,mask);put16(frame.data()+74,mask);emit(frame.data(),frame.size());
 }
 void write(uint16_t mask) {
  for(int i=0;i<5;++i){
   if(client.send_acl(ACLCommand::SetDefault,now,mask)){drain();return;}
   tick();
  }
  assert(false&&"write failed");
 }
 void exercise() {
  tick(30);assert(client.host_permissions(now).supported==supported);
  // Current identical policy is a no-op, not an unresolved revision.
  write(0);assert(mutations==0&&client.acl_write_status(now)==ACLWriteStatus::Confirmed);
  answer_acl=false;
  write(aclHeal);assert(mutations==1&&configured==aclHeal&&revision==8);
  assert(client.acl_write_status(now)==ACLWriteStatus::Pending);
  // Drop every current mutation response and poll reply; deliver an old
  // pre-write policy only after the send, just before the 2s timeout.
  tick(35);send_acl_state(7,0);tick(7);
  const auto stale=client.host_permissions(now);
  assert(stale.supported==supported&&stale.revision==7&&stale.default_rights==0);
  assert(client.acl_write_status(now)==ACLWriteStatus::Unconfirmed);
  assert(client.acl_edit_blocked(now)&&client.acl_retry_available(now));
  assert(!client.send_acl(ACLCommand::SetDefault,now,aclVehicle));
  drain();assert(mutations==1&&configured==aclHeal);
  // Only an explicit retry of the exact unresolved intent is permitted.
  for(int i=0;i<5&&!client.retry_acl(now);++i)tick();
  drain();assert(mutations==2&&configured==aclHeal&&revision==8);
  // A stale equal-revision heartbeat cannot confirm even following retry.
  send_acl_state(7,0);tick();assert(client.acl_edit_blocked(now));
  // Delayed matching newer authoritative state can safely confirm.
  tick(41);send_acl_state(8,aclHeal);tick();
  assert(client.acl_write_status(now)==ACLWriteStatus::Confirmed&&!client.acl_edit_blocked(now));
  // A timely newer matching ack also proceeds; v2 Avatar remains valid.
  const uint16_t next=aclHeal|(version==2?aclAvatar:aclVehicle);
  write(next);assert(configured==next&&revision==9);
  send_acl_state(9,next);tick();assert(client.acl_write_status(now)==ACLWriteStatus::Confirmed);
  // A newer conflicting authoritative value prevents retry of the stale
  // request (even after timeout); require a new explicit LAN authority.
  write(aclHeal);assert(configured==aclHeal&&revision==10);
  configured=0;revision=11;send_acl_state(11,0);tick();
  assert(client.acl_write_status(now)==ACLWriteStatus::Unconfirmed&&client.acl_edit_blocked(now));
  assert(!client.acl_retry_available(now)&&!client.retry_acl(now));
  assert(!client.send_acl(ACLCommand::SetDefault,now,aclVehicle));
  assert(configured==0);
  // A genuinely new epoch cannot accept the old pending request.
  ++epoch;tick(2);send_acl_state(12,0);revision=12;tick();
  assert(!client.acl_edit_blocked(now));
  write(aclVehicle);send_acl_state(13,aclVehicle);tick();
  assert(client.acl_write_status(now)==ACLWriteStatus::Confirmed);
 }
};
int main(){
 Fixture(1).exercise();Fixture(2).exercise();
 std::puts("PASS real loopback UDP: delayed stale heartbeat, exact retry, late/timely ack, supersession, new epoch, v1/v2");
}
