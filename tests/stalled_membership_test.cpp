// SPDX-License-Identifier: GPL-3.0-only
// A guest or host whose frames stood still reads old echoes from its socket.
// They must not make the session younger than the relay's own view of it: the
// relay drops a player three seconds after the last pose it received.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <thread>
using namespace llmp_native;using namespace std::chrono_literals;
// Observe actual loopback progress. Darwin may deliver UDP on a later
// scheduling turn: the logical simulation clock must not advance while waiting.
template<class Ready> void await_transport(Ready ready,const char* reason){
 const auto deadline=Clock::now()+250ms;
 do{
  if(ready())return;
  std::this_thread::sleep_for(1ms);
 }while(Clock::now()<deadline);
 std::fprintf(stderr,"mock UDP readiness timed out: %s\n",reason);
 std::abort();
}
struct Relay {
 int fd=-1;unsigned port=0;sockaddr_in from{};
 Relay(){fd=socket(AF_INET,SOCK_DGRAM,0);sockaddr_in a{};a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);assert(!bind(fd,reinterpret_cast<sockaddr*>(&a),sizeof a));socklen_t l=sizeof a;assert(!getsockname(fd,reinterpret_cast<sockaddr*>(&a),&l));port=ntohs(a.sin_port);}
 ~Relay(){close(fd);}
 Packet take_pose(){
  Packet p{};
  await_transport([&]{
   for(;;){
    uint8_t b[1500];socklen_t l=sizeof from;
    const auto n=recvfrom(fd,b,sizeof b,MSG_DONTWAIT,reinterpret_cast<sockaddr*>(&from),&l);
    if(n<0)return false;
    if(n==52&&!std::memcmp(b,"LLN3UP00",8)){std::copy_n(b,p.size(),p.begin());std::memcpy(p.data(),"LLN3DN00",8);return true;}
   }
  },"relay receives expected pose");
  return p;
 }
 void echo(const Packet& p){assert(sendto(fd,p.data(),p.size(),0,reinterpret_cast<sockaddr*>(&from),sizeof from)==52);}
};
void await_echo(Client& c,const Pose& p,Clock::time_point now,const Relay& r){
 const auto before=c.acknowledged_at;
 await_transport([&]{c.tick(p,now,"127.0.0.1",r.port);return c.acknowledged_at!=before;},"client observes expected echo");
}
void warm(Client& c,const Pose& p,Clock::time_point& t,Relay& r){
 // Exactly one pose on each 50ms step. Drain echoes for the first 19;
 // deliberately leave the last echo queued for the eventual stalled frame.
 for(int i=0;i<20;++i,t+=50ms){
  c.tick(p,t,"127.0.0.1",r.port);
  const auto echo=r.take_pose();assert(get32(echo,16)==uint32_t(i+1));
  r.echo(echo);
  if(i<19)await_echo(c,p,t,r);
 }
}
int main(){
 const Pose p{1,2,3,4};
 for(const auto gap:{50ms,1500ms,2500ms,2900ms}){Relay r;Client c;auto t=Clock::now();
  warm(c,p,t,r);
  const auto last=t-50ms;const auto id=c.identity();
  // The last echo waits in the socket while no frame runs; the relay is gone.
  t=last+gap;await_echo(c,p,t,r);assert(c.connected(t)&&c.identity()==id&&c.acknowledged.x==1);
  // Same exact boundary as the original fixture; wait time is real only and
  // cannot freshen the synthetic sample. The old receive-time stamp fails.
  assert(c.connected(last+2999ms)&&!c.connected(last+3000ms));
  c.tick(p,last+3001ms,"127.0.0.1",r.port);assert(c.identity()!=id);} // a new identity, not the expired one
 // The same stall with a living relay costs nothing.
 {Relay r;Client c;auto t=Clock::now();warm(c,p,t,r);
  const auto id=c.identity();t+=2800ms;
  // First resumed tick sends a pose and drains the one deliberately queued
  // echo. Then explicitly await each newly sent pose/echo, never advance t
  // during the wait. The 16ms frames produce a pose every four ticks (64ms).
  await_echo(c,p,t,r);
  for(int i=0;i<100;++i,t+=16ms){
   c.tick(p,t,"127.0.0.1",r.port);
   if(i%4==0){const auto echo=r.take_pose();r.echo(echo);await_echo(c,p,t,r);}
   assert(c.connected(t)&&c.identity()==id);
  }}
 // Echoes always two seconds late still carry a session.
 {Relay r;Client c;auto t=Clock::now();std::vector<std::pair<Clock::time_point,Packet>> way;uint64_t id=0;
  for(int i=0;i<200;++i,t+=50ms){
   c.tick(p,t,"127.0.0.1",r.port);
   way.push_back({t+2s,r.take_pose()});
   while(!way.empty()&&way.front().first<=t){r.echo(way.front().second);way.erase(way.begin());await_echo(c,p,t,r);}
   if(i==45)id=c.identity();if(i>45)assert(c.connected(t)&&c.identity()==id);
  }}
 // An echo older than the whole send history proves nothing.
 {Relay r;Client c;auto t=Clock::now();Packet first{};
  for(int i=0;i<80;++i,t+=50ms){c.tick(p,t,"127.0.0.1",r.port);const auto got=r.take_pose();if(i==0)first=got;}
  assert(get32(first,16)==1);
  // A distinct peer marker follows the stale echo on the same local UDP
  // stream. Observe it to prove receive processing happened before asserting
  // no membership, instead of passing just because no datagram arrived.
  const uint64_t marker=c.identity()==1?2:1;
  auto witness=packet(marker,1,p);std::memcpy(witness.data(),"LLN3DN00",8);
  r.echo(first);r.echo(witness);
  await_transport([&]{c.tick(p,t,"127.0.0.1",r.port);return std::any_of(c.peers.begin(),c.peers.end(),[&](const auto& peer){return peer.id==marker&&peer.seq==1;});},"client observes peer marker after stale echo");
  assert(!c.connected(t));}
 std::puts("stalled frames: old echoes count from when their pose was sent; living and slow relays keep the session PASS");
}
