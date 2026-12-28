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
#include <unordered_set>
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
   if(ped&&ped!=0xffffffffu){r.ped=ped;const std::optional<uint32_t> model=person(ped);
    // The seat must still be taken by the very same person after the reads.
    const std::optional<bool> still=free(s);
    if(model&&still&&!*still&&occupant(s)==ped){
     if(*model>0xffffu){r.state=SeatRead::State::Person;r.ped=ped;r.model=*model;}
     else r.state=SeatRead::State::Withheld;
    }}
  }
  out.push_back(r);
 }
 // One person cannot sit twice: then neither seat is known. Keep the
 // private raw observation for the publisher to detect cross-seat conflicts;
 // only confirmed Person rows can ever acquire a wire serial/model.
 for(size_t i=0;i<out.size();++i)for(size_t j=i+1;j<out.size();++j)if(out[i].ped&&out[i].ped==out[j].ped){const auto same=out[i].ped;for(auto& r:out)if(r.ped==same)r={r.seat,SeatRead::State::Unknown,same,0};}
 return out;
}
// A native seat read alone may be stale during a seat transition. Before a
// nonempty seat can be classified as ours, independently check the driver and
// every other passenger seat for the same handle. Unknown/duplicate never
// means empty. A genuinely empty requested seat still requires readable,
// stable driver/capacity (no person is classified from unrelated seats).
// The controllers repeat this observation around their existing model/pool
// proofs before any prepare/drop; this helper does not mutate the engine.
template<class Driver,class Capacity,class Free,class Occupant,class Exists>
std::optional<uint32_t> reciprocal_traffic_seat(uint8_t wanted,Driver driver,Capacity capacity,Free free,Occupant occupant,Exists exists){
 const auto count=capacity();if(count>8||wanted>count)return std::nullopt;
 const auto pilot=driver();if(!pilot||*pilot==0xffffffffu||(*pilot&&!exists(*pilot)))return std::nullopt;
 const auto read_passenger=[&](uint32_t seat)->std::optional<uint32_t>{
  const auto empty=free(seat);if(!empty)return std::nullopt;if(*empty)return 0u;
  const auto ped=occupant(seat);if(!ped||!*ped||*ped==0xffffffffu||!exists(*ped))return std::nullopt;
  const auto still=free(seat);if(!still||*still||occupant(seat)!=ped||!exists(*ped))return std::nullopt;return ped;
 };
 const auto actual=wanted?read_passenger(wanted-1):pilot;if(!actual)return std::nullopt;
 if(*actual){
  if(wanted&&*pilot==*actual)return std::nullopt;
  for(uint32_t s=0;s<count;++s)if(s+1!=wanted){const auto other=read_passenger(s);if(!other||*other==*actual)return std::nullopt;}
 }
 if(capacity()!=count||driver()!=pilot||(wanted&&read_passenger(wanted-1)!=actual)||driver()!=pilot)return std::nullopt;
 return actual;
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
 // Both adapters pass one monotonic timestamp to all move callbacks in a
 // tick. Only new make attempts spend this allowance, not readback/drop or
 // a blocked/unknown seat. A forget/rebind in the same tick cannot buy
 // another make for the same raw car; the set expires at the next timestamp.
 std::optional<Clock::time_point> make_tick_;
 std::unordered_set<uint32_t> made_this_tick_;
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
 template<class Ops> bool matches(uint32_t car,const HostSeat& who,Clock::time_point now,Ops& ops){
  if(!who.seat||who.seat>8||!valid_host_seat(who)||who.state!=host_seat_person)return false;
  const auto it=seats_.find(key(car,who.seat));if(it==seats_.end())return false;
  auto& e=it->second;if(e.scope!=who.vehicle||e.model!=who.model||e.serial!=who.serial)return false;
  if(check(car,who.seat,e,now,ops))return true;clear_ped(e);return false;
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
  if(make_tick_&&now<*make_tick_)return; // reject a reordered allocation tick
  if(!make_tick_||now!=*make_tick_){make_tick_=now;made_this_tick_.clear();}
  if(made_this_tick_.contains(car))return; // pending seat: no new read or backoff
  e.attempt=now;const auto before=ops.occupant(car,seat);if(!before||*before||ops.scope(car)!=scope)return;
  made_this_tick_.insert(car); // consume even if make fails or birth is unproven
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
// A moving car being placed is not proof of its occupants. Both named
// characters and empty local seats must agree with the exact current host
// roster. Absent/withheld/unknown roster evidence never means an empty seat.
// This helper reads only; it cannot spawn, prepare or delete a native object.
template<class D,class P,class Capacity,class DriverRecord,class PassengerRecord>
bool moving_seats_verified(const WorldEntity& e,uint32_t car,Clock::time_point now,TrafficDrivers& drivers,TrafficPassengers& passengers,D& driver_ops,P& passenger_ops,Capacity capacity,DriverRecord driver_record,PassengerRecord passenger_record){
 if(!moving_traffic_record(e)||!e.id||!car||!driver_ops.natives()||!passenger_ops.natives()||driver_ops.scope(car)!=e.id||passenger_ops.scope(car)!=e.id)return false;
 const uint32_t count=capacity(car);if(count>8)return false;
 const auto driver=driver_record(e.id);if(!driver||driver->vehicle!=e.id||!drivers.matches(car,*driver,now,driver_ops))return false;
 std::array<HostSeat,8> expected{};
 for(uint8_t seat=1;seat<=8;++seat){const auto who=passenger_record(e.id,seat);if(!who||who->vehicle!=e.id||who->seat!=seat||who->state!=host_seat_person)return false;if(who->serial){if(seat>count||!valid_host_seat(*who))return false;}else if(who->model)return false;expected[seat-1]=*who;}
 // Repeat the independent readbacks once: a later seat native may change an
 // earlier observation. Actual ownership keeps its existing continuity guard.
 for(unsigned pass=0;pass<2;++pass){
  if(capacity(car)!=count||!drivers.matches(car,*driver,now,driver_ops))return false;
  for(uint8_t seat=1;seat<=count;++seat){const auto& who=expected[seat-1];if(who.serial){if(!passengers.matches(car,who,now,passenger_ops))return false;}else{const auto actual=passenger_ops.occupant(car,seat);if(!actual||*actual!=0)return false;}}
 }
 return capacity(car)==count&&driver_ops.scope(car)==e.id&&passenger_ops.scope(car)==e.id;
}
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
