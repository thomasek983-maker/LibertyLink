// SPDX-License-Identifier: GPL-3.0-only
// Guest hits on the host's own people: actual clients, publisher and relay, a
// lossy proxy before the guest. The two games' health values are the only fakes.
#include "../game-adapters/liberty-pro-max/llmp_host_world.h"
#undef NDEBUG
#include <arpa/inet.h>
#include <atomic>
#include <cassert>
#include <iostream>
#include <map>
#include <netinet/in.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
using namespace llmp_native;using std::chrono::milliseconds;
int main(int argc,char** argv){if(argc!=2)return 2;const unsigned port=unsigned(std::strtoul(argv[1],nullptr,10));setenv("LLMP_SYNC_WORLD_DAMAGE","1",1);
 { // rules without a network
  GuestWorldHits g;auto t=Clock::now()+milliseconds(5000);HostStoryState h{9,4,false,t};unsigned forgets=0,health=1000;std::vector<WorldHit> out;bool dead=false,mine=true,proven=true;
  auto step=[&](std::optional<WorldHit> r={},bool allowed=true){t+=milliseconds(130);g.inspect(allowed,t,[&](uint32_t,uint32_t)->std::optional<GuestWorldHits::Seen>{if(!proven)return std::nullopt;return GuestWorldHits::Seen{health,dead,mine};},[&](uint32_t){++forgets;});
   g.pump(5,h,r,t,[&](const WorldHit& x){out.push_back(x);});if(!dead)g.placed(70,1,2,t,[&]{return proven;},[&]{return health;},[&]{++forgets;},[&](uint32_t v){health=v;});};
  step();assert(out.empty()&&health==1000);health=970;step();assert(out.size()==1&&out[0].damage==30&&out[0].entity==70&&out[0].model==2&&health==1000);
  health=990;step();health=980;step();assert(out.back().seq==out[0].seq); // later shots wait
  auto r=out[0];r.result=1;step(r);assert(out.back().seq!=out[0].seq&&out.back().damage==30&&g.applied==1);
  r=out.back();r.result=2;step(r);assert(g.refused==1&&!g.flight().seq);
  auto n=out.size();mine=false;health=900;step();step();assert(out.size()==n&&health==1000); // somebody else, a fall, a car
  mine=true;proven=false;health=500;step();proven=true;health=1000;step();step();assert(out.size()==n); // unproven handle: nothing is claimed
  health=950;step();n=out.size();for(int i=0;i<12;++i)step();assert(g.lost==1);n=out.size();for(int i=0;i<4;++i)step();assert(out.size()==n); // given up for good
  dead=true;step();assert(out.back().damage==world_hit_max);n=out.size();h.active=true;step();assert(out.size()==n&&!g.flight().seq);
  HostWorldHits host;HostStoryState mineh{9,4,false,t};unsigned applies=0;std::vector<uint8_t> answers;WorldHit w{5,9,70,4,10,2,30,0};
  auto serve=[&](WorldHit x,bool ok=true,bool works=true){host.tick(ok,9,mineh,{x},[&](const WorldHit&){++applies;return works;},[&](const WorldHit& a){answers.push_back(a.result);});};
  serve(w,false);assert(!applies&&answers.empty());serve(w);serve(w);assert(applies==1&&answers==(std::vector<uint8_t>{1,1}));
  auto old=w;old.seq=9;serve(old);old=w;old.damage=99;serve(old);assert(applies==1&&answers.size()==2);w.seq=11;serve(w,true,false);serve(w);assert(applies==2&&answers.back()==2);
 }
 { // Failed or clamped restore must never establish a synthetic full gauge.
  GuestWorldHits g;auto t=Clock::now();HostStoryState host{9,4,false,t};uint32_t health=100;bool proven=true,write_effect=false;unsigned sends=0,writes=0,damage=0;uint32_t clamp=0;
  auto place=[&](){g.placed(70,1,2,t,[&]{return proven;},[&]{return health;},[]{},[&](uint32_t h){++writes;if(write_effect)health=clamp?clamp:h;});};
  auto inspect=[&](){t+=milliseconds(10);g.inspect(true,t,[&](uint32_t,uint32_t)->std::optional<GuestWorldHits::Seen>{return GuestWorldHits::Seen{health,false,true};},[](uint32_t){});g.pump(5,host,std::nullopt,t,[&](const WorldHit& h){++sends;damage=h.damage;});};
  place();inspect();assert(!sends&&writes==1&&health==100);
  write_effect=true;clamp=900;place();inspect();assert(!sends&&writes==2&&health==900);
  proven=false;place();inspect();assert(!sends&&writes==2);
  clamp=0;proven=true;place();inspect();assert(!sends&&writes==3&&health==1000);
  health=950;inspect();assert(sends==1&&damage==50);
 }
 const int front=socket(AF_INET,SOCK_DGRAM,0),back=socket(AF_INET,SOCK_DGRAM,0);sockaddr_in any{};any.sin_family=AF_INET;any.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
 assert(!bind(front,reinterpret_cast<sockaddr*>(&any),sizeof(any))&&!bind(back,reinterpret_cast<sockaddr*>(&any),sizeof(any)));sockaddr_in f{};socklen_t len=sizeof(f);assert(!getsockname(front,reinterpret_cast<sockaddr*>(&f),&len));const unsigned proxy=ntohs(f.sin_port);
 sockaddr_in relay=any;relay.sin_port=htons(uint16_t(port));timeval tv{0,20000};setsockopt(front,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof(tv));setsockopt(back,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof(tv));
 std::atomic<bool> run=true,known=false,repeat=false;std::atomic<int> lose=0;sockaddr_in peer{};
 std::thread up([&]{uint8_t b[1500];while(run){sockaddr_in from{};socklen_t l=sizeof(from);const auto n=recvfrom(front,b,sizeof(b),0,reinterpret_cast<sockaddr*>(&from),&l);if(n<=0)continue;peer=from;known=true;
  const int copies=repeat&&n==40&&!std::memcmp(b,"LLWHUP00",8)?3:1;for(int i=0;i<copies;++i)(void)!sendto(back,b,size_t(n),0,reinterpret_cast<sockaddr*>(&relay),sizeof(relay));}});
 std::thread down([&]{uint8_t b[1500];while(run){const auto n=recvfrom(back,b,sizeof(b),0,nullptr,nullptr);if(n<=0||!known)continue;if(n>=8&&!std::memcmp(b,"LLWHRC00",8)&&lose>0){--lose;continue;}(void)!sendto(front,b,size_t(n),0,reinterpret_cast<sockaddr*>(&peer),sizeof(peer));}});
 Client host,guest;Pose hp{100,100,5,0},gp{110,100,5,0};HostWorldPublisher pub;HostWorldHits inbox;GuestWorldHits hits;bool mission=false,host_ready=true,last_frame_due=false,report_sent_nondue=false;unsigned applies=0;
 struct Real {Pose at;int health=100;};std::map<uint32_t,Real> people{{257,{{112,105,5,0}}},{513,{{120,105,5,0}}},{769,{{185,105,5,0}}}};const uint32_t model=0x22222222u;
 struct Copy {uint32_t handle;unsigned health=world_target_health;};std::map<uint64_t,Copy> copies;uint32_t next=1000;
 auto frame=[&]{const auto now=Clock::now();host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(mission,now);guest.tick(gp,now,"127.0.0.1",proxy);guest.send_story_sample(false,now);
  WorldEntity self{};self.id=self.owner=guest.identity();self.kind=WorldPlayer;self.op=WorldSpawn;self.model=100;self.health=100;self.x=gp.x;self.y=gp.y;self.z=gp.z;if(self.id)guest.send_world({self},now);
  EntityPoolCut cut;cut.failure=PoolFailure::None;cut.pool=0x10000;cut.objects=0x20000;cut.flags=0x30000;cut.count=8;cut.entry=256;for(const auto& p:people)cut.handles.push_back(p.first);
  last_frame_due=pub.due(now);if(last_frame_due){const auto result=pub.publish(host,hp,host_world_all,now,[&]{return cut;},[]{EntityPoolCut c;c.failure=PoolFailure::None;return c;},[&](uint8_t,uint32_t h,WorldEntity& e){const auto& p=people.at(h);if(p.health<=0)return HostRead::Excluded;e.model=model;e.x=p.at.x;e.y=p.at.y;e.z=p.at.z;e.flags=world_host_visual_ped;return HostRead::Eligible;},[](uint8_t,const EntityPoolCut&){return true;});
  inbox.tick(result==HostCut::Sent&&host_ready,host.identity(),host.story(now),host.take_world_hits(),[&](const WorldHit& x){const auto p=pub.published_ped_proof(x.entity,now);if(!p||p->model!=x.model||people.at(p->handle).health<=0||!world_hit_in_reach(host.peers,x.guest,people.at(p->handle).at,now))return false;++applies;people.at(p->handle).health-=x.damage;return true;},[&](const WorldHit& a){host.answer_world_hit(a,now);});}
  hits.inspect(guest.relay_carries_world_hits(now),now,[&](uint32_t h,uint32_t)->std::optional<GuestWorldHits::Seen>{for(const auto& c:copies)if(c.second.handle==h)return GuestWorldHits::Seen{c.second.health,false,true};return std::nullopt;},[](uint32_t){});
  hits.pump(guest.identity(),guest.story(now),guest.world_hit_receipt(),now,[&](const WorldHit& x){if(!last_frame_due)report_sent_nondue=true;guest.send_world_hit(x,now);});
  std::map<uint64_t,Copy> shown;for(const auto& e:guest.world_entities)if(e.kind==WorldPed&&e.op!=WorldDespawn&&e.owner==host.identity()){auto it=copies.find(e.id);shown[e.id]=it==copies.end()?Copy{next++}:it->second;}copies=shown;
  for(auto& c:copies)hits.placed(c.first,c.second.handle,model,now,[]{return true;},[&]{return c.second.health;},[]{},[&](uint32_t v){c.second.health=v;});
  std::this_thread::sleep_for(milliseconds(10));};
 auto until=[&](auto ok,int ms){const auto end=Clock::now()+milliseconds(ms);while(Clock::now()<end){frame();if(ok())return true;}return false;};
 auto copy=[&](uint32_t h)->Copy*{for(auto& c:copies){const auto p=pub.published_ped(c.first);if(p&&p->handle==h)return &c.second;}return nullptr;};
 {const auto end=Clock::now()+milliseconds(6000);bool ok=false;while(!ok&&Clock::now()<end){const auto now=Clock::now();host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(false,now);ok=host.identity()&&host.story(now).id==host.identity();std::this_thread::sleep_for(milliseconds(10));}assert(ok);}
 assert(until([&]{return copy(257)&&copy(513)&&copy(769)&&guest.relay_carries_world_hits(Clock::now());},8000));until([]{return false;},200);
 // Begin a real report just after a completed cut. Normal intervening frames
 // do not drain the host inbox; the next successful cut revalidates the target.
 assert(until([&]{return last_frame_due;},700));copy(257)->health-=40;frame();assert(!last_frame_due&&report_sent_nondue&&applies==0);std::this_thread::sleep_for(milliseconds(25));frame();assert(!last_frame_due&&applies==0);
 assert(until([&]{return hits.applied==1;},3000)&&people[257].health==60&&applies==1);
 // Lost answers and duplicated reports still hurt the person exactly once.
 lose=3;repeat=true;copy(257)->health-=25;assert(until([&]{return hits.applied==2;},3000)&&people[257].health==35&&applies==2);repeat=false;
 // The final shot kills the host's person, who then leaves the guest's world.
 copy(257)->health-=50;assert(until([&]{return people[257].health<=0;},3000));assert(until([&]{return copies.size()==2;},4000));assert(people[513].health==100&&applies==3);
 // Out of reach, a busy host and a host mission: nobody is hurt, nothing comes late.
 copy(769)->health-=50;assert(!until([&]{return people[769].health!=100;},1900)&&hits.lost==1);
 host_ready=false;copy(513)->health-=50;until([]{return false;},1900);host_ready=true;assert(!until([&]{return people[513].health!=100;},600)&&hits.lost==2);
 gp.car=5;until([]{return false;},300);copy(513)->health-=50;assert(!until([&]{return people[513].health!=100;},1900));gp.car=0;until([]{return false;},400);assert(people[513].health==100);
 mission=true;assert(until([&]{return guest.story(Clock::now()).active;},4000));if(auto* c=copy(513))c->health-=50;assert(!until([&]{return people[513].health!=100;},1200));
 run=false;up.join();down.join();close(front);close(back);
 std::cout<<"Guest hits hurt the host's own people exactly once through loss and duplicates; out of reach, busy, driving and late ones do not PASS\n";
}
