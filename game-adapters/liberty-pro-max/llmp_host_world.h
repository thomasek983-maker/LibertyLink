// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Turns complete engine pool cuts into LLW2 host observations. Shared by both
// adapters; they supply only memory/native readers. Reads the host's world and
// never creates, moves or deletes a game entity.
#include "llmp_native_net.h"
#include "llmp_entity_pool.h"
#include "llmp_traffic_passengers.h"
#include <algorithm>
#include <cmath>
#include <optional>
#include <unordered_map>
namespace llmp_native {
// Explicit developer opt-in, in addition to the per-category ambient flags.
inline bool host_world_cut_enabled(){const char* v=std::getenv("LLMP_SYNC_HOST_WORLD");return v&&std::strcmp(v,"1")==0;}
// Excluded: positively read, and outside the LLW2 contract (player, replica,
// mission, dead, seated, unsupported). Unreadable: unknown, so no cut at all.
// Exact allocation witness for the already validated native create call.
// A merged adapter with memory_cut uses the cheap local-player-witnessed
// read-only slot cut; older source uses its existing complete native reader.
template<class Pool,class Read,class Exists> EntityPoolCut driver_birth_cut(Pool& pool,Read read,Exists exists,uint32_t local){
 if(!local||!exists(local))return {};
 if constexpr(requires{pool.memory_cut(read,local);})return pool.memory_cut(read,local);
 else return pool.enumerate(read,exists,{local});
}
inline bool driver_birth_matches(const EntityPoolCut& before,const EntityPoolCut& after,uint32_t h){return h&&h!=0xffffffffu&&before.complete()&&after.complete()&&before.pool==after.pool&&before.objects==after.objects&&before.flags==after.flags&&before.count==after.count&&before.entry==after.entry&&!before.contains(h)&&after.contains(h);}
// Reuse a complete immutable pool cut within this frame while the engine's
// exact layout/slot bytes are unchanged. A change re-enumerates; a failed
// read is not retried blindly. Callers still recheck after native reads.
class HostPeerFrameCut {
 EntityPoolCut cut_{};bool loaded_=false;
public:
 template<class Load,class Same> const EntityPoolCut& get(Load load,Same same){
  if(!loaded_||(cut_.complete()&&!same(cut_))){cut_=load();loaded_=true;}return cut_;
 }
};
// A coverage-only witness for an actual remote avatar allocation. This is
// deliberately not authority for any game mutation. Unknown/expired identity
// can never be re-earned just by reading a matching raw handle again.
class HostPeerBirth {
 uint64_t peer_=0;uint32_t handle_=0,model_=0,generation_=0;EntityPoolLayout pool_{};Clock::time_point at_{};
 static constexpr auto continuity=std::chrono::milliseconds(250);
public:
 void clear(){*this={};}
 bool held()const{return peer_!=0;}
 bool birth(uint64_t peer,uint32_t h,uint32_t model,uint32_t generation,const EntityPoolCut& before,const EntityPoolCut& after,Pose actual,Pose expected,Clock::time_point now){
  clear();if(!peer||!model||!after.pool||!driver_birth_matches(before,after,h)||!AmbientOverlap::within(actual,expected,6.f))return false;
  peer_=peer;handle_=h;model_=model;generation_=generation;pool_=EntityPoolReader::identity(after);at_=now;return true;
 }
 bool member(uint64_t peer,uint32_t h,uint32_t model,uint32_t generation,const EntityPoolCut& cut,Clock::time_point now){
  if(!held()||peer_!=peer||handle_!=h||model_!=model||generation_!=generation||!cut.complete()||pool_!=EntityPoolReader::identity(cut)||!cut.contains(h)||now<at_||now-at_>continuity){clear();return false;}return true;
 }
 bool observe(uint64_t peer,uint32_t h,uint32_t model,uint32_t generation,const EntityPoolCut& cut,Pose actual,Pose expected,Clock::time_point now){
  if(!member(peer,h,model,generation,cut,now)||!AmbientOverlap::within(actual,expected,15.f)){clear();return false;}at_=now;return true;
 }
};
// LocalPlayer: a player, or a car a player is driving; players describe
// themselves in LLN3. Excluded: exists here but the contract cannot show it.
// If its position could be read, record.seen is set and x/y/z are valid.
enum class HostRead:uint8_t {Excluded,Eligible,Unreadable,LocalPlayer};
enum class HostCut:uint8_t {Idle,Sent,PoolRefused,EntityUnreadable,PoolChanged,NotSent,NoStatus};
struct HostWorldStats {
 HostCut last=HostCut::Idle;PoolFailure pool=PoolFailure::None;uint8_t kind=0;
 uint32_t live_peds=0,live_cars=0,peds=0,cars=0;
 // Why a published entity is no longer in the cut. Leaving the pool is not
 // proof of destruction (the engine also deletes streamed-out ambient
 // entities); still in the pool means region or contract change.
 uint64_t left_pool=0,withdrawn=0,renewed=0;
 // Reading a vehicle can itself create its driver as a real ped, so the pool
 // legitimately grows under the read. rounds: passes the last cut needed;
 // joined/left: handles that appeared/disappeared while it was read.
 uint32_t rounds=0,joined=0,left=0,omitted=0;
 // Conservative scheduling units, not elapsed time or a count of every
 // native inside read_entity: existence + entity callback per handle,
 // plus fixed enumeration witness and final slot recheck per pool.
 uint32_t settlement_work=0;bool settlement_deferred=false;
 // The part of omitted that is whole people and vehicles inside the region.
 uint32_t outside_peds=0,outside_cars=0;
 float radius=0;                     // radius of the last attempted cut
 uint32_t sent_seq=0,relay_committed=0;bool confirmed=false;
};
// Client requirements: identity(), connected(now), story(now),
// host_world_status(now), reserve_entity_id(), send_host_world(scope,records,now)
// and host_world_upload_sequence().
class HostWorldPublisher {
public:
 struct PublishedVehicleProof {uint64_t id=0,host=0,inc=0;uint32_t epoch=0,upload=0,handle=0,model=0;EntityPoolLayout pool{};Pose pose{};Clock::time_point at{};};
private:
 struct VehiclePublication {uint32_t upload=0;std::vector<PublishedVehicleProof> records;};
 std::array<VehiclePublication,4> parked_publications_{};
 struct Track {uint64_t id=0;uint32_t model=0;uint16_t flags=0;bool kept=false;Pose last{};Clock::time_point at{};bool terminal=false;};
 std::unordered_map<uint64_t,Track> tracks_;
 // Independent stable virtual identity, only across consecutive fully settled
 // and projected observations of the exact host handle generation/model.
 struct StableProjection{uint64_t token=0;uint32_t model=0;};std::unordered_map<uint64_t,StableProjection> stable_;uint64_t next_stable_=0;
 std::unordered_map<uint32_t,uint32_t> terminal_peds_;
 uint64_t own_=0,incarnation_=0;uint32_t epoch_=0;
 // Correlation of our uploads with the relay's committed sequence. IDs in
 // tracks_ were first sent with ids_first_seq_. Without a relay status naming
 // one of our sequences from that set for renew_after, the relay may have
 // expired and retired them (or never committed): continue with fresh IDs,
 // at most once per window.
 uint32_t ids_first_seq_=0,last_sent_seq_=0;Clock::time_point ids_since_{},confirmed_{};
 // Drivers named by read_entity() for this cut, and the host's own number for
 // each person: a pool handle carries its slot generation.
 struct Person {uint32_t serial=0,model=0;bool kept=false;};
 struct Driver{uint32_t ped=0,model=0;};
 std::unordered_map<uint32_t,Person> people_;std::unordered_map<uint32_t,Driver> drivers_;std::vector<uint32_t> driver_members_;uint32_t next_person_=0;
 std::unordered_map<uint32_t,std::optional<std::vector<SeatRead>>> passengers_;
 uint32_t person(uint32_t ped,uint32_t model){auto& p=people_[ped];if(!p.serial||p.model!=model){if(!++next_person_)++next_person_;p={next_person_,model,false};}return p.serial;}
 EntityPoolLayout ped_layout_{},car_layout_{};Clock::time_point ped_cut_at_{},car_cut_at_{};
 Clock::time_point attempt_{},complete_{};float radius_=max_radius;HostWorldStats stats_{};
 static uint64_t key(uint8_t kind,uint32_t handle){return uint64_t(kind)<<32|handle;}
 HostCut finish(HostCut value){if(value!=HostCut::Sent)stable_.clear();stats_.last=value;return value;}
 void renew_ids(){stable_.clear();parked_publications_={};tracks_.clear();people_.clear();drivers_.clear();passengers_.clear();driver_members_.clear();ids_first_seq_=last_sent_seq_=0;ids_since_=confirmed_={};}
public:
 static constexpr unsigned max_rounds=5;
 static constexpr float max_radius=110.f,exit_margin=15.f,radius_step=5.f;
 static constexpr auto attempt_interval=std::chrono::milliseconds(200),renew_after=std::chrono::milliseconds(1500);
 const HostWorldStats& stats()const{return stats_;}
 bool due(Clock::time_point now)const{return attempt_==Clock::time_point{}||now<attempt_||now-attempt_>=attempt_interval;}
 // The host's own vehicle behind a currently published record.
 struct Published {uint32_t handle=0,model=0;};
 std::optional<Published> published_vehicle(uint64_t id)const{
  for(const auto& t:tracks_)if(id&&t.second.id==id&&(t.first>>32)==WorldVehicle)return Published{uint32_t(t.first),t.second.model};
  return std::nullopt;
 }
 std::optional<Published> published_ped(uint64_t id)const{
  for(const auto& t:tracks_)if(id&&t.second.id==id&&(t.first>>32)==WorldPed&&!t.second.terminal)return Published{uint32_t(t.first),t.second.model};
  return std::nullopt;
 }
 // LLV3: a successful local upload is not yet a relay commit. Callers must
 // supply the exact current acknowledged commit; the bounded cache remembers
 // only parked observations from that settled upload, never historical guesses.
 std::optional<PublishedVehicleProof> parked_proof(uint64_t id,uint32_t handle,uint64_t host,uint64_t inc,uint32_t epoch,uint32_t committed,Clock::time_point now)const{
  if(!host||!inc||!epoch||!committed||(!id&&!handle)||host!=own_||inc!=incarnation_||epoch!=epoch_)return {};
  const auto& publication=parked_publications_[committed%parked_publications_.size()];
  if(publication.upload!=committed)return {};
  for(const auto& p:publication.records)if((!id||p.id==id)&&(!handle||p.handle==handle)&&p.host==host&&p.inc==inc&&p.epoch==epoch&&p.upload==committed&&p.at!=Clock::time_point{}&&now>=p.at&&now-p.at<std::chrono::milliseconds(600))return p;
  return {};
 }
 // Native damage requires a current successful, settled ped publication,
 // not merely a historical raw handle from the display/lookup registry.
 struct PublishedPed {uint32_t handle=0,model=0;EntityPoolLayout pool{};Pose pose{};};
 std::optional<PublishedPed> published_ped_proof(uint64_t id,Clock::time_point now)const{
  if(stats_.last!=HostCut::Sent||complete_!=now||ped_cut_at_!=now||!ped_layout_.pool)return std::nullopt;
  for(const auto& t:tracks_)if(id&&t.second.id==id&&(t.first>>32)==WorldPed&&!t.second.terminal&&t.second.at==now&&valid(t.second.last))return PublishedPed{uint32_t(t.first),t.second.model,ped_layout_,t.second.last};
  return std::nullopt;
 }
 // Driver natively queried only after the ped pool generation belongs to this cut.
 bool driver_member(uint32_t ped)const{return ped&&std::binary_search(driver_members_.begin(),driver_members_.end(),ped);}
 // Called by read_entity() for a moving vehicle: its proven ordinary driver.
 void driver(uint32_t car,uint32_t ped,uint32_t model){
  if(!car||!driver_member(ped)||model<=0xffffu)return;drivers_[car]={ped,model};
 }
 // Called by read_entity() for the same vehicle: read_passengers(...).
 void passengers(uint32_t car,std::optional<std::vector<SeatRead>> seats){if(car)passengers_[car]=std::move(seats);}
 // IDs from a lost/ceded/expired authority are terminal at the relay.
 void reset(){renew_ids();terminal_peds_.clear();complete_={};ped_layout_=car_layout_={};ped_cut_at_=car_cut_at_={};own_=incarnation_=0;epoch_=0;}
 // peds()/cars() -> EntityPoolCut are called only after the authority and
 // status gates hold, at most once per attempt_interval.
 // read_entity(kind,handle,record)->HostRead fills model, flags and pose;
 // identity fields are set here. unchanged(kind,cut)->bool runs last.
 template<class C,class Peds,class Cars,class ReadEntity,class Unchanged>
 HostCut publish(C& client,Pose centre,uint16_t scope,Clock::time_point now,Peds peds_cut,Cars cars_cut,ReadEntity read_entity,Unchanged unchanged){
  const auto story=client.story(now);const auto own=client.identity();
  if(!client.connected(now)||!own||story.id!=own||story.active||!story.epoch||!scope||(scope&~host_world_all)||!valid(centre)){reset();return finish(HostCut::Idle);}
  if(!due(now))return stats_.last;
  attempt_=now; // every outcome below consumes the attempt interval
  const auto status=client.host_world_status(now);
  // A late or lost status poll is not a change of authority. Keep the IDs.
  if(!status.incarnation)return finish(HostCut::NoStatus);
  if(own_!=own||incarnation_!=status.incarnation||epoch_!=story.epoch){reset();own_=own;incarnation_=status.incarnation;epoch_=story.epoch;}
  stats_.relay_committed=status.observation?status.committed:0;
  stats_.confirmed=status.observation&&ids_since_!=Clock::time_point{}&&int32_t(status.committed-ids_first_seq_)>=0&&int32_t(last_sent_seq_-status.committed)>=0;
  if(stats_.confirmed)confirmed_=now;
  if(ids_since_!=Clock::time_point{}&&now-std::max(ids_since_,confirmed_)>renew_after){renew_ids();++stats_.renewed;}
  // A handle's generation has 7 bits. Consecutive complete cuts cannot miss a
  // full wrap of one slot; after a long gap that is no longer evident.
  if(complete_!=Clock::time_point{}&&(now<complete_||now-complete_>std::chrono::seconds(10))){renew_ids();terminal_peds_.clear();complete_={};}
  const EntityPoolCut empty{};
  EntityPoolCut peds,cars;
  struct Candidate {float distance;uint8_t kind;uint32_t handle;WorldEntity record;};
  struct Verdict {HostRead read;WorldEntity record;};
  const struct {uint16_t flag;uint8_t kind;const EntityPoolCut& cut;} kinds[]={{host_world_peds,WorldPed,peds},{host_world_vehicles,WorldVehicle,cars}};
  const float radius=radius_; // frozen for this cut
  stats_.radius=radius;stats_.pool=PoolFailure::None;stats_.kind=0;stats_.rounds=stats_.joined=stats_.left=stats_.omitted=stats_.outside_peds=stats_.outside_cars=0;
  stats_.settlement_work=0;stats_.settlement_deferred=false;
  // Each enabled pool can grow to the reader's absolute slot limit before
  // its next enumeration. Reserve BOTH existence and entity callbacks
  // for that worst case, plus one closest/witness read and one final
  // unchanged check per category (ped has no separate closest native).
  // Allow the initial full pass and at most one additional saturated pass;
  // small cuts may use the existing five rounds while units remain.
  const uint32_t pool_count=uint32_t(bool(scope&host_world_peds))+uint32_t(bool(scope&host_world_vehicles));
  const uint32_t max_pass_work=pool_count*(2u*EntityPoolReader::slot_limit()+2u);
  const uint32_t cut_work_budget=2u*max_pass_work;
  // Read until one complete enumeration is still unchanged after every one of
  // its members was read. A handle's generation proves identity, not current
  // occupancy. On an unsettled pass all observations must be re-read, even
  // if only an unrelated slot changed and the surviving handle is identical.
  // Keep the previous pass's keys only for the joined/left counters: no
  // verdict or seat observation may cross a pass boundary.
  std::unordered_map<uint64_t,Verdict> verdicts;bool settled=false;
  while(!settled&&stats_.rounds<max_rounds){
   // Do not invoke either enumeration/native reader on a speculative retry
   // which could exceed the work budget even if the previous pool was small.
   // Defer the whole unresolved cut to the existing 200ms throttle. A cached
   // parked claim proof must not survive observed but unresolved instability.
   if(stats_.settlement_work>cut_work_budget-max_pass_work){
    stats_.settlement_deferred=true;parked_publications_={};drivers_.clear();passengers_.clear();
    return finish(HostCut::PoolChanged);
   }
   ++stats_.rounds;drivers_.clear();passengers_.clear();
   peds=(scope&host_world_peds)?peds_cut():empty;cars=(scope&host_world_vehicles)?cars_cut():empty;
   // Same raw handle after a pool replacement is not the same allocation.
   // A long gap also loses continuity; retire pedestrian tracks only, leaving
   // vehicle identities and the monotonic entity/person counters intact.
   if((scope&host_world_peds)&&peds.complete()){
    const auto layout=EntityPoolReader::identity(peds);
    if(ped_layout_.pool&&layout.pool&&(layout!=ped_layout_|| (ped_cut_at_!=Clock::time_point{}&&(now<ped_cut_at_||now-ped_cut_at_>std::chrono::milliseconds(600))))){
     std::erase_if(stable_,[](const auto& t){return (t.first>>32)==WorldPed;});std::erase_if(tracks_,[](const auto& t){return (t.first>>32)==WorldPed;});people_.clear();drivers_.clear();passengers_.clear();terminal_peds_.clear();
     // Read both categories below regardless of which layout changed.
     ped_cut_at_={};
    }
    ped_layout_=layout;
   }
   // Vehicle handles also contain only a slot and a short generation. A
   // replacement pool (even the same raw handle/model) is a new allocation,
   // not the old parked or moving network vehicle. Keep pedestrian IDs and
   // serials, invalidate the old parked proofs even if no cut can be sent,
   // and do not infer velocity or use cached vehicle reads across layouts.
   if((scope&host_world_vehicles)&&cars.complete()){
    const auto layout=EntityPoolReader::identity(cars);
    if(car_layout_.pool&&layout.pool&&(layout!=car_layout_||(car_cut_at_!=Clock::time_point{}&&(now<car_cut_at_||now-car_cut_at_>std::chrono::milliseconds(600))))){
     std::erase_if(stable_,[](const auto& t){return (t.first>>32)==WorldVehicle;});std::erase_if(tracks_,[](const auto& t){return (t.first>>32)==WorldVehicle;});parked_publications_={};drivers_.clear();passengers_.clear();
     // The other category's observations are also re-read below.
     car_cut_at_={};
    }
    car_layout_=layout;
   }
   driver_members_=(scope&host_world_peds)&&peds.complete()?peds.handles:std::vector<uint32_t>{};
   std::erase_if(people_,[&](const auto& person){return !driver_member(person.first);});
   for(const auto& k:kinds){
    if(!(scope&k.flag))continue;
    if(!k.cut.complete()||k.cut.handles.size()>EntityPoolReader::slot_limit()){
     // Failed enumeration may already have consumed many existence checks;
     // charge the reserved worst case and refuse, never try another pass.
     stats_.settlement_work+=max_pass_work;
     stats_.pool=k.cut.complete()?PoolFailure::Header:k.cut.failure;stats_.kind=k.kind;return finish(HostCut::PoolRefused);
    }
    (k.kind==WorldPed?stats_.live_peds:stats_.live_cars)=uint32_t(k.cut.handles.size());
   }
   // Complete readers made one existence call per handle. Reserve its
   // entity read and the category witness/check even if that pass fails.
   // This is a conservative abstract count: entity readers themselves can
   // invoke several engine natives and do not have a measured time cost.
   stats_.settlement_work+=2u*uint32_t(peds.handles.size()+cars.handles.size())+2u*pool_count;
   if(stats_.rounds>1)for(const auto& v:verdicts){const auto& cut=(v.first>>32)==WorldPed?peds:cars;if(!cut.contains(uint32_t(v.first)))++stats_.left;}
   std::unordered_map<uint64_t,Verdict> current;
   current.reserve(peds.handles.size()+cars.handles.size());
   for(const auto& k:kinds)if(scope&k.flag)for(uint32_t handle:k.cut.handles){
    const auto id=key(k.kind,handle);
    if(!verdicts.count(id)&&stats_.rounds>1)++stats_.joined;
    WorldEntity e{};auto verdict=read_entity(k.kind,handle,e);
    e.id=e.owner=1;e.kind=k.kind;e.op=WorldSpawn;
    if(verdict==HostRead::Eligible&&(!valid_world(e)||(k.kind==WorldPed&&e.flags!=world_host_visual_ped)))verdict=HostRead::Unreadable;
    current.emplace(id,Verdict{verdict,e});
   }
   verdicts=std::move(current);
   settled=true;for(const auto& k:kinds)if((scope&k.flag)&&!unchanged(k.kind,k.cut)){settled=false;stats_.kind=k.kind;}
  }
  if(!settled)return finish(HostCut::PoolChanged);
  if((scope&host_world_peds)&&ped_layout_.pool)ped_cut_at_=now;else {ped_layout_={};ped_cut_at_={};}
  if((scope&host_world_vehicles)&&car_layout_.pool)car_cut_at_=now;else {car_layout_={};car_cut_at_={};parked_publications_={};}
  if(scope&host_world_peds)for(auto it=terminal_peds_.begin();it!=terminal_peds_.end();){if(!peds.contains(it->first))it=terminal_peds_.erase(it);else ++it;}
  stats_.kind=0;std::vector<Candidate> eligible,left_out;
  for(const auto& k:kinds)if(scope&k.flag)for(uint32_t handle:k.cut.handles){
   const auto& v=verdicts.at(key(k.kind,handle));
   if(v.read==HostRead::Unreadable){stats_.kind=k.kind;return finish(HostCut::EntityUnreadable);}
   if(v.read==HostRead::LocalPlayer)continue; // not an ambient entity
   if(v.read==HostRead::Excluded){
    const auto& at=v.record;const float dx=at.x-centre.x,dy=at.y-centre.y,dz=at.z-centre.z,d=std::sqrt(dx*dx+dy*dy+dz*dz);
    // Without a position it might stand right here.
    left_out.push_back({at.seen==now&&valid(Pose{at.x,at.y,at.z,0})&&std::isfinite(d)?d:0.f,k.kind,handle,at});continue;
   }
   // Vitality is observational only: no guest health/death effect is yet verified.
   if(tagged_ped_vitality_source(v.record))++stats_.omitted;
   if(k.kind==WorldPed){
    const auto terminal=terminal_peds_.find(handle);
    if(terminal!=terminal_peds_.end()&&terminal->second==v.record.model&&v.record.state!=ped_vitality_dead_source){++stats_.omitted;continue;}
    if(v.record.state==ped_vitality_dead_source)terminal_peds_[handle]=v.record.model;
    else if(terminal!=terminal_peds_.end())terminal_peds_.erase(terminal);
   }
   const float x=v.record.x-centre.x,y=v.record.y-centre.y,z=v.record.z-centre.z;
   eligible.push_back({std::sqrt(x*x+y*y+z*z),k.kind,handle,v.record});
  }
  std::sort(eligible.begin(),eligible.end(),[](const Candidate& a,const Candidate& b){return a.distance!=b.distance?a.distance<b.distance:a.kind!=b.kind?a.kind<b.kind:a.handle<b.handle;});
  // Region: everything eligible within the cut radius, plus already published
  // entities inside the exit margin. An overfull cut uses the existing
  // nearest-first reduced budget. Prefer an eligible moving vehicle to a
  // selected empty vehicle, never to an on-foot ped. The resulting sparse
  // region explicitly reports every skipped inside member as omitted; a
  // larger region with holes is NOT permission to thin or clean a guest.
  float cut_radius=radius;
  const auto wanted=[&](const Candidate& c,bool margin){return c.distance<=cut_radius||(margin&&c.distance<=cut_radius+exit_margin&&tracks_.count(key(c.kind,c.handle)));};
  size_t count=size_t(std::count_if(eligible.begin(),eligible.end(),[&](const auto& c){return wanted(c,true);}));
  bool margin=true;
  if(count>host_world_max){
   margin=false;cut_radius=std::min(radius,std::nextafter(eligible[host_world_max*3/4].distance,0.f));
   count=size_t(std::count_if(eligible.begin(),eligible.end(),[&](const auto& c){return wanted(c,false);}));
  }
  std::vector<bool> selected;selected.reserve(eligible.size());
  for(const auto& c:eligible)selected.push_back(wanted(c,margin));
  if(!margin){
   std::vector<size_t> parked;
   for(size_t i=0;i<eligible.size();++i)
    if(selected[i]&&eligible[i].kind==WorldVehicle&&!eligible[i].record.flags)parked.push_back(i);
   // Both orderings remain deterministic and distance-first within a class.
   // Replace only within the original radius (never use overflow as a reason
   // to expand scope or fabricate a driver). Keep the same record budget.
   bool sparse=false;
   for(size_t i=0;i<eligible.size()&&!parked.empty();++i){
    const auto& c=eligible[i];if(c.distance>radius)break;
    if(selected[i]||!moving_traffic_record(c.record))continue;
    selected[parked.back()]=false;parked.pop_back();selected[i]=true;sparse=true;
   }
   if(sparse)cut_radius=radius;
  }
  // Pools are bounded; wire omission count is saturated below. Count skipped
  // eligible records once, separate from the disjoint Excluded set.
  for(size_t i=0;i<eligible.size();++i)if(!selected[i]&&eligible[i].distance<=cut_radius){
   // Tagged vitality was accounted above even without confirmed effects.
   if(!tagged_ped_vitality_source(eligible[i].record))++stats_.omitted;
   ++(eligible[i].kind==WorldPed?stats_.outside_peds:stats_.outside_cars);
  }
  stats_.radius=cut_radius;
  std::vector<WorldEntity> records;records.reserve(count);std::unordered_map<uint64_t,uint64_t> projection_handles;std::vector<PublishedVehicleProof> parked;std::vector<HostSeat> seats;std::vector<std::pair<uint64_t,std::vector<HostSeat>>> rider_groups;
  for(auto& p:people_)p.second.kept=false;
  // The final settled cut may observe one raw ped in more than one seat
  // during a transition. Count all moving cars, including those outside the
  // transmitted radius, before allocating any wire identity. An unknown or
  // withheld passenger observation can still contradict a named driver.
  std::unordered_map<uint32_t,unsigned> observed_seats;
  for(const auto& c:eligible)if(moving_traffic_record(c.record)){
   const auto at=drivers_.find(c.handle);if(at!=drivers_.end()&&driver_member(at->second.ped))++observed_seats[at->second.ped];
   const auto in=passengers_.find(c.handle);if(in!=passengers_.end()&&in->second)
    for(const auto& r:*in->second)if(driver_member(r.ped))++observed_seats[r.ped];
  }
  const auto unique_person=[&](uint32_t ped){const auto it=observed_seats.find(ped);return it!=observed_seats.end()&&it->second==1;};
  // Keep a previous identity during a brief ambiguous observation while the
  // final pool proves its generation. No wire name or omission exemption is
  // awarded until it is uniquely witnessed again.
  for(auto& [ped,p]:people_)if(driver_member(ped)&&observed_seats.count(ped)&&observed_seats.at(ped)>1)p.kept=true;
  for(auto& item:tracks_)item.second.kept=false;
  stats_.peds=stats_.cars=0;
  for(size_t i=0;i<eligible.size();++i){
   const auto& c=eligible[i];if(!selected[i])continue;
   auto& track=tracks_[key(c.kind,c.handle)];
   // The relay binds an ID to one model and visual class.
   if(!track.id||track.model!=c.record.model||track.flags!=c.record.flags)track={client.reserve_entity_id(),c.record.model,c.record.flags};
   if(track.terminal&&c.record.state!=ped_vitality_dead_source){++stats_.omitted;continue;}
   track.terminal=c.kind==WorldPed&&c.record.state==ped_vitality_dead_source;
   track.kept=true;auto e=c.record;e.id=track.id;e.owner=own;
   if(c.kind==WorldPed){track.last={e.x,e.y,e.z,e.heading};track.at=now;}
   // Moving host traffic: velocity from this track's previous complete cut
   // (0.15-0.9 s apart), never from the game's own velocity natives. A first
   // sighting or a discontinuity is sent as momentarily still.
   if(moving_traffic_record(e)){
    e.vx=e.vy=e.vz=0;
    const float dt=track.at==Clock::time_point{}?0.f:std::chrono::duration<float>(now-track.at).count();
    if(dt>=.15f&&dt<=.9f&&valid(track.last)){e.vx=(e.x-track.last.x)/dt;e.vy=(e.y-track.last.y)/dt;e.vz=(e.z-track.last.z)/dt;}
    if(!valid_moving_traffic(e)){e.vx=e.vy=e.vz=0;}
    track.last={e.x,e.y,e.z,e.heading};track.at=now;
   }
   if(moving_traffic_record(e)){
    // A person counts only while the final, settled ped pool still holds that
    // handle (slot and generation); otherwise the seat is unknown, not empty.
    const auto at=drivers_.find(c.handle);if(at!=drivers_.end()&&driver_member(at->second.ped)&&unique_person(at->second.ped)){person(at->second.ped,at->second.model);auto& p=people_[at->second.ped];p.kept=true;seats.push_back({e.id,p.serial,p.model,0});}
    else ++stats_.omitted; // car pose can be shown; driver outside witnessed contract
    const auto in=passengers_.find(c.handle);std::vector<HostSeat> riders;
    if(in==passengers_.end()||!in->second){riders.push_back({e.id,0,0,host_seat_all_passengers,host_seat_unknown});++stats_.omitted;}
    else{
     riders.push_back({e.id,0,0,host_seat_all_passengers,host_seat_complete});
     for(const auto& r:*in->second){
      if(r.state==SeatRead::State::Person&&driver_member(r.ped)&&unique_person(r.ped)){person(r.ped,r.model);auto& p=people_[r.ped];p.kept=true;riders.push_back({e.id,p.serial,p.model,r.seat});}
      else{riders.push_back({e.id,0,0,r.seat,r.state==SeatRead::State::Withheld&&(!r.ped||unique_person(r.ped))?host_seat_withheld:host_seat_unknown});++stats_.omitted;}
     }
    }
    rider_groups.push_back({e.id,std::move(riders)});
   }
   if(c.kind==WorldVehicle&&!e.flags&&cars.complete()&&cars.contains(c.handle)&&EntityPoolReader::identity(cars).pool)
    parked.push_back({e.id,own,status.incarnation,story.epoch,0,c.handle,e.model,EntityPoolReader::identity(cars),{e.x,e.y,e.z,e.heading},now});
   projection_handles[e.id]=key(c.kind,c.handle);records.push_back(e);++(c.kind==WorldPed?stats_.peds:stats_.cars);
  }
  for(auto it=tracks_.begin();it!=tracks_.end();){
   if(it->second.kept){++it;continue;}
   const bool ped=(it->first>>32)==WorldPed;const auto& cut=ped?peds:cars;
   ++(cut.complete()&&!cut.contains(uint32_t(it->first))?stats_.left_pool:stats_.withdrawn);it=tracks_.erase(it);
  }
  // Nearest vehicles first. What does not fit is announced as unknown: one
  // record per remaining vehicle is always reserved, nothing is cut silently.
  for(size_t i=0;i<rider_groups.size();++i){auto& g=rider_groups[i];const size_t rest=rider_groups.size()-i-1;
   if(seats.size()+g.second.size()+rest<=host_seat_max)seats.insert(seats.end(),g.second.begin(),g.second.end());
   else{seats.push_back({g.first,0,0,host_seat_all_passengers,host_seat_unknown});++stats_.omitted;}}
  // Everyone and everything the host has inside the claimed region but does not
  // show counts as omitted. A person named in a seat was excluded only as
  // somebody on foot; what is beyond the region is outside its claim.
  std::vector<uint32_t> named;for(const auto& q:seats)if(q.state==host_seat_person)named.push_back(q.serial);
  for(const auto& c:left_out){
   if(c.distance>cut_radius)continue;
   if(c.kind==WorldPed){const auto p=people_.find(c.handle);if(p!=people_.end()&&p->second.kept&&std::find(named.begin(),named.end(),p->second.serial)!=named.end())continue;}
   ++stats_.omitted;++(c.kind==WorldPed?stats_.outside_peds:stats_.outside_cars);
  }
  // Same host generation can change projection class or seat while the
  // legacy LLW2 IDs/tombstones remain immutable. A missing/ambiguous row is
  // a continuity gap, never evidence to adopt a nearby engine allocation.
  if constexpr(requires{client.host_identity(std::vector<HostIdentityRow>{});client.host_identity_supported(now);}){
   std::unordered_map<uint64_t,StableProjection> next;std::vector<HostIdentityRow> rows;bool valid=true;
   const auto add=[&](uint64_t handle,HostIdentityRow row){if(!handle||next.count(handle)){valid=false;return;}auto it=stable_.find(handle);uint64_t token=0;if(it!=stable_.end()&&it->second.model==row.model)token=it->second.token;else if(next_stable_!=UINT64_MAX)token=++next_stable_;if(!token){valid=false;return;}row.token=token;next.emplace(handle,StableProjection{token,row.model});rows.push_back(row);};
   if(client.host_identity_supported(now)&&(!(scope&host_world_peds)||ped_layout_.pool)&&(!(scope&host_world_vehicles)||car_layout_.pool)){
    for(const auto& e:records)if(!(e.kind==WorldPed&&e.state==ped_vitality_dead_source))add(projection_handles.at(e.id),{0,e.id,e.model,0,e.kind,255});
    for(const auto& seat:seats)if(seat.state==host_seat_person){uint32_t handle=0;for(const auto& p:people_)if(p.second.serial==seat.serial&&p.second.model==seat.model&&p.second.kept){handle=p.first;break;}add(handle?key(WorldPed,handle):0,{0,seat.vehicle,seat.model,seat.serial,WorldPed,seat.seat});}
    if(valid&&unique_host_identities(rows)){stable_=std::move(next);client.host_identity(std::move(rows));}else{stable_.clear();client.host_identity({});}
   }else{stable_.clear();client.host_identity({});}
  }
  std::erase_if(people_,[&](const auto& p){return !p.second.kept||!driver_member(p.first);});
  driver_members_.clear();
  if constexpr(requires{client.host_seats(seats);})client.host_seats(std::move(seats));
  complete_=now;
  // Next cut's radius; this one is already fixed.
  radius_=count<host_world_max/2?std::min(max_radius,cut_radius+radius_step):cut_radius;
  HostWorldRegion region{};region.x=centre.x;region.y=centre.y;region.z=centre.z;region.radius=cut_radius;region.omitted=uint16_t(std::min(stats_.omitted,65535u));
  if(!client.send_host_world(scope,records,now,region))return finish(HostCut::NotSent);
  last_sent_seq_=stats_.sent_seq=client.host_world_upload_sequence();
  if(last_sent_seq_){for(auto& p:parked)p.upload=last_sent_seq_;parked_publications_[last_sent_seq_%parked_publications_.size()]={last_sent_seq_,std::move(parked)};}
  if(ids_since_==Clock::time_point{}){ids_since_=now;ids_first_seq_=last_sent_seq_;}
  return finish(HostCut::Sent);
 }
};
inline const char* host_cut_name(HostCut c){
 switch(c){case HostCut::Idle:return "idle";case HostCut::Sent:return "sent";case HostCut::PoolRefused:return "pool refused";
 case HostCut::EntityUnreadable:return "entity unreadable";case HostCut::PoolChanged:return "pool changed";case HostCut::NotSent:return "not sent";case HostCut::NoStatus:return "no relay status";}return "unknown";
}
// Guest population thinning. Without it a guest sees the host's people and cars
// on top of its own. Only the engine's density multipliers change: nothing is
// deleted, and every frame that does not prove the need restores 1.0.
// The multiplier in force before is not readable; 1.0, the engine's normal, is
// restored. Method and 3 s reassert adapted from
// DanOSG/iv-coop src/sync/ambient_sync.cpp @ c81bc1e (MIT, (c) 2026 DanOSG and
// contributors). It thins to 0.3 and also deletes; here new local traffic stops
// completely (as in crmntt/gta-iv-coop world.inl) and what exists drives away.
inline bool guest_population_enabled(){const char* v=std::getenv("LLMP_SYNC_THIN_GUEST_POPULATION");return v&&std::strcmp(v,"1")==0;}
// One frame's evidence that the guest already shows the host's whole scene
// around itself. Every field is read this frame; anything unknown is false.
struct MovingSeatPlacement {uint64_t vehicle=0,host=0,inc=0;uint32_t epoch=0,commit=0;friend bool operator==(const MovingSeatPlacement&,const MovingSeatPlacement&)=default;};
struct GuestPopulationProof {
 bool guest=false;        // connected guest, host in free roam, ped and vehicle replicas allowed
 bool playable=false;     // exterior, no cutscene/loading/mission/minigame, player controllable
 bool wanted_clear=false; // read and zero: local police stay untouched
 bool host_fresh=false;
 Pose own{};
 std::optional<HostWorldCoverage> cover; // newest bound cut, or nothing
 std::vector<WorldEntity> proven;        // replicas read back against their received record this frame
 std::vector<MovingSeatPlacement> moving_seats; // separate current-cut exact occupants/empty seats
};
// Why the guest's surroundings are not yet proven to be the host's.
enum class MirrorBlock:uint8_t {None,Guest,Busy,Wanted,HostQuiet,NoScene,HostLeftOut,TooSmall,NotShown,Seats};
inline const char* mirror_block_name(MirrorBlock b){switch(b){case MirrorBlock::None:return "nothing";case MirrorBlock::Guest:return "not a free-roam guest";case MirrorBlock::Busy:return "guest not freely playing";case MirrorBlock::Wanted:return "guest wanted";case MirrorBlock::HostQuiet:return "host silent";case MirrorBlock::NoScene:return "no whole host scene";case MirrorBlock::HostLeftOut:return "host left entities out";case MirrorBlock::TooSmall:return "host scene too small or too far";case MirrorBlock::NotShown:return "entities not on screen";default:return "car occupants not confirmed";}}
struct MirrorVerdict {MirrorBlock block=MirrorBlock::None;unsigned count=0;uint32_t model=0;uint8_t kind=0;float away=0;};
class GuestPopulation {
 bool thinned_=false,restore_pending_=false;Clock::time_point asserted_{},proven_{};
public:
 // The host must cover the guest's surroundings to needed_m, 5 m more to
 // begin. A lost packet may leave one gap of at most hold; then local people
 // and traffic come back.
 static constexpr float density=0.f,needed_m=60.f,enter_margin_m=5.f;
 static constexpr auto hold=std::chrono::milliseconds(500);
 bool thinned()const{return thinned_;}
 // Known current moving cars also need a complete, locally verified seat
 // roster from this very cut. Unlike a missing packet, a present cover with
 // unverified people must not keep density suppressed during the grace period.
 bool seats_complete(const GuestPopulationProof& p)const{
  if(!p.cover||!valid(p.own))return true; // no cover is the existing short packet-gap case
  const auto& c=*p.cover;
  for(const auto& e:c.records)if(moving_traffic_record(e)&&std::hypot(e.x-p.own.x,e.y-p.own.y,e.z-p.own.z)<=needed_m){
   if(!c.commit||c.region.commit!=c.commit||!c.region.inc||!c.region.epoch||!c.region.host||e.owner!=c.region.host||std::find(p.moving_seats.begin(),p.moving_seats.end(),MovingSeatPlacement{e.id,e.owner,c.region.inc,c.region.epoch,c.commit})==p.moving_seats.end())return false;
  }
  return true;
 }
 // Complete scene: both categories, a region that contains the guest's
 // surroundings, and every member of the newest cut inside them on screen.
 bool complete(const GuestPopulationProof& p)const{return scene(p).block==MirrorBlock::None;}
 // The same judgement with its reason, for the log.
 MirrorVerdict scene(const GuestPopulationProof& p)const{
  if(!p.cover||p.cover->flags!=host_world_all||!valid(p.own)||!(p.cover->region.radius>0))return {MirrorBlock::NoScene};
  if(p.cover->region.omitted)return {MirrorBlock::HostLeftOut,p.cover->region.omitted};
  const auto away=[&](float x,float y,float z){return std::sqrt((x-p.own.x)*(x-p.own.x)+(y-p.own.y)*(y-p.own.y)+(z-p.own.z)*(z-p.own.z));};
  const auto& r=p.cover->region;
  if(!(away(r.x,r.y,r.z)+needed_m+(thinned_?0.f:enter_margin_m)<=r.radius))return {MirrorBlock::TooSmall,unsigned(r.radius)};
  MirrorVerdict v;for(const auto& e:p.cover->records)if(away(e.x,e.y,e.z)<=needed_m&&std::none_of(p.proven.begin(),p.proven.end(),[&](const WorldEntity& got){return got.id==e.id&&got.owner==e.owner&&got.kind==e.kind&&got.model==e.model&&got.flags==e.flags&&got.x==e.x&&got.y==e.y&&got.z==e.z;})){++v.count;if(!v.model||(e.kind==WorldPed&&v.kind!=WorldPed)){v.model=e.model;v.kind=e.kind;v.away=away(e.x,e.y,e.z);}}
  if(v.count){v.block=MirrorBlock::NotShown;return v;}
  if(!seats_complete(p))v.block=MirrorBlock::Seats;return v;
 }
 MirrorVerdict verdict(const GuestPopulationProof& p)const{
  if(!p.guest)return {MirrorBlock::Guest};if(!p.playable)return {MirrorBlock::Busy};if(!p.host_fresh)return {MirrorBlock::HostQuiet};if(!p.wanted_clear)return {MirrorBlock::Wanted};return scene(p);
 }
 bool wanted(const GuestPopulationProof& p,Clock::time_point now){
  if(!p.guest||!p.playable||!p.wanted_clear||!p.host_fresh){proven_={};return false;}
  if(p.cover&&(p.cover->region.omitted||!seats_complete(p))){proven_={};return false;}
  if(complete(p)){proven_=now;return true;}
  return thinned_&&proven_!=Clock::time_point{}&&now>=proven_&&now-proven_<=hold;
 }
 // set(multiplier) returns whether every density native was called. A failed
 // restore keeps the obligation and is retried on the next frame.
 template<class Set> void finish(bool want,Clock::time_point now,Set&& set){
  if(want){
   // A partial/failed activation still owes a restore, but cannot certify
   // thinning, start its assertion timer, or bridge a packet gap.
   if(!thinned_||now<asserted_||now-asserted_>=std::chrono::seconds(3)){
    restore_pending_=true;
    if(set(density)){thinned_=true;asserted_=now;}
    else{thinned_=false;asserted_=proven_={};}
   }
  }else if(restore_pending_){
   proven_={};if(set(1.f)){restore_pending_=thinned_=false;asserted_={};}
  }
 }
};
// People and cars the guest's own game made before thinning began would stay
// among the host's. Method, 3 per 700 ms and "never on screen" from
// DanOSG/iv-coop src/sync/ambient_sync.cpp joiner_thin @ c81bc1e (MIT). Stricter
// here: only while the host's scene is complete in this very frame, only within
// the covered surroundings, and a candidate is proven ordinary by the adapter
// (exists, not a player, mission entity, replica, own car or anyone's seat).
// ops: ped(centre,radius)/car(centre,radius) -> handle or 0;
// removable_ped/removable_car(handle,Pose& at) -> all of the above and off
// screen; erase_ped/erase_car(handle,own) -> confirmed, skipped or uncertain.
enum class SceneErase:uint8_t {Skipped,Unconfirmed,Confirmed};
struct SceneLocalProof {EntityPoolLayout pool{};uint32_t handle=0,model=0;Pose at{};};
inline bool scene_near(Pose own,Pose at){return valid(own)&&valid(at)&&std::sqrt((at.x-own.x)*(at.x-own.x)+(at.y-own.y)*(at.y-own.y)+(at.z-own.z)*(at.z-own.z))<=GuestPopulation::needed_m;}
// Candidate comes from an independent native area query. Read the local-player
// witnessed pool first, and recheck all slots after every native eligibility read.
template<class Cut,class Sample,class Unchanged> std::optional<SceneLocalProof> scene_local_proof(uint32_t h,Cut cut,Sample sample,Unchanged unchanged){
 const auto c=cut();if(!h||!c.complete()||!c.contains(h))return std::nullopt;
 Pose at{};const uint32_t model=sample(h,at);if(!model||!valid(at)||!unchanged(c))return std::nullopt;
 return SceneLocalProof{EntityPoolReader::identity(c),h,model,at};
}
template<class Cut,class Sample,class Unchanged,class Delete> SceneErase scene_local_erase(const std::optional<SceneLocalProof>& first,uint32_t h,Pose own,Cut cut,Sample sample,Unchanged unchanged,Delete del){
 if(!first||first->handle!=h)return SceneErase::Skipped;
 const auto latest=scene_local_proof(h,cut,sample,unchanged);
 if(!latest||latest->pool!=first->pool||latest->model!=first->model||!scene_near(own,latest->at))return SceneErase::Skipped;
 del(h); // same script tick, immediately after final eligibility / generation check
 const auto after=cut();return after.complete()&&EntityPoolReader::identity(after)==latest->pool&&!after.contains(h)?SceneErase::Confirmed:SceneErase::Unconfirmed;
}
class GuestSceneCleaner {
 Clock::time_point last_{};
 // A native write whose effect was unknown is never repeated for that raw
 // handle by this cleaner. A bounded quarantine fails closed at capacity.
 std::vector<uint64_t> uncertain_;
public:
 static constexpr unsigned per_pass=3,ped_tries=4,car_tries=3;
 static constexpr auto interval=std::chrono::milliseconds(700);
 uint32_t removed_peds=0,removed_cars=0;
 template<class Ops> void tick(bool complete,Pose own,Clock::time_point now,Ops&& ops){
  if(!complete||!valid(own)||uncertain_.size()>=128||(last_!=Clock::time_point{}&&now>=last_&&now-last_<interval))return;
  last_=now;unsigned left=per_pass;std::vector<uint64_t> tried;
  auto candidate=[&](uint32_t h,bool car){const uint64_t k=uint64_t(car)<<32|h;if(!h||std::find(tried.begin(),tried.end(),k)!=tried.end()||std::find(uncertain_.begin(),uncertain_.end(),k)!=uncertain_.end())return false;tried.push_back(k);return true;};
  auto result=[&](uint32_t h,bool car,SceneErase r){if(r==SceneErase::Skipped)return;--left;if(r==SceneErase::Confirmed){if(car)++removed_cars;else ++removed_peds;}else if(uncertain_.size()<128)uncertain_.push_back(uint64_t(car)<<32|h);};
  for(unsigned i=0;i<car_tries&&left&&uncertain_.size()<128;++i){const uint32_t h=ops.car(own,GuestPopulation::needed_m);Pose at{};if(candidate(h,true)&&ops.removable_car(h,at)&&scene_near(own,at))result(h,true,ops.erase_car(h,own));}
  for(unsigned i=0;i<ped_tries&&left&&uncertain_.size()<128;++i){const uint32_t h=ops.ped(own,GuestPopulation::needed_m);Pose at{};if(candidate(h,false)&&ops.removable_ped(h,at)&&scene_near(own,at))result(h,false,ops.erase_ped(h,own));}
 }
};
// Runs on every exit of the frame function, so an early return restores too.
// Rehearsal: would the guest's own people and traffic have yielded? Reads only.
// Every few seconds one line says how often, the longest interruption (the real
// thing bridges only GuestPopulation::hold) and what stood in the way.
class MirrorRehearsal {
 Clock::time_point begun_{},last_{},good_{},interrupted_at_{};
 uint64_t self_=0,host_=0;uint32_t epoch_=0;
 bool active_=false,blocked_=false;
 unsigned frames_=0,ready_=0,interruptions_=0;
 std::chrono::milliseconds gap_{},unknown_span_{};
 std::array<unsigned,10> blocks_{};std::array<MirrorVerdict,10> sample_{};
 void window(Clock::time_point now){begun_=now;frames_=ready_=0;gap_={};blocks_={};sample_={};}
 void fresh(Clock::time_point now){active_=true;last_=good_=now;blocked_=false;window(now);}
public:
 static constexpr std::chrono::seconds period{5};
 // An early return cannot count as a successful proof. Discard its incomplete
 // window and retain visible evidence of the discontinuity for the next report.
 void interrupt(Clock::time_point now){
  if(!active_)return;
  active_=false;blocked_=false;++interruptions_;
  interrupted_at_=now>=last_?last_:now;
 }
 std::optional<std::string> frame(const MirrorVerdict& v,Clock::time_point now,uint64_t self=0,uint64_t host=0,uint32_t epoch=0){
  if(active_&&(self!=self_||host!=host_||epoch!=epoch_||now<last_||now-last_>std::chrono::seconds(2)))interrupt(now);
  if(!active_){
   if(interrupted_at_!=Clock::time_point{}&&now>=interrupted_at_)unknown_span_=std::max(unknown_span_,std::chrono::duration_cast<std::chrono::milliseconds>(now-interrupted_at_));
   interrupted_at_={};self_=self;host_=host;epoch_=epoch;fresh(now);
  }
  last_=now;++frames_;const auto b=size_t(v.block);++blocks_[b];
  // Measure from the last successful proof through the first recovered one.
  // Keep the onset across report windows while a block is still in progress.
  if(v.block==MirrorBlock::None){
   if(blocked_)gap_=std::max(gap_,std::chrono::duration_cast<std::chrono::milliseconds>(now-good_));
   ++ready_;good_=now;blocked_=false;
  }else{
   blocked_=true;gap_=std::max(gap_,std::chrono::duration_cast<std::chrono::milliseconds>(now-good_));
   if(v.count>=sample_[b].count)sample_[b]=v;
  }
  if(now-begun_<period)return std::nullopt;
  size_t worst=0;for(size_t i=1;i<blocks_.size();++i)if(blocks_[i]&&(!worst||blocks_[i]>blocks_[worst]))worst=i;
  std::string text="ready "+std::to_string(uint64_t(ready_)*100/frames_)+"% of "+std::to_string(frames_)+" sampled frames, longest gap "+std::to_string(gap_.count())+" ms";
  if(worst){const auto& s=sample_[worst];text+="; mostly: "+std::string(mirror_block_name(MirrorBlock(worst)));if(s.count)text+=" ("+std::to_string(s.count)+")";
   if(s.model)text+=std::string("; e.g. ")+(s.kind==WorldPed?"person":"vehicle")+" model "+std::to_string(s.model)+" at "+std::to_string(int(s.away))+" m";}
  if(interruptions_)text+="; prior incomplete windows discarded: "+std::to_string(interruptions_)+", longest unobserved span "+std::to_string(unknown_span_.count())+" ms";
  interruptions_=0;unknown_span_={};window(now);return text;
 }
};
// No game state is touched: this guard only invalidates diagnostic evidence
// when the actual frame exits without reaching its late readback proof.
struct MirrorRehearsalFrame {
 MirrorRehearsal& state;bool sampled=false;
 ~MirrorRehearsalFrame(){if(!sampled)state.interrupt(Clock::now());}
 std::optional<std::string> observe(const MirrorVerdict& v,Clock::time_point now,uint64_t self,uint64_t host,uint32_t epoch){
  sampled=true;return state.frame(v,now,self,host,epoch);
 }
};
template<class Set> struct GuestPopulationFrame {
 GuestPopulation& state;Set set;bool want=false;
 GuestPopulationFrame(GuestPopulation& s,Set f):state(s),set(f){}
 GuestPopulationFrame(const GuestPopulationFrame&)=delete;
 GuestPopulationFrame& operator=(const GuestPopulationFrame&)=delete;
 ~GuestPopulationFrame(){state.finish(want,Clock::now(),set);}
};
}
