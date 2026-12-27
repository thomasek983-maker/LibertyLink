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
#include <cmath>
#include <optional>
namespace llmp_native {
inline bool host_car_sync_enabled(){const char* v=std::getenv("LLMP_SYNC_TAKE_HOST_CARS");return v&&std::strcmp(v,"1")==0;}

// Guest. Native: identity(h,model) free(h,model) position(h) open(h) close(h)
// enter(h) stop() lock(h,bool) place(h,pose) forget(h).
class GuestCarTake {
public:
 enum class State:uint8_t {Idle,Asking,Entering,Driving,Returning};
 enum class Notice:uint8_t {None,Asked,Granted,Refused,NoCar,TimedOut,Returned,LeftBehind};
private:
 State state_=State::Idle;WorldEntity car_{};uint32_t handle_=0,seq_=0;Clock::time_point since_{},sent_{};bool confirmed_=false;
 void to(State s,Clock::time_point now){state_=s;since_=now;}
 bool older(Clock::time_point now,std::chrono::milliseconds d)const{return now<since_||now-since_>d;}
public:
 static constexpr float reach=5.f,readopt=6.f;
 State state()const{return state_;}
 uint32_t handle()const{return handle_;}
 // local_car: the car the player sits in now (0 on foot); driving: at its wheel.
 template<class C,class Visuals,class Native>
 Notice tick(C& client,Visuals& visuals,Native& n,bool allowed,bool key,uint32_t local_car,bool driving,Pose own,Clock::time_point now){
  const auto poll=[&](){if(sent_==Clock::time_point{}||now<sent_||now-sent_>=std::chrono::milliseconds(200)){sent_=now;client.send_host_car(car_.id,seq_,host_car_ask,now);}};
  const auto answer=client.host_car_answer(car_.id,seq_,now);
  const auto lost=answer==host_car_refused||answer==host_car_ended;
  switch(state_){
  case State::Idle:{
   if(!allowed||!key||local_car)return Notice::None;
   const auto e=visuals.nearest_parked(own,reach);if(!e)return Notice::NoCar;
   car_=*e;handle_=0;confirmed_=false;seq_=client.next_host_car_seq();sent_={};to(State::Asking,now);poll();return Notice::Asked;}
  case State::Asking:{
   const bool late=older(now,std::chrono::milliseconds(2500));
   if(!allowed||local_car||lost||late){client.send_host_car(car_.id,seq_,host_car_give_up,now);to(State::Idle,now);return late?Notice::TimedOut:Notice::Refused;}
   if(answer!=host_car_granted){poll();return Notice::None;}
   handle_=visuals.detach(car_.id);
   if(!handle_||!n.free(handle_,car_.model)){
    if(handle_&&n.identity(handle_,car_.model)&&!visuals.attach(car_.id,handle_,n.position(handle_)))n.forget(handle_);
    handle_=0;client.send_host_car(car_.id,seq_,host_car_give_up,now);to(State::Idle,now);return Notice::Refused;}
   n.open(handle_);n.enter(handle_);to(State::Entering,now);poll();return Notice::Granted;}
  case State::Entering:{
   if(local_car==handle_&&driving){if(!n.identity(handle_,car_.model)){handle_=0;to(State::Idle,now);return Notice::None;}to(State::Driving,now);poll();return Notice::None;}
   const bool late=older(now,std::chrono::milliseconds(7000));
   if(allowed&&!lost&&!late&&n.identity(handle_,car_.model)){poll();return Notice::None;}
   n.stop();client.send_host_car(car_.id,seq_,host_car_give_up,now);
   // Back under the host's record, exactly as before, or left to the game.
   if(n.identity(handle_,car_.model)){
    if(n.free(handle_,car_.model)&&visuals.attach(car_.id,handle_,n.position(handle_)))n.close(handle_);else n.forget(handle_);}
   handle_=0;to(State::Idle,now);return late?Notice::TimedOut:Notice::Refused;}
  case State::Driving:{
   if(!client.connected(now)){handle_=0;to(State::Idle,now);return Notice::None;} // the player keeps the car
   if(answer==host_car_taken)confirmed_=true;
   if(!confirmed_&&!older(now,std::chrono::milliseconds(5000)))poll();
   if(!n.identity(handle_,car_.model)){handle_=0;to(State::Idle,now);return Notice::None;}
   if(local_car==handle_)return Notice::None;
   n.lock(handle_,true);to(State::Returning,now);return Notice::None;}
  case State::Returning:{
   if(!n.identity(handle_,car_.model)){handle_=0;to(State::Idle,now);return Notice::None;}
   if(local_car==handle_){n.lock(handle_,false);to(State::Driving,now);return Notice::None;}
   // The host still has the car; its next cut names it again (readmit). If
   // that never comes, unlock it and let the game treat it as ordinary.
   if(!allowed||older(now,std::chrono::milliseconds(10000))){n.lock(handle_,false);n.forget(handle_);handle_=0;to(State::Idle,now);return Notice::LeftBehind;}
   return Notice::None;}
  }
  return Notice::None;
 }
 // While a returned car waits, is this new host record that same car?
 template<class Native> bool waiting_for(const WorldEntity& e,Native& n)const{
  if(state_!=State::Returning||moving_traffic_record(e)||e.model!=car_.model||!n.identity(handle_,car_.model))return false;
  const auto p=n.position(handle_);return valid(p)&&std::hypot(p.x-e.x,p.y-e.y,p.z-e.z)<=readopt;
 }
 // Reuse the returned car as that record's replica instead of making another.
 template<class Native> uint32_t readmit(const WorldEntity& e,Native& n){
  if(!waiting_for(e,n)||!n.free(handle_,car_.model))return 0;
  const Pose target{e.x,e.y,e.z,e.heading};n.place(handle_,target);
  if(!n.free(handle_,car_.model)||!AmbientVehicleWitness::allocation_matches(target,n.position(handle_)))return 0;
  n.close(handle_);n.lock(handle_,false);const auto h=handle_;handle_=0;state_=State::Idle;return h;
 }
};

// Host. Grants only what its own native readback proves free, and gives the
// very same car to the guest's body.
class HostCarGrants {
 struct Grant {uint64_t guest=0,entity=0;uint32_t seq=0,handle=0,model=0;Clock::time_point since{},seen{};bool adopted=false;};
 std::array<Grant,3> grants_{};
 Grant* of(uint64_t guest){for(auto& g:grants_)if(g.guest&&g.guest==guest)return &g;return nullptr;}
public:
 struct Car {uint32_t handle=0,model=0;Pose at{};};
 // find(entity)->optional<Car>; free(car)->bool; board(guest,handle).
 template<class C,class Find,class Free,class Board>
 void tick(C& client,bool available,Clock::time_point now,Find find,Free free,Board board){
  for(const auto& c:client.host_car_requests(now)){
   auto* g=of(c.guest);
   if(c.state==host_car_pending){
    if(!g){
     const auto car=available?find(c.entity):std::optional<Car>{};
     const bool other=car&&std::any_of(grants_.begin(),grants_.end(),[&](const auto& q){return q.guest&&q.handle==car->handle;});
     const auto slot=std::find_if(grants_.begin(),grants_.end(),[](const auto& q){return !q.guest;});
     if(!car||other||slot==grants_.end()||!free(*car)){client.send_host_car_decision(c,host_car_refused);continue;}
     *slot={c.guest,c.entity,c.seq,car->handle,car->model,now,now};g=&*slot;board(c.guest,car->handle);
    }
    if(g->seq==c.seq&&g->entity==c.entity){g->seen=now;client.send_host_car_decision(c,host_car_granted);}
    else if(!g->adopted)*g={}; // an older claim of this guest: decided afresh next frame
   }else if(c.state==host_car_granted){
    if(!g||g->seq!=c.seq){client.send_host_car_decision(c,host_car_refused);continue;}
    g->seen=now;if(g->adopted)client.send_host_car_decision(c,host_car_taken);
   }else if(g&&g->seq==c.seq)*g={}; // taken is confirmed, or it ended
  }
  for(auto& g:grants_)if(g.guest&&(!available||now<g.seen||now-g.seen>std::chrono::milliseconds(2500)))g={};
 }
 // The guest's body is climbing in: leave it to its task meanwhile.
 bool boarding(uint64_t guest,Clock::time_point now)const{
  for(const auto& g:grants_)if(g.guest&&g.guest==guest)return !g.adopted&&now>=g.since&&now-g.since<std::chrono::milliseconds(7000);
  return false;
 }
 // The peer loop makes no other car for this guest while one is promised.
 bool holds(uint64_t guest)const{for(const auto& g:grants_)if(g.guest&&g.guest==guest)return !g.adopted;return false;}
 // The guest drives this model now: the granted car, if still usable.
 template<class Usable> uint32_t adopt(uint64_t guest,uint32_t model,Usable usable){
  auto* g=of(guest);if(!g||g->adopted||g->model!=model)return 0;
  if(!usable(g->handle)){*g={};return 0;}
  g->adopted=true;return g->handle;
 }
};
}
