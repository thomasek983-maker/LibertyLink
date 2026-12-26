#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// Local free-roam survival mode. No network opcodes, save writes, or world-wide AI mutation.
#include "llmp_native_net.h"
namespace llmp_native {
inline bool zombie_mode_requested=false;
inline bool zombie_mode_reset_pending=false;
inline bool zombie_mode_on(){return zombie_mode_requested;}
enum class ZombieLocalResult {Idle,Active,Won,PlayerDown,TimeUp,Stopped};
inline ZombieLocalResult zombie_local_result=ZombieLocalResult::Idle;
inline Clock::time_point zombie_local_deadline{},zombie_local_result_until{},zombie_local_rest_until{};
inline unsigned zombie_local_alive=0;
inline constexpr unsigned zombie_local_goal=18;
inline constexpr unsigned zombie_wave_quota(unsigned deaths){return deaths<4?4:deaths<10?10:18;}
inline constexpr unsigned zombie_wave_number(unsigned deaths){return deaths<4?1:deaths<10?2:3;}
inline void set_zombie_mode(bool on){
 if(on&&!zombie_mode_requested){zombie_local_result=ZombieLocalResult::Idle;zombie_local_deadline={};zombie_local_result_until={};zombie_local_rest_until={};zombie_local_alive=0;}
 zombie_mode_requested=on;
}
inline bool zombie_result_visible(Clock::time_point now){return zombie_local_result!=ZombieLocalResult::Idle&&zombie_local_result!=ZombieLocalResult::Active&&now<zombie_local_result_until;}
inline unsigned zombie_seconds_left(Clock::time_point now){
 if(zombie_local_deadline==Clock::time_point{}||now>=zombie_local_deadline)return 0;
 return unsigned(std::chrono::duration_cast<std::chrono::seconds>(zombie_local_deadline-now+std::chrono::milliseconds(999)).count());
}
inline void finish_local_zombie(ZombieLocalResult result,Clock::time_point now){
 zombie_local_result=result;zombie_local_deadline={};zombie_local_rest_until={};zombie_local_alive=0;zombie_local_result_until=now+std::chrono::seconds(5);set_zombie_mode(false);
}
// Loading/cutscene hooks must not call gameplay natives; defer teardown.
inline uint64_t zombie_suspension_revision=0;
inline void suspend_zombie_mode(){zombie_mode_requested=false;zombie_mode_reset_pending=true;++zombie_suspension_revision;}
inline unsigned zombie_kills=0;
inline unsigned zombie_kill_count(){return zombie_kills;}
struct ZombieMode {
 static constexpr size_t limit=8;
 struct Ped {uint32_t handle=0,model=0;Clock::time_point last_task{},observed{};Pose position{};};
 static constexpr auto continuity_window=std::chrono::seconds(5);
 uint64_t suspension_revision=zombie_suspension_revision;
 bool continuity_failed=false;
 std::array<Ped,limit> peds{};
 uint32_t pending=0,player=0;
 Clock::time_point request_start{},last_scan{},next_spawn{};
 unsigned spawn_index=0,confirmed_kills=0,local_rest_boundary=0;
 bool has_work()const{return pending||player||std::any_of(peds.begin(),peds.end(),[](const Ped& p){return p.handle!=0;});}
 static float distance2(Pose a,Pose b){const float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;return x*x+y*y+z*z;}
 bool suspended()const{return suspension_revision!=zombie_suspension_revision;}
 enum class Proof{Gone,Unknown,Fresh};
 template<class Ops> Proof observe(Ops& op,Ped& p,uint32_t me,Clock::time_point now)const{
   if(!p.handle||p.handle==me||p.handle==player||!op.exists(p.handle))return Proof::Gone;
   const auto model=op.model(p.handle);
   if(!model)return Proof::Unknown;
   if(model!=p.model)return Proof::Gone;
   // Numeric handles and model alone are insufficient after a skipped game
   // window, failed position getter or a discontinuous movement. Never
   // delete, task or award a death on an inconclusive observation.
   if(p.observed==Clock::time_point{}||now<p.observed||now-p.observed>continuity_window)return Proof::Unknown;
   const auto pos=op.position(p.handle);
   const float elapsed=std::chrono::duration<float>(now-p.observed).count();
   const float radius=2.f+elapsed*12.f;
   if(!valid(pos)||distance2(pos,p.position)>radius*radius)return Proof::Unknown;
   p.position=pos;p.observed=now;return Proof::Fresh;
 }
 template<class Ops> void stop(Ops& op,uint32_t me,Clock::time_point now,bool permit_cleanup=true){
   const bool cleanup=permit_cleanup&&!suspended()&&me&&(!player||player==me)&&op.exists(me);
   for(auto& p:peds){if(cleanup&&observe(op,p,me,now)==Proof::Fresh)op.erase(p.handle);p={};}
   suspension_revision=zombie_suspension_revision;
   if(pending)op.release(pending);
   pending=player=0;request_start=last_scan=next_spawn={};
 }
 // Ops are native-thread callbacks. Invalid handles and unverified spawn sites
 // never receive a gameplay task. Stop immediately when a session/mission starts.
 template<class Ops> void tick(bool allowed,uint32_t me,Pose where,Clock::time_point now,Ops& op,bool online=false,unsigned quota=0){
   if(!has_work()&&suspended())suspension_revision=zombie_suspension_revision;
   if(!online&&(zombie_mode_reset_pending||suspended())){
     zombie_mode_reset_pending=false;const bool interrupted=has_work()||zombie_mode_on();
     stop(op,me,now,!suspended());if(interrupted)finish_local_zombie(ZombieLocalResult::Stopped,now);else set_zombie_mode(false);return;
   }
   if(!online&&!zombie_mode_on()){
     const bool interrupted=has_work();stop(op,me,now);
     if(interrupted&&zombie_local_result==ZombieLocalResult::Active)finish_local_zombie(ZombieLocalResult::Stopped,now);
     return;
   }
   if(online&&(!allowed||!me||!valid(where)||!op.exists(me)||op.dead(me)||suspended())){stop(op,me,now);return;}
   if(!online){
     const bool me_exists=me&&op.exists(me);
     const bool me_dead=me_exists&&op.dead(me);
     if(!allowed||!me_exists||me_dead||!valid(where)){
       stop(op,me,now);finish_local_zombie(me_dead?ZombieLocalResult::PlayerDown:ZombieLocalResult::Stopped,now);return;
     }
   }
   if(player&&player!=me){stop(op,me,now);if(!online)finish_local_zombie(ZombieLocalResult::Stopped,now);return;}
   if(!player){
     player=me;confirmed_kills=0;spawn_index=0;next_spawn=now;continuity_failed=false;local_rest_boundary=0;
     if(!online){zombie_kills=0;zombie_local_result=ZombieLocalResult::Active;zombie_local_deadline=now+std::chrono::seconds(180);zombie_local_rest_until={};zombie_local_alive=0;}
   }
   if(!online&&now>=zombie_local_deadline){stop(op,me,now);finish_local_zombie(ZombieLocalResult::TimeUp,now);return;}
   if(last_scan==Clock::time_point{}||now-last_scan>=std::chrono::milliseconds(200)){
     last_scan=now;
     for(auto& p:peds){
       if(!p.handle)continue;
       const auto proof=observe(op,p,me,now);
       if(proof==Proof::Gone){p={};continue;}
       if(proof==Proof::Unknown){
         // Abort instead of spawning an unbounded replacement population.
         continuity_failed=true;p={};stop(op,me,now,false);
         if(!online)finish_local_zombie(ZombieLocalResult::Stopped,now);
         return;
       }
       if(op.dead(p.handle)){++confirmed_kills;if(!online)++zombie_kills;op.erase(p.handle);p={};continue;}
       if(distance2(p.position,where)>80.f*80.f){op.erase(p.handle);p={};continue;}
       if(now-p.last_task>=std::chrono::seconds(3)){op.attack(p.handle,me);p.last_task=now;}
     }
   }
   if(!online&&confirmed_kills>=zombie_local_goal){stop(op,me,now);finish_local_zombie(ZombieLocalResult::Won,now);return;}
   // Real tracked NPC death advances a wave; escaping/despawn/stream failure
   // frees a slot, never gives a kill or advances the wave.
   const auto alive=std::count_if(peds.begin(),peds.end(),[](const Ped& p){return p.handle!=0;});
   if(!online){
     zombie_local_alive=unsigned(alive);
     // Tom's inter-wave breather applied only to the existing finite 4/6/8
     // quotas. No timer restart or synthetic kill. Online preview unchanged.
     if(!alive&&(confirmed_kills==4||confirmed_kills==10)&&local_rest_boundary!=confirmed_kills){
       local_rest_boundary=confirmed_kills;zombie_local_rest_until=now+std::chrono::seconds(4);next_spawn=zombie_local_rest_until;
     }
     if(now<zombie_local_rest_until)return;
   }
   const unsigned target=online?quota:zombie_wave_quota(confirmed_kills);
   if(confirmed_kills+alive>=target)return;
   auto free=std::find_if(peds.begin(),peds.end(),[](const Ped& p){return !p.handle;});
   if(free==peds.end()||now<next_spawn)return;
   if(!pending){
     // Existing GTA IV civilian models, no custom assets or downloaded textures.
     static constexpr const char* models[]={"m_y_streetpunk_02","m_y_street_01","m_y_streetblk_02"};
     const auto candidate=model_hash(models[spawn_index++%3]);
     if(!op.available(candidate)){next_spawn=now+std::chrono::seconds(2);return;}
     pending=candidate;request_start=now;op.request(pending);
   }
   if(now-request_start>=std::chrono::seconds(5)){
     op.release(pending);pending=0;next_spawn=now+std::chrono::seconds(2);return;
   }
   if(!op.loaded(pending))return;
   const float angle=float(spawn_index%16)*.39269908f, radius=14.f+float(spawn_index%5);
   Pose candidate{where.x+std::sin(angle)*radius,where.y+std::cos(angle)*radius,where.z,0};
   Pose safe{};
   const bool spot=op.safe_position(candidate,safe)&&valid(safe)&&std::abs(safe.z-where.z)<5.f&&distance2(where,safe)>=8.f*8.f&&distance2(where,safe)<=28.f*28.f;
   const uint32_t model=pending;pending=0;
   if(spot){
     const uint32_t ped=op.spawn(model,safe);
     const bool duplicate=std::any_of(peds.begin(),peds.end(),[&](const Ped& p){return p.handle==ped;});
     if(ped&&ped!=me&&!duplicate&&op.exists(ped)&&op.model(ped)==model){
       const Pose actual=op.position(ped);
       if(valid(actual)&&distance2(actual,safe)<=4.f*4.f){*free={ped,model,now,now,actual};op.arm(ped);op.attack(ped,me);if(!online)++zombie_local_alive;}
       else{continuity_failed=true;op.release(model);stop(op,me,now,false);if(!online)finish_local_zombie(ZombieLocalResult::Stopped,now);return;}
     }
   }
   op.release(model);
   next_spawn=now+std::chrono::milliseconds(1300);
 }
};
// Exact host-native owned waves only; observers never spawn or report kills.
struct OnlineZombieWave {
 ZombieMode mode;uint32_t token=0,epoch=0;uint64_t host=0;bool aborted=false;
 // A missing state can mean packet expiry or mission transition, not that
 // the relay stopped this event. Retain one invalidated identity without
 // retaining any native handles or treating it as active work.
 uint32_t rejected_token=0,rejected_epoch=0;uint64_t rejected_host=0;
 void invalidate(){if(token){rejected_token=token;rejected_epoch=epoch;rejected_host=host;}}
 bool rejected(const ModuleState& s)const{return rejected_token&&s.zombie_token==rejected_token&&s.epoch==rejected_epoch&&s.host==rejected_host;}
 bool has_work()const{return token||mode.has_work();}
 bool owns(uint32_t ped)const{return ped&&std::any_of(mode.peds.begin(),mode.peds.end(),[&](const ZombieMode::Ped& p){return p.handle==ped;});}
 static unsigned quota(unsigned confirmed){return zombie_wave_quota(confirmed);}
 template<class Ops,class Send> void tick(const ModuleState& s,uint64_t self,bool allowed,uint32_t me,Pose where,Clock::time_point now,Ops& op,Send send){
  if(token&&mode.suspended()){aborted=true;invalidate();mode.stop(op,me,now,false);}
  bool active=s.zombie_active&&s.zombie_token&&s.host==self&&self&&s.joined&&!s.zombie_finished;
  if(!active||token!=s.zombie_token||epoch!=s.epoch||host!=self){
   // Invalidated sessions must never respawn after a transient state loss.
   invalidate();mode.stop(op,me,now);token=epoch=0;host=0;aborted=false;
   if(!active)return;
   if(rejected(s)){send(ModuleCommand::StopRace,0);return;}
   token=s.zombie_token;epoch=s.epoch;host=self;mode.confirmed_kills=0;
   // A new native controller cannot reconstruct previously scored actors.
   aborted=s.zombie_count!=0;
  }
  if(!allowed||!me||!valid(where)||!op.exists(me)||op.dead(me)||(mode.player&&mode.player!=me)||aborted){
   aborted=true;invalidate();mode.stop(op,me,now);send(ModuleCommand::StopRace,0);return;
  }
  mode.tick(true,me,where,now,op,true,quota(s.zombie_count));
  if(mode.continuity_failed){aborted=true;invalidate();send(ModuleCommand::StopRace,0);return;}
  if(mode.confirmed_kills>s.zombie_count)send(ModuleCommand::ZombieReport,uint8_t(s.zombie_count+1));
 }
};
inline OnlineZombieWave& online_zombie_wave(){static OnlineZombieWave mode;return mode;}
// Adapter callback collection constructed per game tick (deduced lambda types).
template<class Exists,class Model,class Dead,class Position,class Available,class Request,class Loaded,class Release,class Safe,class Spawn,class Arm,class Attack,class Erase>
struct ZombieOps {Exists exists;Model model;Dead dead;Position position;Available available;Request request;Loaded loaded;Release release;Safe safe_position;Spawn spawn;Arm arm;Attack attack;Erase erase;};
}
