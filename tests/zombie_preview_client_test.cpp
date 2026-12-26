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
 assert(hostOps.spawns==4&&guestOps.spawns==0);wave.tick({},11,true,1,h,local+std::chrono::seconds(40),hostOps,sendMock);assert(hostOps.entities.size()==1&&!wave.has_work());
 // A brief loss of fresh module state must tear down native actors, not
 // restart the same relay event when its previously accepted token returns.
 const auto fault_time=local+std::chrono::seconds(60);
 Fake interrupted;OnlineZombieWave guarded;unsigned stopRequests=0;
 auto countStop=[&](ModuleCommand cmd,uint8_t){if(cmd==ModuleCommand::StopRace)++stopRequests;return true;};
 test.epoch=77;test.zombie_token=10;
 guarded.tick(test,11,true,1,h,fault_time,interrupted,countStop);
 assert(interrupted.spawns==1);
 interrupted.entities[100].dead=true;
 guarded.tick(test,11,true,1,h,fault_time+std::chrono::seconds(2),interrupted,countStop);
 assert(guarded.mode.confirmed_kills==1);test.zombie_count=1;
 guarded.tick({},11,true,1,h,fault_time+std::chrono::seconds(5),interrupted,countStop);
 assert(interrupted.entities.size()==1&&!guarded.has_work());
 const auto before=interrupted.spawns;
 guarded.tick(test,11,true,1,h,fault_time+std::chrono::seconds(6),interrupted,countStop);
 assert(interrupted.spawns==before&&stopRequests==1);
 guarded.tick(test,11,true,1,h,fault_time+std::chrono::seconds(7),interrupted,countStop);
 assert(interrupted.spawns==before&&stopRequests==2);
 // New event token, even in the same epoch, is a genuine fresh start.
 test.zombie_token=11;test.zombie_count=0;
 guarded.tick(test,11,true,1,h,fault_time+std::chrono::seconds(8),interrupted,countStop);
 assert(interrupted.spawns==before+1);
 // A cutscene/mission hook can latch abort before the next safe native tick.
 suspend_zombie_mode();guarded.aborted=true;
 guarded.tick({},11,true,1,h,fault_time+std::chrono::seconds(9),interrupted,countStop);
 assert(interrupted.entities.count(102)&&!interrupted.erased.count(102));
 interrupted.entities.erase(102); // fixture teardown only; production never deletes an unproven handle
 guarded.tick(test,11,true,1,h,fault_time+std::chrono::seconds(10),interrupted,countStop);
 assert(interrupted.spawns==before+1&&stopRequests==3);
 test.zombie_finished=true;
 guarded.tick(test,11,true,1,h,fault_time+std::chrono::seconds(11),interrupted,countStop);
 assert(interrupted.spawns==before+1&&stopRequests==3&&!guarded.has_work());
 // Relay handover/new epoch can legitimately reuse a numerical token.
 test.epoch=78;test.zombie_finished=false;
 guarded.tick(test,11,true,1,h,fault_time+std::chrono::seconds(12),interrupted,countStop);
 assert(interrupted.spawns==before+2&&stopRequests==3);
 guarded.tick({},11,true,1,h,fault_time+std::chrono::seconds(13),interrupted,countStop);
 test.host=22;
 guarded.tick(test,11,true,1,h,fault_time+std::chrono::seconds(14),interrupted,countStop);
 assert(interrupted.spawns==before+2&&stopRequests==3&&!guarded.has_work());
 // A recreated native controller must never invent already-scored actors.
 Fake resumed;OnlineZombieWave fresh;unsigned invalidStops=0;
 test.host=11;test.epoch=79;test.zombie_token=12;test.zombie_count=4;
 auto stopOnly=[&](ModuleCommand c,uint8_t){assert(c==ModuleCommand::StopRace);++invalidStops;return true;};
 fresh.tick(test,11,true,1,h,fault_time+std::chrono::seconds(15),resumed,stopOnly);
 assert(resumed.spawns==0&&resumed.requested==0&&invalidStops==1&&fresh.aborted&&fresh.rejected(test));
 fresh.tick({},11,true,1,h,fault_time+std::chrono::seconds(16),resumed,stopOnly);
 fresh.tick(test,11,true,1,h,fault_time+std::chrono::seconds(17),resumed,stopOnly);
 assert(resumed.spawns==0&&invalidStops==2);
 test.zombie_token=13;test.zombie_count=0;
 fresh.tick(test,11,true,1,h,fault_time+std::chrono::seconds(18),resumed,stopOnly);
 assert(resumed.spawns==1&&invalidStops==2);


 // A host-local reused/unreadable handle is not an authoritative observed death.
 Fake unknown;OnlineZombieWave uncertain;unsigned stops=0,reports=0;
 test.zombie_token=14;auto n=fault_time+std::chrono::seconds(19);
 auto count=[&](ModuleCommand c,uint8_t){if(c==ModuleCommand::StopRace)++stops;else if(c==ModuleCommand::ZombieReport)++reports;return true;};
 uncertain.tick(test,11,true,1,h,n,unknown,count);assert(unknown.spawns==1);
 unknown.entities[100].pos.x=unbits(0x7fc00000u);unknown.entities[100].dead=true;
 uncertain.tick(test,11,true,1,h,n+std::chrono::seconds(1),unknown,count);
 assert(stops==1&&reports==0&&uncertain.rejected(test)&&unknown.erased.empty());
 uncertain.tick(test,11,true,1,h,n+std::chrono::seconds(2),unknown,count);
 assert(stops==2&&reports==0&&unknown.spawns==1&&unknown.erased.empty());
 // Tom's retired-round retry remains required even if StopRace transmission
 // fails. The same token must not respawn; a new epoch may start independently.
 Fake dropped;OnlineZombieWave retired;test.zombie_token=15;test.epoch=80;test.zombie_count=0;
 unsigned failed=0;auto denied_stop=[&](ModuleCommand c,uint8_t){assert(c==ModuleCommand::StopRace);++failed;return false;};
 auto rt=fault_time+std::chrono::seconds(30);retired.tick(test,11,true,1,h,rt,dropped,denied_stop);assert(dropped.spawns==1);
 retired.tick({},11,true,1,h,rt+std::chrono::seconds(2),dropped,denied_stop);assert(!retired.has_work()&&dropped.entities.size()==1);
 retired.tick(test,11,true,1,h,rt+std::chrono::seconds(3),dropped,denied_stop);
 retired.tick(test,11,true,1,h,rt+std::chrono::seconds(4),dropped,denied_stop);assert(failed==2&&dropped.spawns==1);
 ++test.epoch;retired.tick(test,11,true,1,h,rt+std::chrono::seconds(5),dropped,denied_stop);assert(dropped.spawns==2);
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
