// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Hand-over of one parked car of the host's world to a guest driver (LLV1).
// The order request / OK / taken, "the same handle becomes the copy, nothing
// respawns" and the timeouts are adapted from crmntt/gta-iv-coop
// plugin/source/vehicles.inl @ 74fae3e (GPL-3.0). The climb-in on the host is
// started by the grant, i.e. while the guest is still getting in, as in
// DanOSG/iv-coop src/sync/puppet.cpp @ c81bc1e (MIT, (c) 2026 DanOSG and
// contributors). Neither side ever empties a car or deletes one it did not make.
#include "llmp_native_net.h"
#include "llmp_host_world.h"
#include <cmath>
#include <optional>
namespace llmp_native {
inline bool host_car_sync_enabled(){const char* v=std::getenv("LLMP_SYNC_TAKE_HOST_CARS");return v&&std::strcmp(v,"1")==0;}

// Guest. Native: identity(h,model) free(h,model) position(h) open(h) close(h)
// enter(h) stop() forget(h) abandon(h: bookkeeping only).
class GuestCarTake {
public:
 enum class State:uint8_t {Idle,Asking,Entering,Driving,Returning};
 enum class Notice:uint8_t {None,Asked,Granted,Refused,NoCar,TimedOut,ReturnUnproven,ReturnApplied};
private:
 State state_=State::Idle;WorldEntity car_{};uint32_t handle_=0,seq_=0,epoch_=0,instance_=0;uint64_t inc_=0,host_=0,self_=0;
 Clock::time_point since_{},sent_{},last_proof_{};bool confirmed_=false,return_mode_=false,return_invalid_=false;Notice pending_notice_=Notice::None;
 template<class C> bool scoped(C& c,Clock::time_point now)const{
  if constexpr(requires{c.host_car_return_capable(now);c.story(now);c.host_world_status(now);c.identity();}){
   const auto h=c.story(now);const auto s=c.host_world_status(now);
   return c.host_car_return_capable(now)&&c.connected(now)&&!h.active&&h.id==host_&&h.epoch==epoch_&&c.identity()==self_&&s.incarnation==inc_;
  }else return false;
 }
 template<class C> void select_mode(C& c,Clock::time_point now){
  return_mode_=return_invalid_=false;last_proof_={};epoch_=instance_=0;inc_=host_=self_=0;
  if constexpr(requires{c.host_car_return_capable(now);c.story(now);c.host_world_status(now);c.identity();}){
   const auto h=c.story(now);const auto s=c.host_world_status(now);self_=c.identity();host_=h.id;epoch_=h.epoch;inc_=s.incarnation;
   return_mode_=self_&&host_&&self_!=host_&&epoch_&&inc_&&car_.owner==host_&&scoped(c,now);
  }
 }
 template<class C> void send(C& c,uint8_t op,Clock::time_point now){
  if constexpr(requires{c.send_host_car(car_.id,seq_,op,now,return_mode_);})c.send_host_car(car_.id,seq_,op,now,return_mode_);
  else c.send_host_car(car_.id,seq_,op,now);
 }
 template<class C> uint8_t answer(C& c,Clock::time_point now){
  if constexpr(requires{c.host_car_answer(car_.id,seq_,now,return_mode_);})return c.host_car_answer(car_.id,seq_,now,return_mode_);
  else return c.host_car_answer(car_.id,seq_,now);
 }
 template<class Native> bool observe_return(Native& n,Clock::time_point now){
  if constexpr(requires{n.return_identity(handle_,car_.id,car_.model);}){
   if(return_invalid_||!handle_||(last_proof_!=Clock::time_point{}&&(now<last_proof_||now-last_proof_>std::chrono::milliseconds(250)))||!n.return_identity(handle_,car_.id,car_.model)){return_invalid_=true;return false;}
   last_proof_=now;return true;
  }else{return_invalid_=true;return false;}
 }
 template<class Native> void leave(Native& n){if(handle_){
  // Optional stricter adapter: unproven return is metadata-only. The ordinary
  // native handle, model and current emptiness cannot prove continuity.
  if constexpr(requires{n.abandon_unproven(handle_);}){if(return_mode_)n.abandon_unproven(handle_);else if(n.free(handle_,car_.model))n.forget(handle_);else n.abandon(handle_);}
  else if(n.free(handle_,car_.model))n.forget(handle_);else n.abandon(handle_);
 }handle_=0;state_=State::Idle;}

 void to(State s,Clock::time_point now){state_=s;since_=now;}
 bool older(Clock::time_point now,std::chrono::milliseconds d)const{return now<since_||now-since_>d;}
public:
 static constexpr float reach=5.f;
 // LLV1 has no capability/packet binding the original claim to a newly
 // published parked entity. Never infer that relation from model or position.
 // LLV3 support is per current negotiated claim, never a global enable.
 static constexpr bool legacy_return_supported=false;
 bool return_mode()const{return return_mode_&&!return_invalid_;}
 bool return_selected()const{return return_mode_;}
 const WorldEntity& original_record()const{return car_;}
 template<class C> bool entering_grant(C& c,Clock::time_point now){const auto reply=answer(c,now);return state_==State::Entering&&return_mode()&&handle_&&scoped(c,now)&&(reply==host_car_granted||reply==host_car_taken)&&!older(now,std::chrono::milliseconds(7000));}
 void skipped(){if(return_mode_&&state_!=State::Idle)return_invalid_=true;}
 bool native_continuity_lost()const{return return_mode_&&return_invalid_&&state_!=State::Idle;}
 // Explicit native-scene interruption. No native read/write or guessed task
 // cancellation; the optional Windows adapter owns only metadata retirement.
 template<class C,class Native> void withdraw_native(C& c,Native& n,Clock::time_point now){
  if(state_==State::Idle)return;
  if((state_==State::Asking||state_==State::Entering)&&return_mode_&&scoped(c,now))send(c,host_car_give_up,now);
  if(handle_){if(state_==State::Entering){if constexpr(requires{n.abandon_enter(handle_);})n.abandon_enter(handle_);else n.abandon(handle_);}else n.abandon(handle_);}
  upstream_forget_driver(c);handle_=0;return_invalid_=true;to(State::Idle,now);pending_notice_=Notice::ReturnUnproven;
 }
 bool defer_new_parked(uint32_t local_car,Clock::time_point now)const{
  return return_mode_&&!return_invalid_&&((state_==State::Returning&&!local_car&&now>=since_&&now-since_<=std::chrono::seconds(5))||(state_==State::Driving&&!local_car&&local_car!=handle_));
 }
 // Allocation callback sees both snapshot-before-mapping and the reverse.
 // Only an exact current receipt+cut can ever consume the original handle.
 template<class C,class Native> AmbientVehicleAllocation readmit(C& c,Native& n,const WorldEntity& e,Clock::time_point now){
  if(state_!=State::Returning||!defer_new_parked(0,now)||!scoped(c,now))return {};
  if constexpr(requires{c.host_car_return_binding(car_.id,seq_,now);}){
   const auto received=c.host_car_return_binding(car_.id,seq_,now);if(!received)return {};
   const auto& b=*received;
   if(b.inc!=inc_||b.host!=host_||b.guest!=self_||b.epoch!=epoch_||b.seq!=seq_||b.old_id!=car_.id||!b.new_id||b.new_id==car_.id||b.new_id!=e.id||b.model!=car_.model||e.model!=b.model||e.owner!=host_||moving_traffic_record(e)||!instance_||b.driver_instance!=instance_)return {};
   const auto proof=c.host_car_return_record(b,now);
   if(!proof||proof->id!=e.id||proof->kind!=WorldVehicle||e.kind!=WorldVehicle||proof->op!=e.op||proof->owner!=e.owner||proof->model!=e.model||proof->flags!=e.flags||proof->x!=e.x||proof->y!=e.y||proof->z!=e.z||proof->heading!=e.heading)return {};
   const auto h=handle_;const Pose target{e.x,e.y,e.z,e.heading};
   bool applied=false;
   if constexpr(requires{n.return_identity(h,car_.id,car_.model);n.return_rebind(h,car_.id,e.id,car_.model,b);n.return_place(h,car_.model,target,b);}){
    if(observe_return(n,now)&&n.free(h,car_.model)&&n.return_rebind(h,car_.id,e.id,car_.model,b))applied=n.return_place(h,car_.model,target,b);
   }
   if(!applied)n.abandon(h);
   c.acknowledge_host_car_return(b,applied,now);
   handle_=0;state_=State::Idle;pending_notice_=applied?Notice::ReturnApplied:Notice::ReturnUnproven;
   return {applied?h:0,!applied};
  }else return {};
 }
 // An already-granted LLV3 entry deliberately detaches its original parked
 // replica before the host cut withdraws that record. Only forgive that one
 // missing visual in the entry gate; never credit it to the scene/receipt or
 // relax a new request, LLV1, a missing cut, another entity or seat proof.
 template<class C> bool entering_detached_scene_gap(C& client,const GuestPopulationProof& proof,const GuestPopulation& population,Clock::time_point now)const{
  if(state_!=State::Entering||!return_mode()||!handle_||!scoped(client,now)||
     last_proof_==Clock::time_point{}||now<last_proof_||now-last_proof_>std::chrono::milliseconds(250)||!proof.cover)return false;
  const auto& cut=*proof.cover;const auto& region=cut.region;
  if(!cut.commit||region.commit!=cut.commit||region.host!=host_||region.inc!=inc_||region.epoch!=epoch_||region.flags!=host_world_all||
     region.seen==Clock::time_point{}||now<region.seen||now-region.seen>std::chrono::seconds(1))return false;
  const auto verdict=population.verdict(proof);
  if(verdict.block!=MirrorBlock::NotShown||verdict.count!=1||!population.seats_complete(proof))return false;
  const auto old=std::find_if(cut.records.begin(),cut.records.end(),[&](const WorldEntity& e){return e.id==car_.id;});
  if(old==cut.records.end()||std::count_if(cut.records.begin(),cut.records.end(),[&](const WorldEntity& e){return e.id==car_.id;})!=1||
     old->owner!=host_||old->kind!=WorldVehicle||old->model!=car_.model||old->flags||old->op!=WorldSpawn||!valid_world(*old))return false;
  // Re-evaluate the exact proof without this one record, on a private copy.
  // The actual proof, density, cleaner and network receipt stay unchanged.
  auto entry=proof;
  entry.cover->records.erase(entry.cover->records.begin()+(old-cut.records.begin()));
  return population.complete(entry);
 }
 State state()const{return state_;}
 uint32_t handle()const{return handle_;}
 // local_car: the car the player sits in now (0 on foot); driving: at its wheel.
 template<class C,class Visuals,class Native>
 Notice tick(C& client,Visuals& visuals,Native& n,bool allowed,bool key,uint32_t local_car,bool driving,Pose own,Clock::time_point now){
  if(pending_notice_!=Notice::None){const auto n=pending_notice_;pending_notice_=Notice::None;return n;}
  const auto poll=[&](){if(sent_==Clock::time_point{}||now<sent_||now-sent_>=std::chrono::milliseconds(200)){sent_=now;send(client,host_car_ask,now);}};
  const auto reply=answer(client,now);
  const auto lost=reply==host_car_refused||reply==host_car_ended||reply==9;
  if(return_mode_&&state_!=State::Idle&&!scoped(client,now))return_invalid_=true;
  switch(state_){
  case State::Idle:{
   if(!allowed||!key||local_car)return Notice::None;
   const auto e=visuals.nearest_parked(own,reach);if(!e)return Notice::NoCar;
   car_=*e;handle_=0;confirmed_=false;select_mode(client,now);seq_=client.next_host_car_seq();sent_={};to(State::Asking,now);poll();return Notice::Asked;}
  case State::Asking:{
   const bool late=older(now,std::chrono::milliseconds(2500));
   if(!allowed||local_car||lost||late||(return_mode_&&return_invalid_)){
    if constexpr(requires{n.abandon_enter(handle_);}){if(!return_mode_||scoped(client,now))send(client,host_car_give_up,now);}else send(client,host_car_give_up,now);
    to(State::Idle,now);return late?Notice::TimedOut:Notice::Refused;}
   if(reply!=host_car_granted){poll();return Notice::None;}
   handle_=visuals.detach(car_.id);
   if(!handle_||!n.free(handle_,car_.model)){
    if(handle_)n.abandon(handle_);
    handle_=0;send(client,host_car_give_up,now);to(State::Idle,now);return Notice::Refused;}
   if(return_mode_&&!observe_return(n,now)){n.abandon(handle_);handle_=0;send(client,host_car_give_up,now);to(State::Idle,now);return Notice::Refused;}
   n.open(handle_);n.enter(handle_);to(State::Entering,now);poll();return Notice::Granted;}
  case State::Entering:{
   if(return_mode_&&!return_invalid_)observe_return(n,now);
   // Windows strict adapter checks authority before even a matching wheel
   // readback can promote the transaction or poll an old grant.
   if constexpr(requires{n.abandon_enter(handle_);}){
    if(return_mode_&&(!allowed||lost||return_invalid_||!scoped(client,now)||(reply!=host_car_granted&&reply!=host_car_taken)||older(now,std::chrono::milliseconds(7000)))){withdraw_native(client,n,now);return Notice::ReturnUnproven;}
   }
   if(local_car==handle_&&driving){
    if(return_mode_){if(!own.vehicle||(own.owner&&own.owner!=self_)||own.seat||car_hash(own.car)!=car_.model)return_invalid_=true;else instance_=own.vehicle;}
    if constexpr(requires{n.abandon_enter(handle_);}){if(return_mode_&&(return_invalid_||!n.identity(handle_,car_.model))){withdraw_native(client,n,now);return Notice::ReturnUnproven;}}
    if(!n.identity(handle_,car_.model)){n.abandon(handle_);handle_=0;to(State::Idle,now);return Notice::None;}to(State::Driving,now);poll();return Notice::None;}
   const bool late=older(now,std::chrono::milliseconds(7000));
   if(allowed&&!lost&&!late&&(!return_mode_||!return_invalid_)&&n.identity(handle_,car_.model)){poll();return Notice::None;}
   // An adapter with no exact task witness must let the bounded enter task
   // expire by itself; never clear arbitrary current tasks or refreeze its car.
   if constexpr(requires{n.abandon_enter(handle_);}){
    n.abandon_enter(handle_);if(!return_mode_||scoped(client,now))send(client,host_car_give_up,now);handle_=0;to(State::Idle,now);return late?Notice::TimedOut:Notice::Refused;
   }else{
   n.stop();send(client,host_car_give_up,now);
   // Back under the host's record, exactly as before, or left to the game.
   if(n.free(handle_,car_.model)){
    const auto at=n.position(handle_);
    if(n.free(handle_,car_.model)){
     if(visuals.attach(car_.id,handle_,at))n.close(handle_);else n.forget(handle_);
    }else n.abandon(handle_);
   }else n.abandon(handle_);
   handle_=0;to(State::Idle,now);return late?Notice::TimedOut:Notice::Refused;}}
  case State::Driving:{
   if constexpr(requires{n.abandon_unproven(handle_);}){if(return_mode_&&(return_invalid_||lost||!scoped(client,now))){withdraw_native(client,n,now);return Notice::ReturnUnproven;}}
   if(!client.connected(now)){n.abandon(handle_);handle_=0;to(State::Idle,now);return Notice::None;} // the player keeps the car
   if(reply==host_car_taken||reply==6||reply==7)confirmed_=true;
   if(return_mode_&&!return_invalid_)observe_return(n,now);
   if constexpr(requires{n.abandon_unproven(handle_);}){if(return_mode_&&(return_invalid_||(local_car==handle_&&(!driving||!instance_||own.vehicle!=instance_||(own.owner&&own.owner!=self_)||own.seat||car_hash(own.car)!=car_.model)))){withdraw_native(client,n,now);return Notice::ReturnUnproven;}}
   if(!confirmed_&&!older(now,std::chrono::milliseconds(5000)))poll();
   if(!n.identity(handle_,car_.model)){n.abandon(handle_);handle_=0;to(State::Idle,now);return Notice::None;}
   if(local_car==handle_){if(return_mode_&&(!driving||!instance_||own.vehicle!=instance_||(own.owner&&own.owner!=self_)||own.seat||car_hash(own.car)!=car_.model))return_invalid_=true;
    // Read-only upstream comparator; existing exact LLV3 scope, local driver
    // witness, accepted claim and instance must all be current. Never grants a seat.
    if(return_mode_&&!return_invalid_&&confirmed_&&reply==host_car_taken&&last_proof_==now&&scoped(client,now))upstream_confirmed_driver(client,self_,inc_,host_,epoch_,car_.id,seq_,instance_,car_.model,now);
    return Notice::None;}
   upstream_forget_driver(client); // observation ended; not an inferred network seat release
   // The original host ID retires from its cut while borrowed. The same
   // model nearby (even the only one) is not proof of the returned identity.
   // Keep the car ordinary; only an exact, currently empty local allocation
   // may release native ownership. Occupied or unknown cars are untouched.
   if(return_mode_&&!return_invalid_&&confirmed_&&!lost&&!local_car&&!own.car&&!own.owner&&!own.seat&&!own.vehicle&&scoped(client,now)&&n.free(handle_,car_.model)){to(State::Returning,now);return Notice::None;}
   leave(n);return Notice::ReturnUnproven;}
  case State::Returning:{
   if(!client.connected(now)||local_car){n.abandon(handle_);handle_=0;to(State::Idle,now);return Notice::ReturnUnproven;}
   if(lost||!scoped(client,now)||!observe_return(n,now)||!n.free(handle_,car_.model)||older(now,std::chrono::milliseconds(5000))){leave(n);return Notice::ReturnUnproven;}
   return Notice::None;}
  }
  return Notice::None;
 }

};

// Host. Grants only what its own native readback proves free, and gives the
// very same car to the guest's body.
class HostCarGrants {
 struct Grant {
  uint64_t guest=0,entity=0,inc=0,host=0,new_id=0;
  uint32_t seq=0,handle=0,model=0,epoch=0,instance=0,driver_seq=0,map_cut=0,boarding_ped=0;
  Clock::time_point since{},seen{},proof_at{},map_sent{},exit_at{},boarding_at{};
  EntityPoolLayout pool{};bool adopted=false,mode=false,valid_return=false,driver_proven=false,at_wheel_now=false,exited=false;uint8_t state=0;
 };
 std::array<Grant,3> grants_{};
 // Local task lifetime is separate from network authority. On disconnect
 // or grant replacement it may still be entering; never retire that ped
 // before the bounded native request has had time to finish.
 struct BoardingHold {uint32_t ped=0;Clock::time_point at{};};
 std::array<BoardingHold,3> boarding_holds_{};
 Clock::time_point boarding_overflow_{};
 static bool boarding_hold_recent(Clock::time_point at,Clock::time_point now){return at!=Clock::time_point{}&&(now<at||now-at<std::chrono::milliseconds(6000));}

 Grant* of(uint64_t guest){for(auto& g:grants_)if(g.guest&&g.guest==guest)return &g;return nullptr;}
 template<class Claim> static bool mode_of(const Claim& c){if constexpr(requires{c.return_capable;})return c.return_capable;else return false;}
 template<class C> static bool scope(C& c,const Grant& g,Clock::time_point now){
  if constexpr(requires{c.host_car_return_capable(now);c.host_world_status(now);c.story(now);c.identity();}){
   const auto h=c.story(now);const auto s=c.host_world_status(now);
   return c.host_car_return_capable(now)&&c.connected(now)&&!h.active&&h.id==g.host&&h.epoch==g.epoch&&c.identity()==g.host&&s.incarnation==g.inc;
  }else return false;
 }
public:
 struct Car {uint32_t handle=0,model=0;Pose at{};EntityPoolLayout pool{};uint32_t commit=0;};
 struct ReturnObservation {bool valid=false,empty=false,at_wheel=false,peer_driver=false,peer_foot=false;EntityPoolLayout pool{};uint32_t instance=0,seq=0;bool peer_driver_pose=false;};
 // Early return, loading, lost scene/identity or unknown pool invalidates
 // only LLV3 continuity. Existing ordinary borrowing still relinquishes.
 void skipped(){for(auto& g:grants_)if(g.guest&&g.mode)g.valid_return=false;}
 // find(entity,mode)->optional<Car> for LLV3; older fixtures use find(entity).
 template<class C,class Find,class Free,class Board>
 void tick(C& client,bool available,Clock::time_point now,Find find,Free free,Board board){
  for(const auto& c:client.host_car_requests(now)){
   auto* g=of(c.guest);const bool mode=mode_of(c);
   if(c.state==host_car_pending){
    if(!g){
     const auto car=available?[&](){if constexpr(requires{find(c.entity,mode);})return find(c.entity,mode);else return find(c.entity);}():std::optional<Car>{};
     const bool other=car&&std::any_of(grants_.begin(),grants_.end(),[&](const auto& q){return q.guest&&q.handle==car->handle;});
     const auto slot=std::find_if(grants_.begin(),grants_.end(),[](const auto& q){return !q.guest;});
     if(!car||other||slot==grants_.end()||!free(*car)||(mode&&(!car->pool.pool||!car->commit))){client.send_host_car_decision(c,host_car_refused);continue;}
     Grant next{};next.guest=c.guest;next.entity=c.entity;next.inc=c.inc;next.host=c.host;next.epoch=c.epoch;next.seq=c.seq;next.handle=car->handle;next.model=car->model;next.since=next.seen=next.proof_at=now;next.pool=car->pool;next.mode=mode;next.valid_return=mode;next.state=c.state;
     if(mode&&!scope(client,next,now)){client.send_host_car_decision(c,host_car_refused);continue;}
     *slot=next;g=&*slot;if constexpr(requires{board(c.guest,car->handle,car->model,mode,car->pool);})board(c.guest,car->handle,car->model,mode,car->pool);else board(c.guest,car->handle);
    }
    if(g->seq==c.seq&&g->entity==c.entity&&g->mode==mode){g->seen=now;if(!mode||g->valid_return)client.send_host_car_decision(c,host_car_granted);else client.send_host_car_decision(c,host_car_refused);}
    else if(!g->adopted)*g={};
   }else if(c.state==host_car_granted){
    if(!g||g->seq!=c.seq||g->entity!=c.entity||g->mode!=mode){client.send_host_car_decision(c,host_car_refused);continue;}
    g->seen=now;g->state=c.state;
    if(mode&&!g->valid_return){client.send_host_car_decision(c,host_car_refused);continue;}
    if(g->adopted&&(!mode||(g->driver_proven&&g->at_wheel_now&&g->proof_at==now)))client.send_host_car_decision(c,host_car_taken);
   }else if(g&&g->seq==c.seq&&g->entity==c.entity&&g->mode==mode){
    if(mode&&(c.state==host_car_taken||c.state==6||c.state==7)){g->seen=now;g->state=c.state;if(!g->valid_return)client.send_host_car_decision(c,9);}
    else *g={};
   }
  }
  for(auto& g:grants_)if(g.guest&&(!available||now<g.seen||now-g.seen>std::chrono::milliseconds(2500)))g={};
 }
 // Native observer supplies current independently verified pool/layout/model
 // and actual wheel/empty seat readback; never called as mutation authority.
 template<class C,class Observe,class Published>
 void observe_return(C& client,bool available,Clock::time_point now,Observe observe,Published published){
  for(auto& g:grants_)if(g.guest&&g.mode&&g.valid_return){
   if(!available||!scope(client,g,now)||now<g.proof_at||now-g.proof_at>std::chrono::milliseconds(250)){g.valid_return=false;continue;}
   const auto o=observe(g.guest,g.handle,g.model);
   if(!o.valid||o.pool!=g.pool){g.valid_return=false;continue;}
   g.proof_at=now;g.at_wheel_now=o.peer_driver&&o.at_wheel;
   if(g.exited){if(!o.peer_foot||!o.empty){g.valid_return=false;continue;}}
   else if(g.adopted&&o.peer_driver&&o.at_wheel){
    if(!o.instance||(g.instance&&g.instance!=o.instance)){g.valid_return=false;continue;}
    g.instance=o.instance;g.driver_seq=o.seq;g.driver_proven=true;
   }else if(o.peer_driver_pose&&!o.peer_driver){
    // LLN3 pose and independent seat map may cross. A current self-driver
    // pose can keep this allocation witness alive, never authorize TAKEN.
    if(!o.instance||(g.instance&&g.instance!=o.instance)||(g.driver_proven&&!o.at_wheel)){g.valid_return=false;continue;}
   }else if(g.driver_proven){
    if(o.peer_foot&&int32_t(o.seq-g.driver_seq)>0){
     if(o.empty){g.exited=true;g.exit_at=now;}
     // The old exact body may still be leaving the wheel. No map while occupied.
    }else {g.valid_return=false;continue;}
   }
   if(!g.exited||!g.driver_proven||(g.state!=6&&g.state!=7))continue;
   if(now<g.exit_at||now-g.exit_at>std::chrono::seconds(5)){g.valid_return=false;continue;}
   const auto p=published(g.handle);
   if(!p||p->pool!=g.pool||p->host!=g.host||p->inc!=g.inc||p->epoch!=g.epoch||p->model!=g.model||p->id<=g.entity||!p->upload)continue;
   if(g.new_id&&g.new_id!=p->id){g.valid_return=false;continue;}
   g.new_id=p->id;
   // Only a repeat of the same cut waits. Host cuts have this same 200 ms
   // period, so a mapping timed from the previous one can lock in step with
   // them and always reach the relay just after the next cut replaced its own.
   if(g.map_cut==p->upload&&g.map_sent!=Clock::time_point{}&&now>=g.map_sent&&now-g.map_sent<std::chrono::milliseconds(200))continue;
   if constexpr(requires{client.host_car_return_binding(g.entity,g.seq,now);}){
    using Binding=typename decltype(client.host_car_return_binding(g.entity,g.seq,now))::value_type;
    Binding b{};b.inc=g.inc;b.host=g.host;b.guest=g.guest;b.old_id=g.entity;b.new_id=p->id;b.epoch=g.epoch;b.seq=g.seq;b.cut=p->upload;b.model=g.model;b.driver_instance=g.instance;
    if(client.send_host_car_return(b,now)){g.map_sent=now;g.map_cut=p->upload;}
   }
  }
 }
 bool boarding(uint64_t guest,Clock::time_point now)const{
  for(const auto& g:grants_)if(g.guest&&g.guest==guest)return !g.adopted&&(!g.mode||g.valid_return)&&now>=g.since&&now-g.since<std::chrono::milliseconds(7000);
  return false;
 }
 // The host's existing TASK_ENTER_CAR_AS_DRIVER must not be interrupted by
 // a seated advertisement from the guest. The task is local-only evidence,
 // never a seat commitment. Only reciprocal actual readback may finish it.
 // DanOSG/iv-coop @ c81bc1e and diegoredi/iv-coop @ 06741b5 (MIT) similarly
 // let a near, on-foot enter task finish before a corrective seat operation.
 void note_boarding_task(uint64_t guest,uint32_t handle,uint32_t ped,Clock::time_point now){
  auto* g=of(guest);if(!g||g->adopted||g->handle!=handle||!ped||g->boarding_ped||now<g->since||now-g->since>std::chrono::milliseconds(6000))return;
  g->boarding_ped=ped;g->boarding_at=now;
  for(auto& q:boarding_holds_)if(q.ped==ped){q.at=now;return;}
  for(auto& q:boarding_holds_)if(!boarding_hold_recent(q.at,now)){q={ped,now};return;}
  boarding_overflow_=now;

 }
 bool boarding_retirement_pending(uint32_t ped,Clock::time_point now)const{
  return ped&&(boarding_hold_recent(boarding_overflow_,now)||std::any_of(boarding_holds_.begin(),boarding_holds_.end(),[&](const auto& q){return q.ped==ped&&boarding_hold_recent(q.at,now);}));
 }
 bool boarding_task_pending(uint64_t guest,uint32_t ped,Clock::time_point now)const{
  for(const auto& g:grants_)if(g.guest&&g.guest==guest&&g.boarding_ped==ped&&ped)
   return !g.adopted&&(!g.mode||g.valid_return)&&now>=g.boarding_at&&now-g.boarding_at<std::chrono::milliseconds(6000)&&now>=g.seen&&now-g.seen<=std::chrono::milliseconds(2500);
  return false;
 }
 template<class ReadSeat> bool boarding_adoption_ready(uint64_t guest,uint32_t ped,Clock::time_point now,ReadSeat read)const{
  for(const auto& g:grants_)if(g.guest&&g.guest==guest){
   // Preserve the usual no-animation path only if no native enter task was
   // issued. For an issued task, unknown, conflict, changed ped or timeout
   // cannot be converted into a warp or an ownership/freeze mutation.
   if(!g.boarding_ped)return true;
   return boarding_task_pending(guest,ped,now)&&read(g.handle,g.mode,g.pool);
  }
  return false;
 }
 bool needs_driver_proof(uint64_t guest)const{for(const auto& g:grants_)if(g.guest==guest)return g.mode&&!g.adopted;return false;}
 bool holds(uint64_t guest)const{for(const auto& g:grants_)if(g.guest&&g.guest==guest)return !g.adopted;return false;}
 template<class Usable> uint32_t adopt(uint64_t guest,uint32_t model,Usable usable){
  auto* g=of(guest);if(!g||g->adopted||g->model!=model||(g->mode&&!g->valid_return))return 0;
  const bool ok=[&](){if constexpr(requires{usable(g->handle,g->mode,g->pool);})return usable(g->handle,g->mode,g->pool);else return usable(g->handle);}();
  if(!ok){*g={};return 0;}
  g->adopted=true;return g->handle;
 }
};
struct HostCarReturnFrame {
 HostCarGrants& host;GuestCarTake& guest;bool host_observed=false,guest_observed=false;
 ~HostCarReturnFrame(){if(!host_observed)host.skipped();if(!guest_observed)guest.skipped();}
};
}
