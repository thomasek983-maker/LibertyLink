// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Turns complete engine pool cuts into LLW2 host observations. Shared by both
// adapters; they supply only memory/native readers. Reads the host's world and
// never creates, moves or deletes a game entity.
#include "llmp_native_net.h"
#include "llmp_entity_pool.h"
#include <cmath>
#include <unordered_map>
namespace llmp_native {
// Explicit developer opt-in, in addition to the per-category ambient flags.
inline bool host_world_cut_enabled(){const char* v=std::getenv("LLMP_SYNC_HOST_WORLD");return v&&std::strcmp(v,"1")==0;}
// Excluded: positively read, and outside the LLW2 contract (player, replica,
// mission, dead, seated, unsupported). Unreadable: unknown, so no cut at all.
enum class HostRead:uint8_t {Excluded,Eligible,Unreadable};
enum class HostCut:uint8_t {Idle,Sent,PoolRefused,EntityUnreadable,PoolChanged,NotSent};
struct HostWorldStats {
 HostCut last=HostCut::Idle;PoolFailure pool=PoolFailure::None;uint8_t kind=0;
 uint32_t live_peds=0,live_cars=0,peds=0,cars=0;
 // Why a published entity is no longer in the cut. Leaving the region or the
 // contract is not destruction: its handle is still live in the pool.
 uint64_t destroyed=0,withdrawn=0,renewed=0;float radius=0;
};
class HostWorldPublisher {
 struct Track {uint64_t id=0;uint32_t model=0;uint16_t flags=0;bool kept=false;};
 std::unordered_map<uint64_t,Track> tracks_;
 uint64_t own_=0,incarnation_=0;uint32_t epoch_=0;bool committed_=false;
 Clock::time_point attempt_{},complete_{};float radius_=max_radius;HostWorldStats stats_{};
 static uint64_t key(uint8_t kind,uint32_t handle){return uint64_t(kind)<<32|handle;}
 HostCut finish(HostCut value){stats_.last=value;stats_.radius=radius_;return value;}
public:
 static constexpr float max_radius=110.f,exit_margin=15.f,radius_step=5.f;
 const HostWorldStats& stats()const{return stats_;}
 bool due(Clock::time_point now)const{return attempt_==Clock::time_point{}||now<attempt_||now-attempt_>=std::chrono::milliseconds(200);}
 // IDs from a lost/ceded/expired authority are terminal at the relay.
 void reset(){tracks_.clear();committed_=false;complete_={};own_=incarnation_=0;epoch_=0;}
 // read_entity(kind,handle,record)->HostRead fills model, flags and pose;
 // identity fields are set here. unchanged(kind,cut)->bool runs last.
 template<class ReadEntity,class Unchanged>
 HostCut publish(Client& client,Pose centre,uint16_t scope,const EntityPoolCut& peds,const EntityPoolCut& cars,Clock::time_point now,ReadEntity read_entity,Unchanged unchanged){
  const auto story=client.story(now);const auto status=client.host_world_status(now);const auto own=client.identity();
  if(!client.connected(now)||!own||story.id!=own||story.active||!story.epoch||!scope||(scope&~host_world_all)||!valid(centre)){reset();return finish(HostCut::Idle);}
  // A late or lost status poll is not a change of authority. Keep the IDs;
  // send_host_world refuses to upload until the relay answers again.
  if(!status.incarnation)return finish(HostCut::NotSent);
  if(own_!=own||incarnation_!=status.incarnation||epoch_!=story.epoch){reset();own_=own;incarnation_=status.incarnation;epoch_=story.epoch;}
  // The relay retired this observation (lost uploads, stall, rejected cuts).
  // Old network IDs can never return, so continue with fresh ones.
  if(status.observation)committed_=true;
  else if(committed_){tracks_.clear();committed_=false;++stats_.renewed;}
  if(!due(now))return stats_.last;
  attempt_=now;
  // A handle's generation has 7 bits. Consecutive complete cuts cannot miss a
  // full wrap of one slot; after a long gap that is no longer evident.
  if(complete_!=Clock::time_point{}&&(now<complete_||now-complete_>std::chrono::seconds(10))){tracks_.clear();complete_={};}
  struct Candidate {float distance;uint8_t kind;uint32_t handle;WorldEntity record;};
  std::vector<Candidate> eligible;
  const struct {uint16_t flag;uint8_t kind;const EntityPoolCut& cut;} kinds[]={{host_world_peds,WorldPed,peds},{host_world_vehicles,WorldVehicle,cars}};
  for(const auto& k:kinds){
   if(!(scope&k.flag))continue;
   stats_.pool=k.cut.failure;stats_.kind=k.kind;
   if(!k.cut.complete())return finish(HostCut::PoolRefused);
   (k.kind==WorldPed?stats_.live_peds:stats_.live_cars)=uint32_t(k.cut.handles.size());
   for(uint32_t handle:k.cut.handles){
    WorldEntity e{};const auto verdict=read_entity(k.kind,handle,e);
    if(verdict==HostRead::Excluded)continue;
    e.id=e.owner=1;e.kind=k.kind;e.op=WorldSpawn;
    if(verdict==HostRead::Unreadable||!valid_world(e)||(k.kind==WorldPed&&e.flags!=world_host_visual_ped))return finish(HostCut::EntityUnreadable);
    const float x=e.x-centre.x,y=e.y-centre.y,z=e.z-centre.z;
    eligible.push_back({std::sqrt(x*x+y*y+z*z),k.kind,handle,e});
   }
  }
  for(const auto& k:kinds)if((scope&k.flag)&&!unchanged(k.kind,k.cut))return finish(HostCut::PoolChanged);
  std::sort(eligible.begin(),eligible.end(),[](const Candidate& a,const Candidate& b){return a.distance!=b.distance?a.distance<b.distance:a.kind!=b.kind?a.kind<b.kind:a.handle<b.handle;});
  // Region: everything eligible within radius_, plus already published
  // entities inside the exit margin. Too many shrinks the region; it never
  // silently drops members of the claimed one.
  const auto wanted=[&](const Candidate& c,bool margin){return c.distance<=radius_||(margin&&c.distance<=radius_+exit_margin&&tracks_.count(key(c.kind,c.handle)));};
  size_t count=size_t(std::count_if(eligible.begin(),eligible.end(),[&](const auto& c){return wanted(c,true);}));
  bool margin=true;
  if(count>host_world_max){
   margin=false;radius_=std::nextafter(eligible[host_world_max*3/4].distance,0.f);
   count=size_t(std::count_if(eligible.begin(),eligible.end(),[&](const auto& c){return wanted(c,false);}));
  }
  std::vector<WorldEntity> records;records.reserve(count);
  for(auto& item:tracks_)item.second.kept=false;
  stats_.peds=stats_.cars=0;
  std::vector<const Candidate*> chosen;for(const auto& c:eligible)if(wanted(c,margin))chosen.push_back(&c);
  for(const auto* c:chosen){
   auto& track=tracks_[key(c->kind,c->handle)];
   // The relay binds an ID to one model and visual class.
   if(!track.id||track.model!=c->record.model||track.flags!=c->record.flags)track={client.reserve_entity_id(),c->record.model,c->record.flags};
   track.kept=true;auto e=c->record;e.id=track.id;e.owner=own;records.push_back(e);++(c->kind==WorldPed?stats_.peds:stats_.cars);
  }
  for(auto it=tracks_.begin();it!=tracks_.end();){
   if(it->second.kept){++it;continue;}
   const bool ped=(it->first>>32)==WorldPed;const auto& cut=ped?peds:cars;
   ++(cut.complete()&&!cut.contains(uint32_t(it->first))?stats_.destroyed:stats_.withdrawn);it=tracks_.erase(it);
  }
  complete_=now;
  if(count<host_world_max/2)radius_=std::min(max_radius,radius_+radius_step);
  return finish(client.send_host_world(scope,records,now)?HostCut::Sent:HostCut::NotSent);
 }
};
inline const char* host_cut_name(HostCut c){
 switch(c){case HostCut::Idle:return "idle";case HostCut::Sent:return "sent";case HostCut::PoolRefused:return "pool refused";
 case HostCut::EntityUnreadable:return "entity unreadable";case HostCut::PoolChanged:return "pool changed";case HostCut::NotSent:return "not sent";}return "unknown";
}
}
