// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_zombie.h"
#include <cassert>
#include <map>
#include <set>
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
int main(){
 const Pose player{500,500,20,0};
 const auto start=Clock::time_point{}+std::chrono::seconds(1);
 ZombieMode m;Fake f;
 assert(!zombie_mode_on());m.tick(true,1,player,start,f);assert(!f.spawns);
 set_zombie_mode(true);
 for(int i=0;i<20;++i)m.tick(true,1,player,start+std::chrono::seconds(2*i),f);
 assert(f.spawns==4&&f.armed==4&&f.attacks>f.spawns);
 assert(local_zombie_progress().wave==1&&local_zombie_progress().alive==4);
 assert(f.requested==f.released);
 f.entities[100].dead=true;
 m.tick(true,1,player,start+std::chrono::seconds(41),f);
 assert(zombie_kill_count()==1&&f.erased.count(100)&&f.spawns==4);
 assert(local_zombie_progress().defeated==1&&local_zombie_progress().alive==3);
 for(auto& [id,p]:f.entities)if(id!=1)p.dead=true;
 m.tick(true,1,player,start+std::chrono::seconds(42),f);
 assert(zombie_kill_count()==4&&f.spawns==4&&local_zombie_progress().wave==2&&local_zombie_progress().rest_seconds==4);
 m.tick(true,1,player,start+std::chrono::seconds(45),f);assert(f.spawns==4);
 for(unsigned i=46;i<65;i+=2)m.tick(true,1,player,start+std::chrono::seconds(i),f);
 assert(f.spawns==10&&local_zombie_progress().wave==2&&local_zombie_progress().target==6);
 // A stale handle reused by a different native model is not ours to delete.
 f.entities[104].model=0x4567;
 m.tick(false,1,player,start+std::chrono::seconds(66),f);
 assert(!zombie_mode_on()&&!m.has_work()&&f.entities.size()==2&&!f.erased.count(104)&&f.entities.count(1));
 // Pending stream request is released on disabling before load.
 ZombieMode pending;Fake loading;loading.load=false;set_zombie_mode(true);
 pending.tick(true,1,player,start,loading);assert(loading.requested==1&&!loading.spawns);
 pending.tick(false,1,player,start+std::chrono::seconds(1),loading);
 assert(loading.released==1&&!pending.has_work()&&!zombie_mode_on());
 // Invalid/no ground never calls CreateChar; no runaway model loading.
 ZombieMode unsafe;Fake blocked;blocked.spot=false;set_zombie_mode(true);
 unsafe.tick(true,1,player,start,blocked);assert(!blocked.spawns&&blocked.released==1);
 blocked.spot=true;blocked.faulty=true;
 unsafe.tick(true,1,player,start+std::chrono::seconds(2),blocked);
 assert(blocked.spawns==1&&!blocked.armed&&!blocked.attacks);
 // The player themselves can never become an owned zombie or cleanup target.
 set_zombie_mode(false);unsafe.tick(true,1,player,start+std::chrono::seconds(3),blocked);
 assert(blocked.erased.empty()&&blocked.entities.count(1));
 ZombieMode deadline;Fake slow;slow.load=false;set_zombie_mode(true);
 deadline.tick(true,1,player,start,slow);
 deadline.tick(true,1,player,start+std::chrono::seconds(6),slow);
 assert(slow.released==1&&!slow.spawns);
 // Cutscene/loading suspension disarms now and releases on the next safe tick.
 ZombieMode suspended;Fake cutscene;set_zombie_mode(true);
 suspended.tick(true,1,player,start,cutscene);assert(cutscene.spawns==1);
 suspend_zombie_mode();assert(!zombie_mode_on()&&cutscene.erased.empty());
 set_zombie_mode(true);suspended.tick(true,1,player,start+std::chrono::seconds(1),cutscene);
 assert(!zombie_mode_on()&&cutscene.erased.count(100)&&!suspended.has_work());
 // Death disables the mode, even when F4 selection had been set.
 slow.entities[1].dead=true;
 deadline.tick(true,1,player,start+std::chrono::seconds(9),slow);
 assert(!zombie_mode_on()&&!deadline.has_work());
}
