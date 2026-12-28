// SPDX-License-Identifier: GPL-3.0-only
// Domi #8103743909 as an actual network test: actual C++ host and guest,
// actual Go relay, loopback fault proxy in front of the GUEST. After the host
// moves its entity (x110 -> x150), the proxy drops every LLW1 snapshot to the
// guest but passes LLW2 status/bindings. The guest still holds the old x110
// record; its receipt must never be credited as the newer cut.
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
 assert(!ambient_ped_sync_enabled()&&!ambient_vehicle_sync_enabled()&&!moving_traffic_sync_enabled()&&!host_ped_vitality_enabled()&&!host_car_return_opted_in());
 const int front=socket(AF_INET,SOCK_DGRAM,0),back=socket(AF_INET,SOCK_DGRAM,0);assert(front>=0&&back>=0);
 sockaddr_in any{};any.sin_family=AF_INET;any.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
 assert(bind(front,reinterpret_cast<sockaddr*>(&any),sizeof(any))==0);assert(bind(back,reinterpret_cast<sockaddr*>(&any),sizeof(any))==0);
 socklen_t len=sizeof(any);sockaddr_in f{};assert(getsockname(front,reinterpret_cast<sockaddr*>(&f),&len)==0);const unsigned proxy_port=ntohs(f.sin_port);
 sockaddr_in relay{};relay.sin_family=AF_INET;relay.sin_port=htons(uint16_t(port));relay.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
 timeval tv{0,20000};setsockopt(front,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof(tv));setsockopt(back,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof(tv));
 std::atomic<bool> run=true,drop_snapshots=false,malformed_sent=false;std::atomic<unsigned> dropped=0,aged_queries=0;sockaddr_in guest_addr{};std::atomic<bool> known=false;
 std::thread up([&]{uint8_t b[1500];while(run){sockaddr_in from{};socklen_t l=sizeof(from);const auto n=recvfrom(front,b,sizeof(b),0,reinterpret_cast<sockaddr*>(&from),&l);
  if(n>0){guest_addr=from;known=true;if(n>=8&&!std::memcmp(b,"LLW2QRY2",8))++aged_queries;sendto(back,b,size_t(n),0,reinterpret_cast<sockaddr*>(&relay),sizeof(relay));}}});
 std::thread down([&]{uint8_t b[1500];while(run){const auto n=recvfrom(back,b,sizeof(b),0,nullptr,nullptr);
  if(n<=0||!known)continue;
  if(drop_snapshots&&n>=8&&!std::memcmp(b,"LLW1SNAP",8)){
   ++dropped;
   // One corrupt record should be refused before it can create a conflict
   // or trigger the read-only age poll. All valid snapshots stay dropped.
   if(n>=ssize_t(world_header_size+world_record_size)&&!malformed_sent.exchange(true)){
    b[world_header_size+17]=0xff;
    sendto(front,b,size_t(n),0,reinterpret_cast<sockaddr*>(const_cast<sockaddr_in*>(&guest_addr)),sizeof(guest_addr));
   }
   continue;
  }
  sendto(front,b,size_t(n),0,reinterpret_cast<sockaddr*>(const_cast<sockaddr_in*>(&guest_addr)),sizeof(guest_addr));}});
 Client host,guest;Pose hp{100,100,5,0},gp{104,100,5,0};
 HostWorldPublisher pub;
 Pose entity{110,103,5,0};
 auto cut=[&](){EntityPoolCut c;c.failure=PoolFailure::None;c.handles={2<<8|1};return c;};
 auto none=[](){return EntityPoolCut{};};
 auto read=[&](uint8_t,uint32_t,WorldEntity& e){e.model=0x22222222u;e.x=entity.x;e.y=entity.y;e.z=entity.z;e.flags=world_host_visual_ped;return HostRead::Eligible;};
 auto applied=[&](){std::vector<WorldEntity> v;for(const auto& e:guest.world_entities)if(e.owner==host.identity()&&e.op!=WorldDespawn&&e.kind==WorldPed)v.push_back(e);return v;};
 auto frame=[&](auto now){host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(false,now);guest.tick(gp,now,"127.0.0.1",proxy_port);guest.send_story_sample(false,now);
  pub.publish(host,hp,host_world_peds,now,cut,none,read,[](uint8_t,const EntityPoolCut&){return true;});
  guest.send_host_world_receipt(applied(),now);};
 auto until=[&](auto predicate,int seconds){const auto end=Clock::now()+std::chrono::seconds(seconds);while(Clock::now()<end){auto now=Clock::now();frame(now);if(predicate(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(20));}return false;};
 {const auto end=Clock::now()+std::chrono::seconds(8);bool ok=false;while(Clock::now()<end&&!ok){auto now=Clock::now();host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(false,now);ok=host.connected(now)&&host.story(now).id==host.identity()&&host.host_world_status(now).incarnation;std::this_thread::sleep_for(std::chrono::milliseconds(20));}assert(ok);}
 // Normal: the guest's receipt credits its record.
 assert(until([&](auto now){const auto r=host.host_world_receipts(now);return r.size()==1&&r[0].applied==1&&r[0].eligible==1;},8));
 assert(aged_queries.load()==0); // unchanged diagnostic view has no reason to poll age
 // The entity moves; snapshots to the guest are now lost, status still flows.
 drop_snapshots=true;entity.x=150;
 // The first upload after the move is the first commit carrying x150.
 const uint32_t moved_commit=host.host_world_upload_sequence()+1;
 assert(until([&](auto now){return int32_t(guest.host_world_status(now).committed-moved_commit)>=0&&dropped>3;},6));
 {const auto* e=guest.world_entity(applied().front().id);assert(e&&e->x<111.f);} // guest really holds the old x110 record
 // For the whole lossy window: no receipt names a commit at or after the move.
 unsigned checks=0;const auto end=Clock::now()+std::chrono::seconds(2);
 while(Clock::now()<end){auto now=Clock::now();frame(now);for(const auto& r:host.host_world_receipts(now)){++checks;assert(int32_t(r.committed-moved_commit)<0);}std::this_thread::sleep_for(std::chrono::milliseconds(20));}
 assert(malformed_sent.load()&&aged_queries.load()==0); // neither loss nor malformed bytes trigger age proof
 // Recovery: snapshots flow again; the newer cut is acknowledged with x150.
 drop_snapshots=false;
 bool age_reconciliation_seen=false;
 assert(until([&](auto now){const auto status=guest.host_world_status(now);age_reconciliation_seen=age_reconciliation_seen||(status.age_verified&&int32_t(status.committed-moved_commit)>=0);const auto r=host.host_world_receipts(now);const auto a=applied();return age_reconciliation_seen&&r.size()==1&&r[0].applied==1&&int32_t(r[0].committed-moved_commit)>=0&&!a.empty()&&a.front().x>149.f;},8));
 assert(aged_queries.load()>0); // real changed complete record needed scoped age proof
 run=false;up.join();down.join();close(front);close(back);
 std::printf("Old snapshot never credited as newer cut: %u snapshots dropped, %u stale-window receipt checks, recovery acknowledged PASS\n",dropped.load(),checks);
}
