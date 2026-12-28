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
 assert(f.requested==f.released&&zombie_local_result==ZombieLocalResult::Active);
 assert(zombie_wave_number(zombie_kill_count())==1&&zombie_seconds_left(start+std::chrono::seconds(38))==142);
 f.entities[100].dead=true;
 m.tick(true,1,player,start+std::chrono::seconds(41),f);
 assert(zombie_kill_count()==1&&f.erased.count(100)&&f.spawns==4); // no extra wave NPC until stage complete
 // A stale handle reused by a different native model is not ours to delete.
 f.entities[101].model=0x4567;
 m.tick(false,1,player,start+std::chrono::seconds(42),f);
 assert(!zombie_mode_on()&&!m.has_work()&&f.entities.size()==2&&!f.erased.count(101)&&f.entities.count(1));
 assert(zombie_local_result==ZombieLocalResult::Stopped&&zombie_result_visible(start+std::chrono::seconds(43)));
 // Three finite native spawn quotas. No synthetic advancement on escape or disappearance.
 ZombieMode challenge;Fake live;set_zombie_mode(true);
 auto now=start;auto tick=[&]{challenge.tick(true,1,player,now,live);now+=std::chrono::seconds(2);};
 for(int i=0;i<8;i++)tick();
 assert(live.spawns==4&&challenge.confirmed_kills==0);
 live.entities.erase(100);tick();assert(challenge.confirmed_kills==0&&live.spawns==5);
 // Another genuine stream-out frees a slot, never gives a kill.
 live.entities.erase(101);tick();assert(challenge.confirmed_kills==0&&live.spawns==6);
 auto down_all=[&]{for(auto& [id,entity]:live.entities)if(id!=1)entity.dead=true;};
 down_all();tick();assert(challenge.confirmed_kills==4&&zombie_wave_number(zombie_kill_count())==2&&zombie_local_rest_until>now&&zombie_local_alive==0);
 const auto first_break_spawns=live.spawns;tick();assert(live.spawns==first_break_spawns);
 for(int i=0;i<8;i++)tick();
 assert(live.spawns==12&&live.entities.size()==7);
 down_all();tick();assert(challenge.confirmed_kills==10&&zombie_wave_number(zombie_kill_count())==3&&zombie_local_rest_until>now&&zombie_local_alive==0);
 const auto second_break_spawns=live.spawns;tick();assert(live.spawns==second_break_spawns);
 for(int i=0;i<10;i++)tick();
 assert(live.spawns==20&&live.entities.size()==9);
 down_all();tick();assert(challenge.confirmed_kills==18&&zombie_local_result==ZombieLocalResult::Won);
 assert(!zombie_mode_on()&&!challenge.has_work()&&live.entities.size()==1&&zombie_result_visible(now));
 assert(!zombie_result_visible(now+std::chrono::seconds(5)));
 ZombieMode timeout;Fake timed;set_zombie_mode(true);timeout.tick(true,1,player,start,timed);
 timeout.tick(true,1,player,start+std::chrono::seconds(180),timed);
 assert(zombie_local_result==ZombieLocalResult::TimeUp&&!timeout.has_work()&&timed.entities.size()==2&&!timed.erased.count(100));
 ZombieMode death;Fake dead;set_zombie_mode(true);death.tick(true,1,player,start,dead);
 dead.entities[1].dead=true;death.tick(false,1,{},start+std::chrono::seconds(1),dead);
 assert(zombie_local_result==ZombieLocalResult::PlayerDown&&!death.has_work()&&dead.entities.size()==1);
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
 // Cutscene/loading suspension invalidates prior handle ownership. The same
 // model at the same numeric handle is never erased after the boundary.
 ZombieMode suspended;Fake cutscene;set_zombie_mode(true);
 suspended.tick(true,1,player,start,cutscene);assert(cutscene.spawns==1);
 suspend_zombie_mode();assert(!zombie_mode_on()&&cutscene.erased.empty());
 set_zombie_mode(true);suspended.tick(true,1,player,start+std::chrono::seconds(1),cutscene);
 assert(!zombie_mode_on()&&!cutscene.erased.count(100)&&cutscene.entities.count(100)&&!suspended.has_work());
 // Position continuity guards actual attack/erase/death accounting. A
 // same-model recycled handle at an unrelated position cannot be killed or deleted.
 ZombieMode escaped;Fake distant_actor;set_zombie_mode(true);
 escaped.tick(true,1,player,start,distant_actor);
 escaped.tick(true,1,{700,500,20,0},start+std::chrono::seconds(1),distant_actor);
 assert(distant_actor.erased.count(100)&&zombie_kill_count()==0&&escaped.has_work());
 set_zombie_mode(false);escaped.tick(true,1,player,start+std::chrono::seconds(2),distant_actor);
 ZombieMode recycled;Fake replacement;set_zombie_mode(true);
 recycled.tick(true,1,player,start,replacement);auto previous=replacement.attacks;
 replacement.entities[100].pos={900,900,20,0};replacement.entities[100].dead=true;
 recycled.tick(true,1,player,start+std::chrono::seconds(1),replacement);
 assert(recycled.continuity_failed&&!recycled.has_work()&&!replacement.erased.count(100));
 assert(replacement.attacks==previous&&zombie_kill_count()==0&&zombie_local_result==ZombieLocalResult::Stopped);
 ZombieMode unreadable;Fake nan;set_zombie_mode(true);
 unreadable.tick(true,1,player,start,nan);nan.entities[100].pos.x=unbits(0x7fc00000u);
 unreadable.tick(true,1,player,start+std::chrono::seconds(1),nan);
 assert(unreadable.continuity_failed&&!unreadable.has_work()&&nan.erased.empty()&&zombie_kill_count()==0);
 ZombieMode missed;Fake gap;set_zombie_mode(true);missed.tick(true,1,player,start,gap);
 gap.entities[100].dead=true;missed.tick(true,1,player,start+std::chrono::seconds(6),gap);
 assert(missed.continuity_failed&&!missed.has_work()&&gap.erased.empty()&&zombie_kill_count()==0);
 // Death disables the mode, even when F4 selection had been set.
 slow.entities[1].dead=true;
 deadline.tick(true,1,player,start+std::chrono::seconds(9),slow);
 assert(!zombie_mode_on()&&!deadline.has_work());
}
