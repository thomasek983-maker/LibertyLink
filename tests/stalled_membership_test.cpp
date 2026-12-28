// SPDX-License-Identifier: GPL-3.0-only
// A guest or host whose frames stood still reads old echoes from its socket.
// They must not make the session younger than the relay's own view of it: the
// relay drops a player three seconds after the last pose it received.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
using namespace llmp_native;using namespace std::chrono_literals;
struct Relay {
 int fd=-1;unsigned port=0;sockaddr_in from{};
 Relay(){fd=socket(AF_INET,SOCK_DGRAM,0);sockaddr_in a{};a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);assert(!bind(fd,reinterpret_cast<sockaddr*>(&a),sizeof a));socklen_t l=sizeof a;assert(!getsockname(fd,reinterpret_cast<sockaddr*>(&a),&l));port=ntohs(a.sin_port);}
 ~Relay(){close(fd);}
 std::vector<Packet> take(){std::vector<Packet> out;for(;;){uint8_t b[1500];socklen_t l=sizeof from;const auto n=recvfrom(fd,b,sizeof b,MSG_DONTWAIT,reinterpret_cast<sockaddr*>(&from),&l);if(n<0)return out;if(n==52&&!std::memcmp(b,"LLN3UP00",8)){Packet p{};std::copy_n(b,p.size(),p.begin());std::memcpy(p.data(),"LLN3DN00",8);out.push_back(p);}}}
 void echo(const Packet& p){assert(sendto(fd,p.data(),p.size(),0,reinterpret_cast<sockaddr*>(&from),sizeof from)==52);}
};
int main(){
 const Pose p{1,2,3,4};
 for(const auto gap:{50ms,1500ms,2500ms,2900ms}){Relay r;Client c;auto t=Clock::now();
  for(int i=0;i<20;++i,t+=50ms){c.tick(p,t,"127.0.0.1",r.port);for(const auto& e:r.take())r.echo(e);}
  const auto last=t-50ms;const auto id=c.identity();
  // The last echo waits in the socket while no frame runs; the relay is gone.
  t=last+gap;c.tick(p,t,"127.0.0.1",r.port);assert(c.connected(t)&&c.identity()==id&&c.acknowledged.x==1);
  assert(c.connected(last+2999ms)&&!c.connected(last+3000ms));
  c.tick(p,last+3001ms,"127.0.0.1",r.port);assert(c.identity()!=id);} // a new identity, not the expired one
 // The same stall with a living relay costs nothing.
 {Relay r;Client c;auto t=Clock::now();for(int i=0;i<20;++i,t+=50ms){c.tick(p,t,"127.0.0.1",r.port);for(const auto& e:r.take())r.echo(e);}
  const auto id=c.identity();t+=2800ms;for(int i=0;i<100;++i,t+=16ms){c.tick(p,t,"127.0.0.1",r.port);for(const auto& e:r.take())r.echo(e);assert(c.connected(t)&&c.identity()==id);}}
 // Echoes always two seconds late still carry a session.
 {Relay r;Client c;auto t=Clock::now();std::vector<std::pair<Clock::time_point,Packet>> way;uint64_t id=0;
  for(int i=0;i<200;++i,t+=50ms){c.tick(p,t,"127.0.0.1",r.port);for(const auto& e:r.take())way.push_back({t+2s,e});while(!way.empty()&&way.front().first<=t){r.echo(way.front().second);way.erase(way.begin());}if(i==45)id=c.identity();if(i>45)assert(c.connected(t)&&c.identity()==id);}}
 // An echo older than the whole send history proves nothing.
 {Relay r;Client c;auto t=Clock::now();std::vector<Packet> first;for(int i=0;i<80;++i,t+=50ms){c.tick(p,t,"127.0.0.1",r.port);const auto got=r.take();if(first.empty())first=got;}r.echo(first.front());c.tick(p,t,"127.0.0.1",r.port);assert(!c.connected(t));}
 std::puts("stalled frames: old echoes count from when their pose was sent; living and slow relays keep the session PASS");
}
