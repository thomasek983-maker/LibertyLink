// SPDX-License-Identifier: GPL-3.0-only
// Opt-in adapter of the byte-identical diegoredi/iv-coop MIT world and vehicle
// core. No upstream network protocol or native call crosses this boundary.
#pragma once
#include "llmp_native_net.h"
#include "features/world_sync/world_sync_service.hpp"
#include "features/vehicle_sync/vehicle_sync_service.hpp"
#include <numbers>
namespace llmp_native {
namespace upstream_world {
namespace p=ivcoop::common::protocol;
using Mirror=ivcoop::features::world_sync::WorldSyncService;
using Vehicles=ivcoop::features::vehicle_sync::VehicleSyncService;
struct Scope{uint64_t self=0,inc=0,host=0;uint32_t epoch=0;friend bool operator==(const Scope&,const Scope&)=default;bool valid()const{return self&&inc&&host&&self!=host&&epoch;}};
inline bool enabled(){const char* flag=std::getenv("LLMP_TEST_UPSTREAM_WORLD_MIRROR");return flag&&!std::strcmp(flag,"1");}
inline uint64_t ms(Clock::time_point now){return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count());}
inline bool exact_record(const WorldEntity& a,const WorldEntity& b){std::array<uint8_t,world_record_size> x{},y{};encode_world_record(x.data(),a);encode_world_record(y.data(),b);return x==y;}
struct Slot{uint16_t key=0;uint64_t projection=0;uint32_t model=0;uint8_t kind=0;};
// Actual upstream core owns ordering/membership of a complete verified cut.
// Output is a permutation of the exact old records, not an extrapolated or
// re-stamped observation. Existing native readback and LLW3 equality gates
// require those original pose and flag bytes. This is intentionally not an
// alternate authority or a new allocation/removal/seat algorithm.
class Bridge {
 Mirror mirror_;Vehicles seats_;Scope scope_{};uint32_t commit_=0;uint64_t stamp_=0;uint32_t next_=1;
 std::map<uint64_t,Slot> slots_;std::map<uint64_t,uint64_t> seen_projection_;std::vector<uint64_t> order_;
 std::vector<Scope> retired_scopes_;bool scope_exhausted_=false;
 std::vector<WorldEntity> previous_,result_;std::vector<HostIdentityRow> identities_;bool used_=false;
 struct Driver{uint64_t token=0,old_id=0;uint32_t claim=0,instance=0,model=0;uint16_t key=0;Clock::time_point seen{};};std::optional<Driver> driver_;
 void expire_driver(Clock::time_point now){if(driver_&&!remote_pose_fresh(driver_->seen,now)){seats_.ClearAll();driver_.reset();}}
 void reset(Scope s){mirror_.Clear();seats_.ClearAll();scope_=s;commit_=0;stamp_=0;next_=1;slots_.clear();seen_projection_.clear();order_.clear();previous_.clear();identities_.clear();result_.clear();driver_.reset();used_=false;}
 static bool convertible(const WorldEntity& e){return e.id&&e.owner&&e.model&&(e.kind==WorldPed||e.kind==WorldVehicle)&&(e.op==WorldSpawn||e.op==WorldUpdate)&&valid(Pose{e.x,e.y,e.z,e.heading})&&std::isfinite(e.vx)&&std::isfinite(e.vy)&&std::isfinite(e.vz);}
 static p::WorldEntityState to_upstream(const WorldEntity& e,uint16_t key){p::WorldEntityState s;s.id=key;s.kind=e.kind==WorldPed?p::WorldEntityKind::Ped:p::WorldEntityKind::Vehicle;s.model=e.model;s.position={e.x,e.y,e.z};s.velocity={e.vx,e.vy,e.vz};s.heading_rad=e.heading*std::numbers::pi_v<float>/180.f;
  // LLW3 carries no lossless full vehicle quaternion or NPC-to-car handle.
  // The upstream-only neutral values are never written back; no guessed seat.
  s.vehicle_id=0;s.seat=-1;return s;}
public:
 bool used()const{return used_;}size_t mapped()const{return slots_.size();}uint32_t commit()const{return commit_;}
 std::optional<uint16_t> mapped_key(uint64_t token)const{auto i=slots_.find(token);return i==slots_.end()?std::nullopt:std::optional<uint16_t>{i->second.key};}
 std::optional<std::pair<ivcoop::common::EntityNetId,int8_t>> observed_driver_seat()const{return seats_.FindPlayerSeat(1);}
 void clear(){reset({});retired_scopes_.clear();scope_exhausted_=false;}
 // Called only inside existing GuestCarTake after current LLV3 taken receipt,
 // local identity readback and exact local driver instance. No output is used
 // for a native decision: this is a read-only upstream occupancy comparator.
 void confirmed_driver(Scope scope,const HostIdentityTransferReceipt& r,uint64_t old_id,uint32_t claim,uint32_t instance,uint32_t model,Clock::time_point now){
  expire_driver(now);if(!scope.valid()||scope!=scope_||r.inc!=scope.inc||r.host!=scope.host||r.guest!=scope.self||r.epoch!=scope.epoch||r.old_id!=old_id||r.claim!=claim||r.instance!=instance||r.model!=model||r.state!=host_car_taken||!instance||!r.token||!remote_pose_fresh(r.seen,now))return;
  auto i=slots_.find(r.token);if(i==slots_.end()||i->second.projection!=old_id||i->second.kind!=WorldVehicle||i->second.model!=model)return;
  const auto key=i->second.key;if(driver_&&(driver_->token!=r.token||driver_->claim!=claim||driver_->instance!=instance)){seats_.ClearAll();driver_.reset();}
  std::string reason;p::VehicleOccupancyEventMsg ev{1,ivcoop::common::WorldVehicleNetId(key),"",0,p::VehicleOccupancyAction::Entered};if(seats_.ApplyOccupancyEvent(ev,reason)&&seats_.FindPlayerSeat(1)==std::make_pair(ev.vehicle_net_id,int8_t(0)))driver_=Driver{r.token,old_id,claim,instance,model,key,now};
 }
 void forget_driver(){seats_.ClearAll();driver_.reset();}
 // The existing native source predicates still own proof, age, retirement and
 // allocation. A missing, conflicting, omitted or stale cut falls through to
 // the original vector; never present a partial upstream roster as absence.
 const std::vector<WorldEntity>& frame(bool active,const std::vector<WorldEntity>& live,const std::optional<HostWorldCoverage>& coverage,const std::optional<std::vector<uint64_t>>& members,const std::optional<HostIdentityProjection>& identity,const AmbientPedSource& ped,const AmbientVehicleSource& car,const std::vector<HostSeat>& seats,Clock::time_point now){
  used_=false;expire_driver(now);if(!active){if(scope_.valid()||!retired_scopes_.empty()||scope_exhausted_)clear();return live;}
  Scope s{ped.self,ped.inc,ped.host,ped.epoch};const Scope t{car.self,car.inc,car.host,car.epoch};
  // Known scope transition resets only private bookkeeping, never native effects.
  if(scope_exhausted_||std::find(retired_scopes_.begin(),retired_scopes_.end(),s)!=retired_scopes_.end())return live;
  if(scope_.valid()&&((s.self&&s.inc&&(s.self!=scope_.self||s.inc!=scope_.inc))||(s.valid()&&s!=scope_))){
   if(retired_scopes_.size()>=64){scope_exhausted_=true;return live;}retired_scopes_.push_back(scope_);reset({});
  }
  if(!s.valid()||s!=t||!coverage||!members||!identity||!ped.members||!car.members||coverage->flags!=host_world_all||coverage->region.flags!=host_world_all||coverage->region.omitted||!valid_host_world_region(coverage->region)||coverage->region.seen==Clock::time_point{}||now<coverage->region.seen||now-coverage->region.seen>std::chrono::seconds(1)||coverage->region.inc!=s.inc||coverage->region.host!=s.host||coverage->region.epoch!=s.epoch||coverage->region.commit!=coverage->commit||!coverage->commit||identity->incarnation!=s.inc||identity->host!=s.host||identity->epoch!=s.epoch||identity->commit!=coverage->commit)return live;
  if(*members!=*ped.members||*members!=*car.members||members->size()!=coverage->records.size()||members->size()>host_world_max||!std::is_sorted(members->begin(),members->end())||std::adjacent_find(members->begin(),members->end())!=members->end()||!unique_host_identities(identity->rows))return live;
  if(scope_!=s)reset(s);
  if(commit_&&int32_t(coverage->commit-commit_)<0)return live;
  std::map<uint64_t,HostIdentityRow> projected;for(const auto& row:identity->rows)if(!row.serial){if(!projected.emplace(row.projection,row).second)return live;}
  if(projected.size()!=members->size())return live;
  // NPC seats are not upstream PlayerIds. Verify the exact existing seat
  // witness and vehicle dependency, but do not manufacture a standing ped or
  // turn absent/unknown into empty. Actual seat callbacks remain unchanged.
  size_t seated=0;for(const auto& row:identity->rows)if(row.serial){++seated;auto v=projected.find(row.projection);if(v==projected.end()||v->second.kind!=WorldVehicle||std::count_if(seats.begin(),seats.end(),[&](const HostSeat& q){return q.vehicle==row.projection&&q.serial==row.serial&&q.model==row.model&&q.seat==row.seat&&q.state==host_seat_person;})!=1)return live;}
  if(seated!=seats.size())return live;
  std::vector<WorldEntity> canonical;canonical.reserve(members->size());
  std::map<uint64_t,const WorldEntity*> samples;for(const auto& e:live)if(!samples.emplace(e.id,&e).second)return live;
  std::map<uint64_t,Slot> proposed=slots_;auto by_projection=seen_projection_;uint32_t next=next_;std::map<uint16_t,const WorldEntity*> lookup;
  p::WorldRosterMsg roster;p::WorldEntityBatchMsg batch;
  for(size_t n=0;n<members->size();++n){const auto id=(*members)[n];const auto& bound=coverage->records[n];auto r=projected.find(id);auto live_sample=samples.find(id);if(bound.id!=id||r==projected.end()||live_sample==samples.end())return live;const auto& e=*live_sample->second;const auto& row=r->second;
   if(!convertible(e)||e.owner!=s.host||!exact_record(bound,e)||row.kind!=e.kind||row.model!=e.model||!(e.kind==WorldPed?ped.applies(e,now):car.applies(e,now)))return live;
   auto old_project=by_projection.find(id);if(old_project!=by_projection.end()&&old_project->second!=row.token)return live;auto found=proposed.find(row.token);
   // A borrowed vehicle return requires the existing LLV3 transaction and
   // native rebind proof. A mere source-class change below only rekeys
   // private mirror metadata and never transfers native ownership.
   if(found!=proposed.end()){
    if(found->second.kind!=e.kind||found->second.model!=e.model)return live;
    if(found->second.projection!=id){
     // Source-owned class change (parked <-> moving) also reprojects a car.
     // Require previous exact source row, changed class and no active driver
     // observation. This is purely mirror bookkeeping, never a native rebind
     // or borrowed-car return. Other car reprojections remain fail closed.
     if(std::binary_search(members->begin(),members->end(),found->second.projection))return live;
     if(e.kind==WorldVehicle){
      const auto prior=std::find_if(previous_.begin(),previous_.end(),[&](const WorldEntity& q){return q.id==found->second.projection&&q.kind==WorldVehicle&&q.model==e.model&&q.owner==s.host;});
      const auto prior_row=std::find_if(identities_.begin(),identities_.end(),[&](const HostIdentityRow& q){return q.token==row.token&&q.projection==found->second.projection&&q.kind==WorldVehicle&&q.model==row.model&&!q.serial;});
      if(prior==previous_.end()||prior_row==identities_.end()||moving_traffic_record(*prior)==moving_traffic_record(e)||(driver_&&driver_->token==row.token))return live;
     }
     found->second.projection=id;by_projection.emplace(id,row.token);
    }
   }
   else{if(next>4096)return live;found=proposed.emplace(row.token,Slot{uint16_t(next++),id,e.model,e.kind}).first;by_projection.emplace(id,row.token);}
   const auto key=found->second.key;if(!lookup.emplace(key,&e).second)return live;roster.ids.push_back(key);batch.entities.push_back(to_upstream(e,key));canonical.push_back(e);
  }
  if(commit_==coverage->commit){if(previous_.size()!=canonical.size()||identities_!=identity->rows||!std::equal(previous_.begin(),previous_.end(),canonical.begin(),exact_record))return live;}
  else{
   auto trial=mirror_;std::sort(roster.ids.begin(),roster.ids.end());roster.timestamp_ms=batch.timestamp_ms=std::max(stamp_+1,ms(now));trial.ApplyRoster(roster);trial.ApplyBatch(batch,roster.timestamp_ms);trial.UpdateInterpolation(roster.timestamp_ms,0);auto states=trial.Current();if(states.size()!=lookup.size())return live;
   std::vector<uint64_t> order;std::unordered_set<uint16_t> seen;bool peds=false;
   // Use actual upstream vehicle-first ordering, then preserve all raw bytes.
   for(const auto& state:states){auto i=lookup.find(state.id);if(i==lookup.end()||!seen.insert(state.id).second)return live;const auto& e=*i->second;if(state.model!=e.model||state.kind!=(e.kind==WorldPed?p::WorldEntityKind::Ped:p::WorldEntityKind::Vehicle)||state.position.x!=e.x||state.position.y!=e.y||state.position.z!=e.z)return live;if(e.kind==WorldPed)peds=true;else if(peds)return live;order.push_back(e.id);}
   // Deterministic tie order within each kind; no changes to existing rank/limits.
   std::stable_sort(order.begin(),order.end(),[&](uint64_t a,uint64_t b){auto ka=samples.at(a)->kind,kb=samples.at(b)->kind;return ka==kb?a<b:ka==WorldVehicle;});
   mirror_=std::move(trial);slots_=std::move(proposed);seen_projection_=std::move(by_projection);next_=next;commit_=coverage->commit;stamp_=roster.timestamp_ms;previous_=canonical;identities_=identity->rows;order_=std::move(order);
  }
  // Keep the entire old input, including stale non-roster records/tombstones,
  // so this adapter cannot introduce extra deletion or hide foreign evidence.
  // Only current proven records get upstream order; all remaining records
  // preserve their existing order and source gates unchanged.
  result_.clear();result_.reserve(live.size());std::unordered_set<uint64_t> selected;
  for(auto id:order_){auto i=samples.find(id);if(i==samples.end()||!selected.insert(id).second)return live;result_.push_back(*i->second);}
  for(const auto& e:live)if(!selected.contains(e.id))result_.push_back(e);
  if(result_.size()!=live.size())return live;used_=true;return result_;
 }
};
template<class ClientType> Bridge& state(ClientType& client){static Bridge bridge;static const void* previous=nullptr;if(previous!=&client){bridge.clear();previous=&client;}return bridge;}
} // namespace upstream_world
// This exact free-function is called by both existing native frame paths.
// Generic fallback also keeps the existing fake-client fixtures compiling.
template<class ClientType> const std::vector<WorldEntity>& upstream_ambient_input(ClientType& c,Clock::time_point now){
 if constexpr(requires{c.host_world_coverage(now);c.host_world_members(now);c.host_identity_projection(now);c.host_ped_visual_source(now);c.host_vehicle_visual_source(now);c.host_seat(uint64_t{},uint8_t{},now);}){
  auto& bridge=upstream_world::state(c);if(!upstream_world::enabled())return bridge.frame(false,c.world_entities,{},{},{},{},{},{},now);
  auto projection=c.host_identity_projection(now);std::vector<HostSeat> seats;
  if(projection)for(const auto& row:projection->rows)if(row.serial)if(auto seat=c.host_seat(row.projection,row.seat,now))seats.push_back(*seat);
  return bridge.frame(true,c.world_entities,c.host_world_coverage(now),c.host_world_members(now),projection,c.host_ped_visual_source(now),c.host_vehicle_visual_source(now),seats,now);
 }else return c.world_entities;
}
template<class ClientType> void upstream_confirmed_driver(ClientType& c,uint64_t self,uint64_t inc,uint64_t host,uint32_t epoch,uint64_t old_id,uint32_t claim,uint32_t instance,uint32_t model,Clock::time_point now){
 if constexpr(requires{c.host_identity_transfer(self,old_id,claim,now);})if(upstream_world::enabled())if(auto r=c.host_identity_transfer(self,old_id,claim,now))upstream_world::state(c).confirmed_driver({self,inc,host,epoch},*r,old_id,claim,instance,model,now);
}
template<class ClientType> void upstream_forget_driver(ClientType& c){if(upstream_world::enabled())upstream_world::state(c).forget_driver();}
} // namespace llmp_native
