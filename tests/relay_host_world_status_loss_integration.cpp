// SPDX-License-Identifier: GPL-3.0-only
// Actual C++ host and guest, actual Go relay, and a loopback fault proxy in
// front of the host: the host's first positive LLW2 status replies are dropped
// until the relay's lease has expired. The host must recover with fresh IDs,
// once per window, and the guest must end up with a confirmed live cut.
#include "../game-adapters/liberty-pro-max/llmp_host_world.h"
#include <arpa/inet.h>
#include <atomic>
#include <cassert>
#include <cstdio>
#include <map>
#include <netinet/in.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
using namespace llmp_native;
int main(int argc,char** argv){if(argc!=2)return 2;const unsigned port=unsigned(std::strtoul(argv[1],nullptr,10));if(!port||port==27890||port==27891||port>65535)return 2;
 // Proxy: host <-> proxy_port <-> relay.
 const int front=socket(AF_INET,SOCK_DGRAM,0),back=socket(AF_INET,SOCK_DGRAM,0);assert(front>=0&&back>=0);
 sockaddr_in any{};any.sin_family=AF_INET;any.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
 assert(bind(front,reinterpret_cast<sockaddr*>(&any),sizeof(any))==0);assert(bind(back,reinterpret_cast<sockaddr*>(&any),sizeof(any))==0);
 socklen_t len=sizeof(any);sockaddr_in f{};assert(getsockname(front,reinterpret_cast<sockaddr*>(&f),&len)==0);const unsigned proxy_port=ntohs(f.sin_port);
 sockaddr_in relay{};relay.sin_family=AF_INET;relay.sin_port=htons(uint16_t(port));relay.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
 timeval tv{0,20000};setsockopt(front,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof(tv));setsockopt(back,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof(tv));
 std::atomic<bool> run=true,drop_positive=true;std::atomic<unsigned> dropped=0;sockaddr_in host_addr{};std::atomic<bool> host_known=false;
 std::thread up([&]{uint8_t b[1500];while(run){sockaddr_in from{};socklen_t l=sizeof(from);const auto n=recvfrom(front,b,sizeof(b),0,reinterpret_cast<sockaddr*>(&from),&l);
  if(n>0){host_addr=from;host_known=true;sendto(back,b,size_t(n),0,reinterpret_cast<sockaddr*>(&relay),sizeof(relay));}}});
 std::thread down([&]{uint8_t b[1500];while(run){const auto n=recvfrom(back,b,sizeof(b),0,nullptr,nullptr);
  if(n<=0||!host_known)continue;
  if(drop_positive&&n==52&&!std::memcmp(b,"LLW2DN00",8)&&b[50]==1){++dropped;continue;}
  sendto(front,b,size_t(n),0,reinterpret_cast<sockaddr*>(const_cast<sockaddr_in*>(&host_addr)),sizeof(host_addr));}});
 Client host,guest;Pose hp{100,100,5,0},gp{104,100,5,0};
 HostWorldPublisher pub;HostCut last=HostCut::Idle;
 std::map<uint32_t,Pose> live;for(uint32_t i=0;i<6;++i)live[(i+2)<<8|1]={hp.x+float(i),hp.y+3,5,0};
 auto cut=[&](){EntityPoolCut c;c.failure=PoolFailure::None;for(auto& [h,p]:live)c.handles.push_back(h);return c;};
 auto none=[](){return EntityPoolCut{};};
 auto read=[&](uint8_t,uint32_t h,WorldEntity& e){const auto p=live.at(h);e.model=0x22222222u;e.x=p.x;e.y=p.y;e.z=p.z;e.flags=world_host_visual_ped;return HostRead::Eligible;};
 auto frame=[&](auto now){host.tick(hp,now,"127.0.0.1",proxy_port);host.send_story_sample(false,now);guest.tick(gp,now,"127.0.0.1",port);guest.send_story_sample(false,now);
  last=pub.publish(host,hp,host_world_peds,now,cut,none,read,[](uint8_t,const EntityPoolCut&){return true;});};
 auto until=[&](auto predicate,int seconds){const auto end=Clock::now()+std::chrono::seconds(seconds);while(Clock::now()<end){auto now=Clock::now();frame(now);if(predicate(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(20));}return false;};
 auto guest_ids=[&](){std::vector<uint64_t> v;for(const auto& e:guest.world_entities)if(e.owner==host.identity()&&e.op!=WorldDespawn&&e.kind==WorldPed)v.push_back(e.id);std::sort(v.begin(),v.end());return v;};
 // The host registers first and becomes the story host.
 {const auto end=Clock::now()+std::chrono::seconds(8);bool ok=false;while(Clock::now()<end&&!ok){auto now=Clock::now();host.tick(hp,now,"127.0.0.1",proxy_port);host.send_story_sample(false,now);ok=host.connected(now)&&host.story(now).id==host.identity()&&host.host_world_status(now).incarnation;std::this_thread::sleep_for(std::chrono::milliseconds(20));}assert(ok);}
 // The guest sees the first committed cut although the host never hears of it.
 assert(until([&](auto now){return guest.host_world_status(now).observation&&guest_ids().size()==6;},8));
 const auto first=guest_ids();
 // Keep dropping through the relay lease and the publisher window.
 assert(until([&](auto){return pub.stats().renewed>=1&&dropped>3;},8));
 assert(!pub.stats().confirmed);
 drop_positive=false;
 // Recovery: confirmed, fresh IDs on the guest, none of the first generation.
 assert(until([&](auto now){const auto ids=guest_ids();return pub.stats().confirmed&&guest.host_world_status(now).observation&&ids.size()==6&&ids!=first;},8));
 for(auto id:guest_ids())assert(!std::binary_search(first.begin(),first.end(),id));
 // Stable afterwards: no further renewal while confirmations arrive.
 const auto renewed=pub.stats().renewed;assert(!until([&](auto){return pub.stats().renewed!=renewed;},3));
 assert(last==HostCut::Sent);
 run=false;up.join();down.join();close(front);close(back);
 std::printf("Lost first positive status through lease expiry: %u replies dropped, %llu renewal(s), recovered with fresh IDs PASS\n",dropped.load(),(unsigned long long)renewed);
}
