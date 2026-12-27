// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Passengers of the host's moving traffic: read completely on the host, shown
// exactly on the guest. Per seat the wire distinguishes a named person, a seat
// taken by someone who is not shared, and a seat that could not be read. Only a
// seat that is not listed was proven empty.
// "Car first, then the person in it, and the seat arbitrated by the host" as in
// diegoredi/iv-coop @ 06741b5 (MIT); that one samples a single seat and has no
// generation, so no code of it is used.
#include "llmp_native_net.h"
#include <optional>
#include <unordered_map>
namespace llmp_native {
struct SeatRead {
 enum class State:uint8_t {Person,Withheld,Unknown};
 uint8_t seat=0;State state=State::Unknown;uint32_t ped=0,model=0;
};
// One vehicle, all passenger seats. nullopt: not even the seat count is known.
// free(seat)->optional<bool>; occupant(seat)->ped handle is called only for a
// seat proven taken (the native returns garbage for an empty one) and answers 0
// for its error values; person(ped)->optional<model>: 0 = there, but a mission
// character, player, replica, dead or otherwise not shared; nullopt = unknown.
template<class Free,class Occupant,class PersonOf>
std::optional<std::vector<SeatRead>> read_passengers(uint32_t capacity,Free free,Occupant occupant,PersonOf person){
 if(capacity>8)return std::nullopt;
 std::vector<SeatRead> out;
 for(uint32_t s=0;s<capacity;++s){
  const std::optional<bool> empty=free(s);if(empty&&*empty)continue;
  SeatRead r{uint8_t(s+1),SeatRead::State::Unknown,0,0};
  if(empty){
   const uint32_t ped=occupant(s);
   if(ped){const std::optional<uint32_t> model=person(ped);
    // The seat must still be taken by the very same person after the reads.
    const std::optional<bool> still=free(s);
    if(model&&still&&!*still&&occupant(s)==ped){
     if(*model>0xffffu){r.state=SeatRead::State::Person;r.ped=ped;r.model=*model;}
     else r.state=SeatRead::State::Withheld;
    }}
  }
  out.push_back(r);
 }
 // One person cannot sit twice: then neither seat is known.
 for(size_t i=0;i<out.size();++i)for(size_t j=i+1;j<out.size();++j)if(out[i].ped&&out[i].ped==out[j].ped){const auto same=out[i].ped;for(auto& r:out)if(r.ped==same)r={r.seat,SeatRead::State::Unknown,0,0};}
 return out;
}
// Guest. Ownership rules are those of TrafficDrivers: bound to the tracked
// network car, the seat, the model and continuous readback; any doubt gives the
// person up without touching them. ops: natives(), scope(car), streaming(model),
// model(car,ped) (0 unless this ped sits in this car and nothing else owns it),
// occupant(car,seat)->optional (0 = proven free), make(car,seat,model),
// 0xffffffff if the new handle is not proven), proof(ped) -> exact current
// pool layout including the generation-bearing handle, prepare(ped), drop(ped).
class TrafficPassengers {
 struct Entry{EntityPoolLayout pool{};uint64_t scope=0;uint32_t ped=0,model=0,serial=0;Clock::time_point attempt{},verified{};bool abandoned=false;};
 std::unordered_map<uint64_t,Entry> seats_;
 static constexpr auto continuity=std::chrono::milliseconds(250);
 static uint64_t key(uint32_t car,uint8_t seat){return uint64_t(car)<<8|seat;}
 static void clear_ped(Entry& e){e.ped=e.model=e.serial=0;e.verified={};e.pool={};}
 template<class Ops> bool check(uint32_t car,uint8_t seat,Entry& e,Clock::time_point now,Ops& ops){
  if(!e.ped||!e.model||!e.scope||!ops.natives()||e.verified==Clock::time_point{}||now<e.verified||now-e.verified>continuity||ops.scope(car)!=e.scope||!e.pool.pool||ops.proof(e.ped)!=e.pool)return false;
  const auto at=ops.occupant(car,seat);if(!at||*at!=e.ped||ops.model(car,e.ped)!=e.model)return false;
  const auto again=ops.occupant(car,seat);if(!again||*again!=e.ped||ops.scope(car)!=e.scope||ops.proof(e.ped)!=e.pool)return false;
  e.verified=now;return true;
 }
public:
 size_t limit=24; // people, over all vehicles
 size_t count()const{return size_t(std::count_if(seats_.begin(),seats_.end(),[](const auto& s){return s.second.ped!=0;}));}
 void forget(uint32_t car){std::erase_if(seats_,[&](const auto& s){return uint32_t(s.first>>8)==car;});}
 template<class Ops> bool is(uint32_t car,uint8_t seat,uint32_t ped,Clock::time_point now,Ops& ops){
  const auto it=seats_.find(key(car,seat));if(!ped||it==seats_.end()||it->second.ped!=ped)return false;
  if(check(car,seat,it->second,now,ops))return true;clear_ped(it->second);return false;
 }
 template<class Ops> bool uses(uint32_t ped,Clock::time_point now,Ops& ops){
  if(!ped)return false;for(auto& s:seats_)if(s.second.ped==ped)return is(uint32_t(s.first>>8),uint8_t(s.first),ped,now,ops);return false;
 }
 // who: nullopt = not known now, keep; serial 0 = empty or not shared: nobody.
 template<class Ops> void seat(uint32_t car,uint8_t seat,const std::optional<HostSeat>& who,Clock::time_point now,Ops& ops){
  if(!car||!seat||seat>8)return;
  const auto scope=ops.natives()?ops.scope(car):0;if(!scope){forget(car);return;}
  const auto found=seats_.find(key(car,seat));if(found==seats_.end()&&(!who||!who->serial))return;
  // The scope is the network ID of the car itself: a record of any other car is
  // no statement about this one.
  if(who&&(who->vehicle!=scope||who->seat!=seat||(who->serial&&(!valid_host_seat(*who)||who->state!=host_seat_person))))return;
  auto& e=seats_[key(car,seat)];if(e.scope!=scope)e={};e.scope=scope;
  if(e.ped){
   if(!check(car,seat,e,now,ops))clear_ped(e);
   else if(!who||(who->serial==e.serial&&who->model==e.model))return;
   else{ops.drop(e.ped);clear_ped(e);e.attempt={};return;} // the next one only after the seat reads free
  }
  if(!who||!who->serial||e.abandoned||count()>=limit)return;
  if(e.attempt!=Clock::time_point{}&&now>=e.attempt&&now-e.attempt<std::chrono::seconds(2))return;
  e.attempt=now;const auto before=ops.occupant(car,seat);if(!before||*before||ops.scope(car)!=scope)return;
  const uint32_t ped=ops.make(car,seat,who->model);if(ped==0xffffffffu){e.abandoned=true;return;}if(!ped){if(ops.streaming(who->model))e.attempt={};return;}
  const auto pool=ops.proof(ped);const auto after=ops.occupant(car,seat);
  if(!pool.pool||!after||*after!=ped||ops.model(car,ped)!=who->model||ops.scope(car)!=scope||ops.proof(ped)!=pool){e.abandoned=true;return;} // unproven: given up, never deleted, never repeated for this car
  e.pool=pool;e.ped=ped;e.model=who->model;e.serial=who->serial;e.verified=now;
  if(!check(car,seat,e,now,ops)){clear_ped(e);e.abandoned=true;return;}ops.prepare(ped);
  if(!check(car,seat,e,now,ops)){clear_ped(e);e.abandoned=true;}
 }
 // Before the car itself is released or deleted.
 template<class Ops> void leave(uint32_t car,Clock::time_point now,Ops& ops){
  for(auto& s:seats_)if(uint32_t(s.first>>8)==car&&check(car,uint8_t(s.first),s.second,now,ops))ops.drop(s.second.ped);
  forget(car);
 }
};
struct TrafficPassengerRelease{TrafficPassengers& state;uint32_t car;~TrafficPassengerRelease(){state.forget(car);}};
// The driver's operations plus seat-specific reads, birth and pool proof.
template<class Driver,class Occupant,class Make,class Proof> struct TrafficPassengerOps {
 Driver& driver_ops;Occupant occupant_;Make make_;Proof proof_;
 bool natives(){return driver_ops.natives();}uint64_t scope(uint32_t car){return driver_ops.scope(car);}
 bool streaming(uint32_t m){return driver_ops.streaming(m);}uint32_t model(uint32_t car,uint32_t ped){return driver_ops.model(car,ped);}
 std::optional<uint32_t> occupant(uint32_t car,uint8_t seat){return occupant_(car,seat);}
 uint32_t make(uint32_t car,uint8_t seat,uint32_t model){return make_(car,seat,model);}
 EntityPoolLayout proof(uint32_t ped){return proof_(ped);}
 void prepare(uint32_t ped){driver_ops.prepare(ped);}void drop(uint32_t ped){driver_ops.drop(ped);}
};
template<class D,class O,class M,class P> TrafficPassengerOps(D&,O,M,P)->TrafficPassengerOps<D,O,M,P>;
}
