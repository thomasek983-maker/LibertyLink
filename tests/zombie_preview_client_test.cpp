// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_minigames.h"
#include <cassert>
#include <cstdlib>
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
 // An interrupted round stays retired. Epoch changes distinguish a new
 // host session even if its server reuses the previous numeric token.
 {
  Fake ops;OnlineZombieWave fresh;auto state=test;state.epoch=7;
  unsigned retries=0;
  auto stop=[&](ModuleCommand cmd,uint8_t){assert(cmd==ModuleCommand::StopRace);++retries;return false;};
  auto step=[&](ModuleState s){local+=std::chrono::seconds(2);fresh.tick(s,11,true,1,h,local,ops,stop);};
  step(state);assert(ops.spawns==1);
  step({});step({});assert(ops.entities.size()==1&&retries==0&&!fresh.has_work());
  step(state);step(state);assert(ops.spawns==1&&retries==2);
  ++state.epoch;step(state);assert(ops.spawns==2&&retries==2);
  state.zombie_finished=true;step(state);assert(ops.entities.size()==1&&!fresh.has_work());
  state.zombie_finished=false;step(state);assert(retries==3);
  ++state.zombie_token;state.zombie_count=3;step(state);assert(retries==4&&ops.spawns==2);
  ++state.zombie_token;state.zombie_count=0;ops.load=false;step(state);
  assert(fresh.mode.pending);step({});assert(ops.requested==ops.released&&!fresh.has_work());
 }
 if(argc!=2)return 0;
 auto port=unsigned(std::strtoul(argv[1],nullptr,10));bool mission=false,allowed=true;
 auto pump=[&](){auto now=Clock::now();host.tick(h,now,"127.0.0.1",port);guest.tick(g,now,"127.0.0.1",port);host.send_story_sample(mission,now);if(host.story(now).id==host.identity())guest.send_story_sample(false,now);local+=std::chrono::seconds(2);
  wave.tick(host.modules(now),host.identity(),allowed,1,h,local,hostOps,[&](ModuleCommand cmd,uint8_t c){return host.send_module(cmd,Clock::now(),0,c);});
  observer.tick(guest.modules(now),guest.identity(),true,1,g,local,guestOps,[&](ModuleCommand cmd,uint8_t c){return guest.send_module(cmd,Clock::now(),0,c);});
  std::this_thread::sleep_for(std::chrono::milliseconds(25));};
 auto until=[&](auto condition){auto end=Clock::now()+std::chrono::seconds(12);while(Clock::now()<end){pump();if(condition())return;}std::fputs("zombie test timed out\n",stderr);std::exit(1);};
 until([&]{return host.modules(Clock::now()).supported==module_supported&&guest.modules(Clock::now()).supported==module_supported;});
 assert(host.story(Clock::now()).id==host.identity());
 until([&]{return host.send_acl(ACLCommand::SetPlayer,Clock::now(),aclHeal,guest.identity());});until([&]{return guest.trainer_rights(Clock::now())==aclHeal;});
 MiniGamesMenu hostMenu,guestMenu;
 auto choose=[&](Client& c,MiniGamesMenu& menu,unsigned row){
  bool sent=false;
  auto frame=[&](unsigned vk){
   auto now=Clock::now();
   MiniGameKeyFrame keys{};keys.hit[vk]=true;
   const auto pos=c.acknowledged;
   auto send=[&](ModuleCommand cmd,uint16_t mask,uint8_t laps,const std::vector<ModulePoint>& points){
    sent=c.send_module(cmd,now,mask,laps,points);return sent;
   };
   auto noop=[](auto&&...){};
   menu.frame_online(now,MiniAccess::Ready,c.modules(now),c.identity(),true,
    driving(pos)&&pos.owner==c.identity(),{pos.x,pos.y,pos.z},keys,false,send,noop,noop);
  };
  menu.close_immediate();menu.toggle();
  for(unsigned i=0;i<row;++i)frame(0x28);
  frame(0x0d);
  return sent;
 };
 until([&]{return choose(host,hostMenu,19);});until([&]{return guest.modules(Clock::now()).enabled==module_zombie;});
 assert(!guest.send_module(ModuleCommand::StartZombie,Clock::now()));
 until([&]{return choose(host,hostMenu,20);});until([&]{return host.modules(Clock::now()).zombie_active&&guest.modules(Clock::now()).zombie_active&&guest.host_permissions(Clock::now()).suspended;});
 assert(!guest.modules(Clock::now()).joined&&guestOps.spawns==0);until([&]{return choose(guest,guestMenu,21);});
 until([&]{return guest.modules(Clock::now()).joined;});assert(guest.trainer_rights(Clock::now())==0&&!guest.send_module(ModuleCommand::ZombieReport,Clock::now(),0,1));
 // Host dies, first Stop is lost, then the module snapshot expires. Use
 // the real client freshness gate with a projected clock (no 3 s sleep).
 until([&]{return hostOps.entities.size()>1;});
 const auto round=host.modules(Clock::now());
 const auto before=hostOps.spawns;
 unsigned stops=0;
 auto drop=[&](ModuleCommand cmd,uint8_t){assert(cmd==ModuleCommand::StopRace);++stops;return false;};
 hostOps.entities.at(1).dead=true;
 wave.tick(round,host.identity(),true,1,h,local,hostOps,drop);
 assert(stops==1&&hostOps.entities.size()==1);
 hostOps.entities.at(1).dead=false;
 const auto stale=host.modules(Clock::now()+std::chrono::seconds(4));
 assert(!stale.zombie_active);
 wave.tick(stale,host.identity(),true,1,h,local,hostOps,drop);
 assert(stops==1&&!wave.has_work());
 for(int i=0;i<3;++i)pump();
 if(hostOps.spawns!=before||hostOps.entities.size()!=1){
  std::fputs("same zombie round respawned after host death and stale snapshot\n",stderr);
  return 1;
 }
 until([&]{return !host.modules(Clock::now()).race_active&&!guest.modules(Clock::now()).race_active;});
 until([&]{return choose(host,hostMenu,20);});
 until([&]{const auto s=host.modules(Clock::now());return s.zombie_active&&s.zombie_token!=round.zombie_token&&guest.modules(Clock::now()).zombie_active&&hostOps.entities.size()>1;});
 until([&]{return choose(guest,guestMenu,21);});
 until([&]{return guest.modules(Clock::now()).joined;});
 // Only fixture-owned native peds are marked dead; relay never receives client-supplied arbitrary guest scores.
 for(unsigned count=1;count<=18;++count){
  until([&]{return hostOps.entities.size()>1;});
  for(auto& entry:hostOps.entities)if(entry.first!=1){entry.second.dead=true;break;}
  until([&]{return host.modules(Clock::now()).zombie_count==count&&guest.modules(Clock::now()).zombie_count==count;});
 }
 until([&]{return host.modules(Clock::now()).zombie_won&&guest.modules(Clock::now()).zombie_won;});
 assert(hostOps.entities.size()==1&&guestOps.entities.size()==1&&guestOps.spawns==0);
 until([&]{return choose(host,hostMenu,14);});until([&]{return !guest.modules(Clock::now()).race_active&&!host.modules(Clock::now()).race_active;});
 until([&]{return choose(host,hostMenu,20);});until([&]{return host.modules(Clock::now()).zombie_active&&hostOps.entities.size()>1;});
 allowed=false;until([&]{return !host.modules(Clock::now()).zombie_active;});
 assert(hostOps.entities.size()==1);allowed=true;
 until([&]{return choose(host,hostMenu,20);});until([&]{return host.modules(Clock::now()).zombie_active;});
 mission=true;until([&]{return guest.story(Clock::now()).active&&!guest.modules(Clock::now()).zombie_active&&hostOps.entities.size()==1;});
 std::puts("F3 v5 death, lost stop, stale state, restart, host-owned preview waves, observer non-spawn, validated reports, bounded completion, stop/mission cleanup passed");
}
