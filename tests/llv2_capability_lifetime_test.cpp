// SPDX-License-Identifier: GPL-3.0-only
#ifndef _WIN32
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <thread>
using namespace llmp_native;using namespace std::chrono_literals;
int main(){
 Socket s=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);assert(s!=invalid);
 sockaddr_in a{};a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);a.sin_port=0;
 assert(bind(s,reinterpret_cast<sockaddr*>(&a),sizeof(a))==0);
 socklen_t len=sizeof(a);assert(getsockname(s,reinterpret_cast<sockaddr*>(&a),&len)==0&&nonblocking(s));
 const auto port=ntohs(a.sin_port);assert(port!=27890&&port!=27891);
 Client c;Pose p{10,10,10,0,5,0,0,77};
 auto now=Clock::now();
 bool cap_sent=false,change_incarnation=false;uint64_t incarnation=700;
 unsigned base=0,named=0,queries=0;
 uint32_t first_named_seq=0;
 bool legacy_after_named=false;
 auto serve=[&](){
   for(int i=0;i<64;i++){
    sockaddr_in peer{};socklen_t naddr=sizeof(peer);std::array<uint8_t,1200>b{};
    auto n=recvfrom(s,reinterpret_cast<char*>(b.data()),b.size(),0,reinterpret_cast<sockaddr*>(&peer),&naddr);
    if(n<0)break;
    auto reply=[&](size_t size){assert(sendto(s,reinterpret_cast<char*>(b.data()),size,0,reinterpret_cast<sockaddr*>(&peer),naddr)==static_cast<decltype(n)>(size));};
    if(n==52&&!memcmp(b.data(),"LLN3UP00",8)){++base;
      const uint32_t seq=host_world_u32(b.data()+16);
      if(first_named_seq&&int32_t(seq-first_named_seq)>0)legacy_after_named=true;memcpy(b.data(),"LLN3DN00",8);reply(52);}
    else if(n==56&&!memcmp(b.data(),"LLN3UP01",8)){++named;
      if(!first_named_seq)first_named_seq=host_world_u32(b.data()+16);assert(host_world_u32(b.data()+52)==77);memcpy(b.data(),"LLN3DN01",8);reply(56);}
    else if(n==24&&!memcmp(b.data(),"LLS1UP01",8)){
      const uint32_t seq=host_world_u32(b.data()+17);const uint64_t who=get64(b.data()+8);
      b.fill(0);memcpy(b.data(),"LLR1DN00",8);put64(b.data()+8,who);host_world_put32(b.data()+16,seq);put64(b.data()+20,change_incarnation?incarnation+1:incarnation);reply(32);
    }else if(n==24&&!memcmp(b.data(),"LLV2QRY0",8)){
      ++queries;if(!cap_sent){cap_sent=true;memcpy(b.data(),"LLV2CAP0",8);reply(24);}
    }
   }
 };
 auto frame=[&](){now+=60ms;c.tick(p,now,"127.0.0.1",port);c.send_story_sample(false,now);
  // Real UDP delivery and simulated time are independent. Let the kernel
  // queue this frame before draining, including during parallel regression runs.
  std::this_thread::sleep_for(1ms);serve();};
 for(int i=0;i<100&&!c.vehicle_identity_ready(now);i++)frame();
 assert(c.vehicle_identity_ready(now)&&cap_sent&&base);
 // CAP is consumed after this tick's send. Establish a named pose barrier
 // before measuring the next 7.2 s, and compare actual pose sequences so a
 // delayed earlier LLN3UP00 can never masquerade as a format downgrade.
 for(int i=0;i<100&&!first_named_seq;i++)frame();
 assert(first_named_seq&&named);const auto oldnamed=named;
 for(int i=0;i<120;i++)frame(); // 7.2 s, no repeated capability response
 assert(queries>=4&&c.connected(now)&&c.vehicle_identity_ready(now));
 assert(!legacy_after_named&&named>oldnamed);
 change_incarnation=true;auto oldid=c.identity();
 for(int i=0;i<100&&c.identity()==oldid;i++)frame();
 assert(c.identity()!=oldid&&!c.vehicle_identity_ready(now));
 close_socket(s);
 puts("LLV2 one CAP, >7s dropped renewal with live LLN3, restart invalidation PASS");
}
#else
int main(){return 0;}
#endif
