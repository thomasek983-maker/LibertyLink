#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// Local free-roam survival mode. No network opcodes, save writes, or world-wide AI mutation.
#include "llmp_native_net.h"
namespace llmp_native {
inline bool zombie_mode_requested=false;
inline bool zombie_mode_reset_pending=false;
inline bool zombie_mode_on(){return zombie_mode_requested;}
inline void set_zombie_mode(bool on){zombie_mode_requested=on;}
// Loading/cutscene hooks must not call gameplay natives; defer teardown.
inline void suspend_zombie_mode(){zombie_mode_requested=false;zombie_mode_reset_pending=true;}
inline unsigned zombie_kills=0;
inline unsigned zombie_kill_count(){return zombie_kills;}
struct LocalZombieProgress {
 unsigned wave=1,defeated=0,target=4,alive=0,rest_seconds=0;
};
inline LocalZombieProgress zombie_progress{};
inline const LocalZombieProgress& local_zombie_progress(){return zombie_progress;}
struct ZombieMode {
 static constexpr size_t limit=8;
 struct Ped {uint32_t handle=0,model=0;Clock::time_point last_task{};};
 std::array<Ped,limit> peds{};
 uint32_t pending=0,player=0;
 Clock::time_point request_start{},last_scan{},next_spawn{};
 unsigned spawn_index=0,confirmed_kills=0;
 unsigned local_wave=1,local_wave_start=0,local_wave_target=4;
 Clock::time_point wave_resume{};
 unsigned alive()const{return unsigned(std::count_if(peds.begin(),peds.end(),[](const Ped& p){return p.handle!=0;}));}
 void publish_local(Clock::time_point now){
  const auto left=wave_resume>now?std::chrono::duration_cast<std::chrono::seconds>(wave_resume-now+std::chrono::milliseconds(999)).count():0;
  zombie_progress={local_wave,confirmed_kills-local_wave_start,local_wave_target,alive(),unsigned(left)};
 }
 bool has_work()const{return pending||player||std::any_of(peds.begin(),peds.end(),[](const Ped& p){return p.handle!=0;});}
 static float distance2(Pose a,Pose b){const float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z;return x*x+y*y+z*z;}
 template<class Ops> bool owns(Ops& op,const Ped& p,uint32_t me)const{
   return p.handle&&p.handle!=me&&p.handle!=player&&op.exists(p.handle)&&op.model(p.handle)==p.model;
 }
 template<class Ops> void stop(Ops& op,uint32_t me){
   for(auto& p:peds){if(owns(op,p,me))op.erase(p.handle);p={};}
   if(pending)op.release(pending);
   pending=player=0;request_start=last_scan=next_spawn=wave_resume={};
 }
 // Ops are native-thread callbacks. Invalid handles and unverified spawn sites
 // never receive a gameplay task. Stop immediately when a session/mission starts.
 template<class Ops> void tick(bool allowed,uint32_t me,Pose where,Clock::time_point now,Ops& op,bool online=false,unsigned quota=0){
   if(!online&&zombie_mode_reset_pending){zombie_mode_reset_pending=false;stop(op,me);if(!online)set_zombie_mode(false);return;}
   if((!online&&!zombie_mode_on())||!allowed||!me||!valid(where)||!op.exists(me)||op.dead(me)){
     stop(op,me);if(!online)set_zombie_mode(false);return;
   }
   if(player&&player!=me){stop(op,me);if(!online)set_zombie_mode(false);return;}
   if(!player){player=me;confirmed_kills=0;if(!online){zombie_kills=0;local_wave=1;local_wave_start=0;local_wave_target=4;wave_resume={};zombie_progress={};}spawn_index=0;next_spawn=now;}
   if(last_scan==Clock::time_point{}||now-last_scan>=std::chrono::milliseconds(200)){
     last_scan=now;
     for(auto& p:peds){
       if(!p.handle)continue;
       if(!owns(op,p,me)){p={};continue;}
       if(op.dead(p.handle)){++confirmed_kills;if(!online)++zombie_kills;op.erase(p.handle);p={};continue;}
       const auto pos=op.position(p.handle);
       if(!valid(pos)||distance2(pos,where)>80.f*80.f){op.erase(p.handle);p={};continue;}
       if(now-p.last_task>=std::chrono::seconds(3)){op.attack(p.handle,me);p.last_task=now;}
     }
   }
   if(online){if(confirmed_kills+alive()>=quota)return;}
   else {
     // A real local wave must finish before the next starts. Count only
     // deaths of validated owned NPCs; expired/unavailable NPCs never score.
     if(confirmed_kills-local_wave_start>=local_wave_target&&alive()==0){
       if(local_wave<10000)++local_wave;
       local_wave_start=confirmed_kills;local_wave_target=std::min(8u,2u+2u*local_wave);
       wave_resume=now+std::chrono::seconds(4);next_spawn=wave_resume;
     }
     publish_local(now);
     if(now<wave_resume||confirmed_kills-local_wave_start+alive()>=local_wave_target)return;
   }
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
   Pose safe{};bool spot=false;
   // Try alternate ground points in local mode rather than trapping the
   // whole wave on one invalid sidewalk. Keep the online preview's cadence.
   for(unsigned attempt=0;attempt<(online?1u:4u);++attempt){
     const float angle=float((spawn_index+attempt*5)%16)*.39269908f;
     const float radius=(online?14.f:17.f)+float((spawn_index+attempt)%5);
     Pose candidate{where.x+std::sin(angle)*radius,where.y+std::cos(angle)*radius,where.z,0};
     if(!op.safe_position(candidate,safe)||!valid(safe)||std::abs(safe.z-where.z)>=5.f||distance2(where,safe)<8.f*8.f||distance2(where,safe)>28.f*28.f)continue;
     if(!online&&std::any_of(peds.begin(),peds.end(),[&](const Ped& p){return owns(op,p,me)&&distance2(op.position(p.handle),safe)<3.f*3.f;}))continue;
     spot=true;break;
   }
   const uint32_t model=pending;pending=0;
   if(spot){
     const uint32_t ped=op.spawn(model,safe);
     const bool duplicate=std::any_of(peds.begin(),peds.end(),[&](const Ped& p){return p.handle==ped;});
     if(ped&&ped!=me&&!duplicate&&op.exists(ped)&&op.model(ped)==model){
       *free={ped,model,now};op.arm(ped);op.attack(ped,me);
     }
   }
   op.release(model);
   next_spawn=now+std::chrono::milliseconds(online?1300:std::max(700,1450-int(local_wave)*150));
   if(!online)publish_local(now);
 }
};
// Exact host-native owned waves only; observers never spawn or report kills.
struct OnlineZombieWave {
 ZombieMode mode;uint32_t token=0,epoch=0;uint64_t host=0;bool aborted=false;
 bool has_work()const{return (token&&!aborted)||mode.has_work();}
 bool owns(uint32_t ped)const{return ped&&std::any_of(mode.peds.begin(),mode.peds.end(),[&](const ZombieMode::Ped& p){return p.handle==ped;});}
 static unsigned quota(unsigned confirmed){return confirmed<4?4:confirmed<10?10:18;}
 template<class Ops,class Send> void tick(const ModuleState& s,uint64_t self,bool allowed,uint32_t me,Pose where,Clock::time_point now,Ops& op,Send send){
  const bool active=s.zombie_active&&s.zombie_token&&s.host==self&&self&&s.joined&&!s.zombie_finished;
  // An empty snapshot can mean packet loss, not acknowledgement of Stop.
  // Release native work immediately, but remember the retired round.
  if(!active){
   mode.stop(op,me);
   if(token)aborted=true;
   return;
  }
  if(token!=s.zombie_token||host!=self||epoch!=s.epoch){
   mode.stop(op,me);
   token=s.zombie_token;host=self;epoch=s.epoch;mode.confirmed_kills=0;
   // A fresh local controller cannot reconstruct an already scored wave.
   aborted=s.zombie_count!=0;
  }
  if(aborted||!allowed||!me||!valid(where)||!op.exists(me)||op.dead(me)||(mode.player&&mode.player!=me)){
   aborted=true;mode.stop(op,me);send(ModuleCommand::StopRace,0);return;
  }
  mode.tick(true,me,where,now,op,true,quota(s.zombie_count));
  if(mode.confirmed_kills>s.zombie_count)send(ModuleCommand::ZombieReport,uint8_t(s.zombie_count+1));
 }
};
inline OnlineZombieWave& online_zombie_wave(){static OnlineZombieWave mode;return mode;}
// Adapter callback collection constructed per game tick (deduced lambda types).
template<class Exists,class Model,class Dead,class Position,class Available,class Request,class Loaded,class Release,class Safe,class Spawn,class Arm,class Attack,class Erase>
struct ZombieOps {Exists exists;Model model;Dead dead;Position position;Available available;Request request;Loaded loaded;Release release;Safe safe_position;Spawn spawn;Arm arm;Attack attack;Erase erase;};
}
