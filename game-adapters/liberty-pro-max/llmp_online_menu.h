#pragma once
// SPDX-License-Identifier: GPL-3.0-only
// Separate F3 online-mode controller. No native calls or save mutations.
#include "llmp_native_net.h"
namespace llmp_native {
enum class OnlineMiniAction:uint8_t {GToggle,PartyToggle,TrialToggle,CopsToggle,Police,Runner,LeaveRole,StartCops,VIPToggle,VIPDriver,Escort,StartVIP,ZombieToggle,StartZombie,ObserveZombie,JobToggle,JobPoint,JobClear,StartJob,AcceptJob,CompleteJob,AbortJob,CargoToggle,StartCargo,StartVerifiedTaxi,StartHumanTaxi,JoinHumanTaxi,Join,AddPoint,ClearCourse,Laps,Start,StartTrial,Stop,Close};
enum class OnlineMiniResult:uint8_t {RequestSent,CourseChanged,Closed,Unavailable,HostOnly,NeedTwoPoints,NeedParty,NeedTrial,NeedTeams,NeedConvoy,NeedJobRoute,NeedTaxi,NeedCargo,NeedSafePosition,TooClose,Full,Busy,Retry,NoEvent,AlreadyJoined};
// Configure replaces the complete enabled mask, not a single option. Keep
// unresolved writes across menu close/loading and never rebase them onto a
// stale snapshot. A matching newer observed mask is state confirmation, not
// an acknowledgement of a specific UDP datagram.
enum class OnlineConfigStatus:uint8_t {Idle,Pending,Confirmed,Unconfirmed};
class OnlineConfigWrite{
 uint64_t self_=0,host_=0;uint32_t epoch_=0,revision_=0;
 uint16_t original_=0,expected_=0,option_=0;
 Clock::time_point sent_{};bool confirmed_=false;
 bool same(const ModuleState& s,uint64_t self)const{return self_&&self==self_&&s.host==host_&&s.epoch==epoch_;}
 public:
 void begin(const ModuleState& s,uint64_t self,uint16_t mask,uint16_t option,Clock::time_point now){
  self_=self;host_=s.host;epoch_=s.epoch;revision_=s.revision;original_=s.enabled;expected_=mask;option_=option;sent_=now;confirmed_=false;
 }
 bool observe(const ModuleState& s,uint64_t self){
  if(!self_)return false;
  if((self&&self!=self_)||(s.host&&(s.host!=host_||s.epoch!=epoch_))){*this={};return false;}
  if(!confirmed_&&same(s,self)&&s.seen>=sent_&&int32_t(s.revision-revision_)>0&&s.enabled==expected_){confirmed_=true;return true;}
  return false;
 }
 OnlineConfigStatus status(Clock::time_point now)const{
  if(!self_)return OnlineConfigStatus::Idle;
  if(confirmed_)return OnlineConfigStatus::Confirmed;
  return now<sent_||now-sent_>=std::chrono::seconds(2)?OnlineConfigStatus::Unconfirmed:OnlineConfigStatus::Pending;
 }
 bool locked(Clock::time_point now)const{auto s=status(now);return s==OnlineConfigStatus::Pending||s==OnlineConfigStatus::Unconfirmed;}
 bool retry_allowed(const ModuleState& s,uint64_t self,uint16_t option,Clock::time_point now)const{
  // Deliberate retry of the SAME full-mask write only; a different server
  // mask, event, or authority requires observation/reconnect, never rebase.
  return now>=sent_&&status(now)==OnlineConfigStatus::Unconfirmed&&same(s,self)&&option&&option==option_&&
    s.seen>=sent_&&now>=s.seen&&now-s.seen<std::chrono::seconds(2)&&!s.race_active&&s.enabled==original_&&
    int32_t(s.revision-revision_)>=0&&(expected_&~s.supported)==0&&(option_&~s.supported)==0;
 }
 uint16_t expected()const{return expected_;}
};
struct OnlineMiniController{
 uint64_t host=0;uint32_t epoch=0;std::vector<ModulePoint> course;uint8_t laps=1;
 void sync(const ModuleState& s,bool local_free_roam){
  if(!local_free_roam||!s.host||host!=s.host||epoch!=s.epoch){course.clear();laps=1;host=s.host;epoch=s.epoch;}
 }
 // Parameters are the actual relay-accepted snapshot and local safe exterior
 // position, not arbitrary remote script handles. Sender is injectable to test
 // that UI gestures cannot send unauthorized commands.
 template<class Send> OnlineMiniResult act(OnlineMiniAction action,const ModuleState& s,uint64_t self,bool local_free_roam,bool position_valid,ModulePoint pos,Send send){
  sync(s,local_free_roam);
  if(action==OnlineMiniAction::Close)return OnlineMiniResult::Closed;
  if(!local_free_roam||!s.supported||!s.host||!self)return OnlineMiniResult::Unavailable;
  if(action==OnlineMiniAction::Join){
   if(s.race_active)return OnlineMiniResult::Busy;
   if(!(s.enabled&module_party))return OnlineMiniResult::NeedParty;
   if(s.joined)return OnlineMiniResult::AlreadyJoined;
   return send(ModuleCommand::JoinParty,0,0,{})?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
  }
  if(action==OnlineMiniAction::Police||action==OnlineMiniAction::Runner||action==OnlineMiniAction::LeaveRole||action==OnlineMiniAction::VIPDriver||action==OnlineMiniAction::Escort){
 if(s.race_active)return OnlineMiniResult::Busy;
 const bool vip=action==OnlineMiniAction::VIPDriver||action==OnlineMiniAction::Escort;
 if(action==OnlineMiniAction::VIPDriver&&s.host!=self)return OnlineMiniResult::HostOnly;
 if(action==OnlineMiniAction::Escort&&s.host==self)return OnlineMiniResult::NeedConvoy;
 if(action==OnlineMiniAction::LeaveRole?!(s.enabled&(module_cops|module_vip)):!(s.enabled&(vip?module_vip:module_cops)))return OnlineMiniResult::Unavailable;
 auto cmd=action==OnlineMiniAction::VIPDriver?ModuleCommand::RoleVIP:action==OnlineMiniAction::Escort?ModuleCommand::RoleEscort:action==OnlineMiniAction::Police?ModuleCommand::RolePolice:action==OnlineMiniAction::Runner?ModuleCommand::RoleRunner:ModuleCommand::RoleLeave;
 return send(cmd,0,0,{})?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
 }
 if(action==OnlineMiniAction::ObserveZombie){if(!s.zombie_active||s.host==self)return OnlineMiniResult::Unavailable;return send(ModuleCommand::ObserveZombie,0,0,{})?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;}
 if(action==OnlineMiniAction::JoinHumanTaxi){
   if(!s.job_active||s.job_kind!=4||s.job_state!=2||s.count!=1||s.standings[0].id==self||!(s.supported&module_human_taxi_proof))return OnlineMiniResult::Unavailable;
   return send(ModuleCommand::JoinHumanTaxi,0,0,{})?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
 }
 if(action==OnlineMiniAction::AcceptJob||action==OnlineMiniAction::CompleteJob||action==OnlineMiniAction::AbortJob){
   if(!s.job_active)return OnlineMiniResult::Unavailable;
   if(action==OnlineMiniAction::AcceptJob&&s.job_state!=1)return OnlineMiniResult::Busy;
   if(action==OnlineMiniAction::CompleteJob&&(!s.joined||s.job_state!=4))return OnlineMiniResult::Unavailable;
   if(action==OnlineMiniAction::AbortJob&&(!s.joined||s.job_state<2||s.job_state>4))return OnlineMiniResult::Unavailable;
   if(action!=OnlineMiniAction::AbortJob&&(s.job_kind==3||s.job_kind==4)&&!(s.supported&module_taxi_proof))return OnlineMiniResult::Unavailable;
   if(action!=OnlineMiniAction::AbortJob&&s.job_kind==4&&(!(s.supported&module_human_taxi_proof)||(action==OnlineMiniAction::CompleteJob&&human_taxi_scope(s,self).role!=1)))return OnlineMiniResult::Unavailable;
   if(action!=OnlineMiniAction::AbortJob&&!position_valid)return s.job_kind==2?OnlineMiniResult::NeedCargo:OnlineMiniResult::NeedTaxi;
   auto cmd=action==OnlineMiniAction::AcceptJob?ModuleCommand::AcceptJob:action==OnlineMiniAction::CompleteJob?ModuleCommand::CompleteJob:ModuleCommand::AbortJob;
   return send(cmd,0,0,{})?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
  }
  if(s.host!=self)return OnlineMiniResult::HostOnly;
  if(action==OnlineMiniAction::Stop){
   if(!s.race_active)return OnlineMiniResult::NoEvent;
   return send(ModuleCommand::StopRace,0,0,{})?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
  }
  if(s.race_active)return OnlineMiniResult::Busy;
  switch(action){
  case OnlineMiniAction::GToggle:
   if(!(s.supported&module_gps))return OnlineMiniResult::Unavailable;
   return send(ModuleCommand::Configure,s.enabled^module_gps,0,{})?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
  case OnlineMiniAction::PartyToggle:
   if((s.supported&(module_party|module_race))!=(module_party|module_race))return OnlineMiniResult::Unavailable;
   return send(ModuleCommand::Configure,uint16_t((s.enabled&(module_party|module_race))==(module_party|module_race)?s.enabled&~(module_party|module_race):s.enabled|(module_party|module_race)),0,{})?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
  case OnlineMiniAction::TrialToggle:
   if(!(s.supported&module_trial))return OnlineMiniResult::Unavailable;
   return send(ModuleCommand::Configure,s.enabled^module_trial,0,{})?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
  case OnlineMiniAction::CopsToggle:
   if(!(s.supported&module_cops))return OnlineMiniResult::Unavailable;
   return send(ModuleCommand::Configure,s.enabled^module_cops,0,{})?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
  case OnlineMiniAction::StartCops:{
   if(!(s.enabled&module_cops)||!s.role||s.role>2)return OnlineMiniResult::NeedTeams;
   bool police=false,runner=false;for(size_t i=0;i<s.count&&i<s.standings.size();++i){police|=s.standings[i].role==1;runner|=s.standings[i].role==2;}
   if(!police||!runner)return OnlineMiniResult::NeedTeams;
   return send(ModuleCommand::StartCops,0,0,{})?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
  }
  case OnlineMiniAction::VIPToggle:
   if(!(s.supported&module_vip))return OnlineMiniResult::Unavailable;
   return send(ModuleCommand::Configure,s.enabled^module_vip,0,{})?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
  case OnlineMiniAction::StartVIP:{
   if(!(s.enabled&module_vip)||s.role!=3)return OnlineMiniResult::NeedConvoy;
   bool escort=false;for(size_t i=0;i<s.count&&i<s.standings.size();++i)escort|=s.standings[i].role==4;
   if(!escort)return OnlineMiniResult::NeedConvoy;
   if(course.size()<2)return OnlineMiniResult::NeedTwoPoints;
   if(!position_valid||!valid_module_point(pos))return OnlineMiniResult::NeedSafePosition;
   return send(ModuleCommand::StartVIP,0,1,course)?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
  }
  case OnlineMiniAction::ZombieToggle:
   if(!(s.supported&module_zombie))return OnlineMiniResult::Unavailable;
   return send(ModuleCommand::Configure,s.enabled^module_zombie,0,{})?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
  case OnlineMiniAction::StartZombie:
   if(!(s.enabled&module_zombie))return OnlineMiniResult::Unavailable;
   return send(ModuleCommand::StartZombie,0,0,{})?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
  case OnlineMiniAction::JobToggle:
   if(!(s.supported&module_jobs))return OnlineMiniResult::Unavailable;
   return send(ModuleCommand::Configure,uint16_t(s.enabled&module_jobs?s.enabled&~(module_jobs|module_cargo):s.enabled|module_jobs),0,{})?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
  case OnlineMiniAction::CargoToggle:
   if(!(s.supported&module_cargo)||!(s.enabled&module_jobs))return OnlineMiniResult::Unavailable;
   return send(ModuleCommand::Configure,s.enabled^module_cargo,0,{})?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
  case OnlineMiniAction::StartCargo:
   if((s.enabled&(module_jobs|module_cargo))!=(module_jobs|module_cargo))return OnlineMiniResult::Unavailable;
   if(s.job_draft!=2)return OnlineMiniResult::NeedJobRoute;
   return send(ModuleCommand::StartCargo,0,0,{})?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
  case OnlineMiniAction::JobPoint:
   if(!(s.enabled&module_jobs))return OnlineMiniResult::Unavailable;
   if(!position_valid||!valid_module_point(pos))return OnlineMiniResult::NeedSafePosition;
   if(s.job_draft>=2)return OnlineMiniResult::Full;
   return send(ModuleCommand::JobPoint,0,0,{})?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
  case OnlineMiniAction::JobClear:
   if(!(s.enabled&module_jobs))return OnlineMiniResult::Unavailable;
   return send(ModuleCommand::JobClear,0,0,{})?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
  case OnlineMiniAction::StartHumanTaxi:
   if(!(s.enabled&module_jobs)||(s.supported&(module_taxi_proof|module_human_taxi_proof))!=(module_taxi_proof|module_human_taxi_proof))return OnlineMiniResult::Unavailable;
   if(s.job_draft!=2)return OnlineMiniResult::NeedJobRoute;
   return send(ModuleCommand::StartHumanTaxi,0,0,{})?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
  case OnlineMiniAction::StartVerifiedTaxi:
   if(!(s.enabled&module_jobs)||!(s.supported&module_taxi_proof))return OnlineMiniResult::Unavailable;
   if(s.job_draft!=2)return OnlineMiniResult::NeedJobRoute;
   return send(ModuleCommand::StartVerifiedTaxi,0,0,{})?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
  case OnlineMiniAction::StartJob:
   if(!(s.enabled&module_jobs))return OnlineMiniResult::Unavailable;
   if(s.job_draft!=2)return OnlineMiniResult::NeedJobRoute;
   return send(ModuleCommand::StartJob,0,0,{})?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
  case OnlineMiniAction::AddPoint:
   if(!position_valid||!valid_module_point(pos))return OnlineMiniResult::NeedSafePosition;
   if(course.size()>=8)return OnlineMiniResult::Full;
   for(auto p:course)if(std::hypot(std::hypot(p.x-pos.x,p.y-pos.y),p.z-pos.z)<36.f)return OnlineMiniResult::TooClose;
   course.push_back(pos);return OnlineMiniResult::CourseChanged;
  case OnlineMiniAction::ClearCourse:course.clear();return OnlineMiniResult::CourseChanged;
  case OnlineMiniAction::Laps:laps=uint8_t(laps%3+1);return OnlineMiniResult::CourseChanged;
  case OnlineMiniAction::Start:
   if(course.size()<2)return OnlineMiniResult::NeedTwoPoints;
   if(!s.joined||s.count<2||(s.enabled&(module_party|module_race))!=(module_party|module_race))return OnlineMiniResult::NeedParty;
   return send(ModuleCommand::StartRace,0,laps,course)?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
  case OnlineMiniAction::StartTrial:
   if(!(s.supported&module_trial))return OnlineMiniResult::Unavailable;
   if(!(s.enabled&module_trial))return OnlineMiniResult::NeedTrial;
   if(course.size()<2)return OnlineMiniResult::NeedTwoPoints;
   if(!position_valid||!valid_module_point(pos))return OnlineMiniResult::NeedSafePosition;
   return send(ModuleCommand::StartTrial,0,laps,course)?OnlineMiniResult::RequestSent:OnlineMiniResult::Retry;
  default:return OnlineMiniResult::Unavailable;
  }
 }
};
inline std::string online_mini_status(OnlineMiniResult result,bool cs){
 switch(result){
 case OnlineMiniResult::RequestSent:return cs?"Pozadavek odeslan (nepotvrzeno)":"Request sent (not confirmed)";
 case OnlineMiniResult::CourseChanged:return cs?"Trasa upravena":"Course updated";
 case OnlineMiniResult::Closed:return {};
 case OnlineMiniResult::Unavailable:return cs?"Neni dostupne v teto relaci":"Unavailable in this session";
 case OnlineMiniResult::HostOnly:return cs?"Pouze hostitel":"Host only";
 case OnlineMiniResult::NeedTwoPoints:return cs?"Pridej nejmene 2 checkpointy":"Add at least 2 checkpoints";
 case OnlineMiniResult::NeedParty:return cs?"Nejdrive pripojte alespon 2 hrace":"Join at least 2 players first";
 case OnlineMiniResult::NeedTrial:return cs?"Nejdrive zapni casovku":"Enable Time Trial first";
 case OnlineMiniResult::NeedTeams:return cs?"Zvolte policistu a lupice":"Select police and runner roles";
 case OnlineMiniResult::NeedConvoy:return cs?"Hostitel VIP; nejmene jeden doprovod":"Host VIP and at least one escort";
 case OnlineMiniResult::NeedJobRoute:return cs?"Hostitel musi zaznamenat 2 body":"Host must capture 2 route points";
 case OnlineMiniResult::NeedTaxi:return cs?"Je nutne ridit skutecne taxi":"Drive an actual taxi";
 case OnlineMiniResult::NeedCargo:return cs?"Je nutne ridit overeny nakladni vuz":"Drive a supported cargo vehicle";
 case OnlineMiniResult::NeedSafePosition:return cs?"Vyber bezpecne venkovni misto":"Choose a safe outdoor position";
 case OnlineMiniResult::TooClose:return cs?"Checkpointy min. 36 m od sebe":"Separate checkpoints by 36 m";
 case OnlineMiniResult::Full:return cs?"Maximalne 8 checkpointu":"Maximum 8 checkpoints";
 case OnlineMiniResult::Busy:return cs?"Minihra probiha":"Event in progress";
 case OnlineMiniResult::Retry:return cs?"Zkus znovu za okamzik":"Try again shortly";
 case OnlineMiniResult::NoEvent:return cs?"Minihra neprobiha":"No event active";
 case OnlineMiniResult::AlreadyJoined:return cs?"Jiz pripojeno":"Already joined";
 }return {};
}
}
