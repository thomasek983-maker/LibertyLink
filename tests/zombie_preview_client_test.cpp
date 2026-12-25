// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_zombie.h"
#include <cassert>
#include <map>
#include <set>
#include <thread>
#include <cstdio>
using namespace llmp_native;
struct Fake {
 struct State {uint32_t model;Pose pos;bool dead=false;};
 std::map<uint32_t,State> entities{{1,{0x1234,{500,500,20,0}}}};
 std::set<uint32_t> erased;
 unsigned spawns=0,attacks=0,requested=0,released=0,armed=0;
 uint32_t next=100;
 bool load=true,spot=true,faulty=false;
 bool exists(uint32_t p){return entities.count(p);}
 uint32_t model(uint32_t p){return entities.at(p).model;}
 bool dead(uint32_t p){return entities.at(p).dead;}
 Pose position(uint32_t p){return entities.at(p).pos;}
 bool available(uint32_t m){return m!=0;}
 void request(uint32_t){++requested;}
 bool loaded(uint32_t){return load;}
 void release(uint32_t){++released;}
 bool safe_position(Pose p,Pose& out){out=p;return spot;}
 uint32_t spawn(uint32_t model,Pose p){++spawns;if(faulty)return 1;entities.emplace(next,State{model,p});return next++;}
 void arm(uint32_t p){assert(p>=100);++armed;}
 void attack(uint32_t p,uint32_t me){assert(p>=100&&me==1);++attacks;}
 void erase(uint32_t p){assert(p>=100);erased.insert(p);entities.erase(p);}
};
int main(int argc,char** argv){
 ModulePacket p{};assert(!module_request(p,42,1,1,ModuleCommand::ZombieReport,0,19,{}));
 assert(module_request(p,42,1,1,ModuleCommand::ZombieReport,0,1,{}));
 Client host,guest;Pose h{500,500,20,0},g=h;
 Fake hostOps,guestOps;OnlineZombieWave wave,observer;
 auto local=Clock::now();ModuleState test{};test.host=11;test.zombie_active=true;test.zombie_token=1;test.joined=true;
 auto sendMock=[](ModuleCommand,uint8_t){return true;};
 for(unsigned i=0;i<20;++i){wave.tick(test,11,true,1,h,local+std::chrono::seconds(i*2),hostOps,sendMock);observer.tick(test,22,true,1,g,local+std::chrono::seconds(i*2),guestOps,sendMock);}
 assert(hostOps.spawns==4&&guestOps.spawns==0);wave.tick({},11,true,1,h,local+std::chrono::seconds(50),hostOps,sendMock);assert(hostOps.entities.size()==1&&!wave.has_work());
 if(argc!=2)return 0;
 auto port=unsigned(std::strtoul(argv[1],nullptr,10));bool mission=false,allowed=true;
 auto pump=[&](){auto now=Clock::now();host.tick(h,now,"127.0.0.1",port);guest.tick(g,now,"127.0.0.1",port);host.send_story_sample(mission,now);if(host.story(now).id==host.identity())guest.send_story_sample(false,now);local+=std::chrono::seconds(2);
  wave.tick(host.modules(now),host.identity(),allowed,1,h,local,hostOps,[&](ModuleCommand cmd,uint8_t c){return host.send_module(cmd,Clock::now(),0,c);});
  observer.tick(guest.modules(now),guest.identity(),true,1,g,local,guestOps,[&](ModuleCommand cmd,uint8_t c){return guest.send_module(cmd,Clock::now(),0,c);});
  std::this_thread::sleep_for(std::chrono::milliseconds(25));};
 auto until=[&](auto condition){auto end=Clock::now()+std::chrono::seconds(12);while(Clock::now()<end){pump();if(condition())return;}assert(false&&"timed out");};
 until([&]{return host.modules(Clock::now()).supported==module_supported&&guest.modules(Clock::now()).supported==module_supported;});
 assert(host.story(Clock::now()).id==host.identity());
 auto send=[&](Client& c,ModuleCommand cmd,uint16_t mask=0,uint8_t count=0){until([&]{return c.send_module(cmd,Clock::now(),mask,count);});};
 until([&]{return host.send_acl(ACLCommand::SetPlayer,Clock::now(),aclHeal,guest.identity());});until([&]{return guest.trainer_rights(Clock::now())==aclHeal;});
 send(host,ModuleCommand::Configure,module_zombie);until([&]{return guest.modules(Clock::now()).enabled==module_zombie;});
 assert(!guest.send_module(ModuleCommand::StartZombie,Clock::now()));
 send(host,ModuleCommand::StartZombie);until([&]{return host.modules(Clock::now()).zombie_active&&guest.modules(Clock::now()).zombie_active&&guest.host_permissions(Clock::now()).suspended;});
 assert(!guest.modules(Clock::now()).joined&&guestOps.spawns==0);send(guest,ModuleCommand::ObserveZombie);
 until([&]{return guest.modules(Clock::now()).joined;});assert(guest.trainer_rights(Clock::now())==0&&!guest.send_module(ModuleCommand::ZombieReport,Clock::now(),0,1));
 // Only fixture-owned native peds are marked dead; relay never receives client-supplied arbitrary guest scores.
 for(unsigned count=1;count<=18;++count){
  until([&]{return hostOps.entities.size()>1;});
  for(auto& entry:hostOps.entities)if(entry.first!=1){entry.second.dead=true;break;}
  until([&]{return host.modules(Clock::now()).zombie_count==count&&guest.modules(Clock::now()).zombie_count==count;});
 }
 until([&]{return host.modules(Clock::now()).zombie_won&&guest.modules(Clock::now()).zombie_won;});
 assert(hostOps.entities.size()==1&&guestOps.entities.size()==1&&guestOps.spawns==0);
 send(host,ModuleCommand::StopRace);until([&]{return !guest.modules(Clock::now()).race_active;});
 send(host,ModuleCommand::StartZombie);until([&]{return host.modules(Clock::now()).zombie_active&&hostOps.entities.size()>1;});
 allowed=false;until([&]{return !host.modules(Clock::now()).zombie_active;});
 assert(hostOps.entities.size()==1);allowed=true;
 send(host,ModuleCommand::StartZombie);until([&]{return host.modules(Clock::now()).zombie_active;});
 mission=true;until([&]{return guest.story(Clock::now()).active&&!guest.modules(Clock::now()).zombie_active&&hostOps.entities.size()==1;});
 std::puts("native v5 host-owned preview waves, observer non-spawn, validated reports, bounded completion, stop/mission cleanup passed");
}
