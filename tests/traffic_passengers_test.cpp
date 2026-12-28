// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_traffic_passengers.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <map>
using namespace llmp_native;using namespace std::chrono_literals;using St=SeatRead::State;
struct Game{std::map<uint32_t,uint64_t> scopes;std::map<std::pair<uint32_t,uint8_t>,uint32_t> seats;std::map<uint32_t,uint32_t> people;bool readable=true,loaded=true,misplace=false;EntityPoolLayout pool{1,2,3,4,5};uint32_t next=100;unsigned made=0,prepared=0,dropped=0;
 bool natives(){return true;}uint64_t scope(uint32_t c){return scopes.count(c)?scopes[c]:0;}bool streaming(uint32_t){return !loaded;}
 std::optional<uint32_t> occupant(uint32_t c,uint8_t s){if(!readable)return std::nullopt;const auto i=seats.find({c,s});return i==seats.end()?0:i->second;}
 uint32_t model(uint32_t c,uint32_t p){for(const auto& s:seats)if(s.first.first==c&&s.second==p)return people.count(p)?people[p]:0;return 0;}
 uint32_t make(uint32_t c,uint8_t s,uint32_t m){if(!loaded)return 0;++made;people[++next]=m;if(!misplace)seats[{c,s}]=next;return next;}
 EntityPoolLayout proof(uint32_t ped){return people.count(ped)?pool:EntityPoolLayout{};}
 void prepare(uint32_t){++prepared;}void drop(uint32_t p){++dropped;people.erase(p);for(auto& s:seats)if(s.second==p)s.second=0;}};
static std::pair<uint32_t,uint8_t> at(uint32_t c,uint8_t s){return {c,s};}
// These calls deliberately use the same per-frame time_point emitted by both
// platform move callbacks. No game, extra native reads or seat authority.
struct FairGame:Game {
 std::map<uint32_t,unsigned> calls;
 std::map<std::pair<uint32_t,uint8_t>,unsigned> reads;
 std::map<std::pair<uint32_t,uint8_t>,bool> unknown;
 bool sentinel=false;
 std::optional<uint32_t> occupant(uint32_t c,uint8_t s){
  ++reads[at(c,s)];
  if(unknown[at(c,s)])return std::nullopt;
  return Game::occupant(c,s);
 }
 uint32_t make(uint32_t c,uint8_t s,uint32_t m){++calls[c];if(sentinel)return 0xffffffffu;return Game::make(c,s,m);}
};
static HostSeat rider(uint32_t c,uint8_t s){return {c,c*10+s,0x40000,s,host_seat_person};}
static uint32_t seated(const FairGame& g,uint32_t c,uint8_t s){
 const auto it=g.seats.find(at(c,s));return it==g.seats.end()?0:it->second;
}
static void fairness(){
 const auto now=Clock::now();
 for(const uint32_t cars:{8u,9u})for(bool reverse:{false,true}){
  TrafficPassengers p;FairGame g;
  for(uint32_t c=1;c<=cars;++c)g.scopes[c]=c;
  for(unsigned frame=0;frame<6;++frame){
   const auto before=g.seats;
   g.calls.clear();g.reads.clear();
   const auto t=now+16ms*frame;
   for(uint32_t i=1;i<=cars;++i){const uint32_t c=reverse?cars+1-i:i;for(uint8_t j=1;j<=3;++j){const uint8_t s=reverse?4-j:j;p.seat(c,s,rider(c,s),t,g);}}
   const auto expected=std::min<size_t>(24,static_cast<size_t>(cars)*(frame+1));
   if(p.count()!=expected){std::fprintf(stderr,"fairness baseline: cars=%u reverse=%u frame=%u actual=%zu expected=%zu\n",cars,unsigned(reverse),frame,p.count(),expected);std::abort();}
   for(const auto& [car,n]:g.calls)assert(n<=1);
   for(const auto& [seat,h]:before)if(h)assert(seated(g,seat.first,seat.second)==h);
   assert(!g.dropped&&g.made==p.count()&&g.prepared==p.count());
   if(frame==1)for(uint32_t c=1;c<=cars;++c){unsigned n=0;for(uint8_t s=1;s<=3;++s)n+=seated(g,c,s)!=0;assert(n==2);}
  }
  unsigned full=0,partial=0;
  for(uint32_t c=1;c<=cars;++c){unsigned n=0;for(uint8_t s=1;s<=3;++s)n+=seated(g,c,s)!=0;full+=n==3;partial+=n==2;}
  assert(full==(cars==8?8:6)&&partial==(cars==8?0:3)&&p.count()==24);
  if(cars==9){
   // Full cap is pending, not revocation. After genuine retirement, three
   // partial cars can each take their missing seat, without displacing anyone.
   const uint32_t retired=reverse?cars:1;
   p.leave(retired,now+96ms,g);assert(g.dropped==3&&p.count()==21);
   g.scopes.erase(retired);const auto before=g.seats;g.calls.clear();
   for(uint32_t c=1;c<=cars;++c)if(c!=retired)for(uint8_t seat=1;seat<=3;++seat)p.seat(c,seat,rider(c,seat),now+112ms,g);
   assert(p.count()==24&&g.dropped==3);
   for(const auto& [car,n]:g.calls)assert(n<=1);
   for(const auto& [seat,h]:before)if(h)assert(seated(g,seat.first,seat.second)==h);
  }
 }
 // Unknown/withheld/foreign or locally occupied seat does not consume make;
 // the next eligible seat gets one actual make without new reads.
 {TrafficPassengers p;FairGame g;g.scopes[1]=1;g.unknown[at(1,3)]=true;g.seats[at(1,2)]=500;g.people[500]=0x30000;
  p.seat(1,3,rider(1,3),now,g);p.seat(1,2,rider(1,2),now,g);p.seat(1,1,rider(1,1),now,g);
  assert(g.calls[1]==1&&seated(g,1,1)&&seated(g,1,2)==500&&!seated(g,1,3)&&g.reads[at(1,3)]==1&&g.reads[at(1,2)]==1&&!g.dropped);}
 {TrafficPassengers p;FairGame g;g.scopes[1]=1;
  p.seat(1,3,std::nullopt,now,g);p.seat(1,2,HostSeat{1,0,0,2,host_seat_withheld},now,g);
  p.seat(1,1,rider(1,1),now,g);assert(g.calls[1]==1&&g.reads[at(1,3)]==0&&g.reads[at(1,2)]==0); }
 // The allowance is spent by calling make, even streaming failure (zero),
 // ambiguous failure (sentinel) or positive return without proof.
 for(unsigned fail=0;fail<3;++fail){
  TrafficPassengers p;FairGame g;g.scopes[1]=1;g.scopes[2]=2;
  g.loaded=fail!=0;g.sentinel=fail==1;g.misplace=fail==2;
  p.seat(1,1,rider(1,1),now,g);
  g.loaded=true;g.sentinel=false;g.misplace=false;
  p.seat(1,2,rider(1,2),now,g);assert(g.calls[1]==1&&g.reads[at(1,2)]==0&&!p.count());
  p.seat(2,1,rider(2,1),now,g);assert(g.calls[2]==1&&p.count()==1);
  p.seat(1,2,rider(1,2),now+16ms,g);assert(g.calls[1]==2&&p.count()==2);
 }
 // A successful make defers other seats without spending their backoff.
 {TrafficPassengers p;FairGame g;g.scopes[1]=1;
  p.seat(1,1,rider(1,1),now,g);p.seat(1,2,rider(1,2),now,g);
  assert(g.calls[1]==1&&g.reads[at(1,2)]==0&&p.count()==1);
  p.seat(1,2,rider(1,2),now+16ms,g);assert(g.calls[1]==2&&p.count()==2);}
 // Existing verified occupant is still checked/dropped after the same
 // vehicle consumed its new make allowance, and is never displaced by cap.
 {TrafficPassengers p;FairGame g;g.scopes[1]=1;
  p.seat(1,2,rider(1,2),now,g);const auto old=seated(g,1,2);
  p.seat(1,1,rider(1,1),now+16ms,g);p.seat(1,2,HostSeat{1,0,0,2,0},now+16ms,g);
  assert(g.dropped==1&&!g.people.count(old)&&p.count()==1&&g.calls[1]==2);}
 // Relinquish/rebind bookkeeping cannot buy another make in the same frame.
 // No claim or cleanup of physically abandoned entities.
 {TrafficPassengers p;FairGame g;g.scopes[1]=1;
  p.seat(1,1,rider(1,1),now,g);const auto old=seated(g,1,1);p.forget(1);
  g.scopes[1]=10;p.seat(1,2,rider(10,2),now,g);
  assert(g.calls[1]==1&&g.people.count(old)&&!g.dropped&&!p.count());
  p.seat(1,2,rider(10,2),now+16ms,g);assert(g.calls[1]==2&&p.count()==1);}
 // An out-of-order timestamp cannot clear an already-spent allowance.
 {TrafficPassengers p;FairGame g;g.scopes[1]=1;
  p.seat(1,1,rider(1,1),now+16ms,g);p.seat(1,2,rider(1,2),now,g);p.seat(1,2,rider(1,2),now+16ms,g);
  assert(g.calls[1]==1);p.seat(1,2,rider(1,2),now+32ms,g);assert(g.calls[1]==2);}
 std::puts("traffic passenger fairness: 8x3 and 9x3 both visit orders, bounded make attempts, unknown/foreign and stale proof unchanged PASS");
}
int main(){
 fairness();

 // Host: every seat, and the native for "who" never on an empty one.
 {std::map<uint32_t,uint32_t> in{{0,70},{2,72},{3,73},{5,0}};unsigned asked=0;
  const auto free=[&](uint32_t s)->std::optional<bool>{if(s==4)return std::nullopt;return !in.count(s);};
  const auto who=[&](uint32_t s){assert(in.count(s));++asked;return in.at(s);};
  const auto person=[](uint32_t p)->std::optional<uint32_t>{if(p==70)return 0x111111u;if(p==72)return 0u;return std::nullopt;};
  const auto r=read_passengers(8,free,who,person);assert(r&&r->size()==5&&asked);
  assert((*r)[0].seat==1&&(*r)[0].state==St::Person&&(*r)[0].ped==70&&(*r)[0].model==0x111111u);
  assert((*r)[1].seat==3&&(*r)[1].state==St::Withheld&&(*r)[1].ped==72);          // there, but not ours to show
  assert((*r)[2].seat==4&&(*r)[2].state==St::Unknown&&(*r)[2].ped==73&&(*r)[3].seat==5&&(*r)[3].state==St::Unknown&&(*r)[4].seat==6&&(*r)[4].state==St::Unknown);
  assert(!read_passengers(9,free,who,person)&&!read_passengers(0xffffffffu,free,who,person)&&read_passengers(0,free,who,person)->empty());
  // Changes under the read, and one handle in two seats, are not known seats.
  uint32_t turn=50;const auto swap=read_passengers(1,[](uint32_t)->std::optional<bool>{return false;},[&](uint32_t){return ++turn;},[](uint32_t)->std::optional<uint32_t>{return 0x111111u;});
  assert(swap->at(0).state==St::Unknown);
  const auto twin=read_passengers(3,[](uint32_t s)->std::optional<bool>{return s==1;},[](uint32_t){return 60u;},[](uint32_t)->std::optional<uint32_t>{return 0x111111u;});
  assert(twin->size()==2&&twin->at(0).state==St::Unknown&&twin->at(1).state==St::Unknown&&twin->at(0).ped==60&&twin->at(1).ped==60);}
 // Wire: states cannot be confused with people.
 {assert(valid_host_seat({5,1,0x20000,3,host_seat_person})&&valid_host_seat({5,0,0,3,host_seat_withheld})&&valid_host_seat({5,0,0,host_seat_all_passengers,host_seat_unknown})&&valid_host_seat({5,0,0,host_seat_all_passengers,host_seat_complete}));
  for(const HostSeat& bad:{HostSeat{5,0,0,3,0},HostSeat{5,1,0x20000,3,1},HostSeat{5,1,0x20000,15,0},HostSeat{5,0,0,15,1},HostSeat{5,0,0,0,2},HostSeat{5,0,0,3,4},HostSeat{5,0,0,3,3},HostSeat{5,1,0x20000,15,3},HostSeat{0,1,0x20000,3,0}})assert(!valid_host_seat(bad));}
 // Guest.
 TrafficPassengers p;Game g;auto t=Clock::now();g.scopes[1]=1001;g.scopes[2]=1002;const HostSeat a{1001,1,0x20001,1,0},b{1001,2,0x20002,1,0},nobody{1001,0,0,1,0},held{1001,0,0,1,host_seat_withheld};
 const HostSeat a2{1002,1,0x20001,1,0};
 p.seat(1,1,std::nullopt,t,g);p.seat(1,1,nobody,t,g);p.seat(1,1,held,t,g);assert(!g.made&&!p.count()); // nobody invented
 g.loaded=false;p.seat(1,1,a,t,g);g.loaded=true;p.seat(1,1,a,t+10ms,g);const auto first=g.seats[at(1,1)];assert(first&&g.people[first]==0x20001&&g.prepared==1);
 assert(p.is(1,1,first,t+20ms,g)&&!p.is(1,2,first,t+20ms,g)&&!p.is(2,1,first,t+20ms,g)&&p.uses(first,t+20ms,g)&&!p.uses(999,t+20ms,g));
 p.seat(1,1,std::nullopt,t+30ms,g);assert(g.seats[at(1,1)]==first);                    // unknown keeps
 p.seat(1,2,b,t+30ms,g);assert(!g.seats.count(at(1,2)));                               // a record for another seat
 p.seat(1,1,b,t+40ms,g);assert(g.dropped==1&&!g.seats[at(1,1)]);p.seat(1,1,b,t+50ms,g);assert(g.people[g.seats[at(1,1)]]==0x20002); // someone else
 p.seat(1,1,held,t+60ms,g);assert(g.dropped==2&&!p.count());
 // A player or anyone else in that seat is never replaced or removed.
 g.seats[at(2,1)]=500;g.people[500]=0x30000;p.seat(2,1,a2,t,g);p.leave(2,t,g);assert(g.people.count(500)&&g.dropped==2);
 g.seats[at(2,1)]=0;p.seat(2,1,a2,t+3s,g);const auto ours=g.seats[at(2,1)];g.seats[at(2,1)]=501;g.people[501]=0x30000;p.seat(2,1,HostSeat{1002,0,0,1,0},t+3010ms,g);p.leave(2,t+3020ms,g);assert(g.people.count(501)&&g.people.count(ours)&&g.dropped==2);
 // Reused car handle, interrupted continuity, misplaced allocation: given up.
 g.seats.clear();p.seat(1,1,a,t+5s,g);{const auto x=g.seats[at(1,1)];g.scopes[1]=1009;assert(!p.is(1,1,x,t+5010ms,g));p.leave(1,t+5020ms,g);assert(g.people.count(x));g.scopes[1]=1001;}
 g.seats.clear();p.seat(1,1,a,t+6s,g);{const auto x=g.seats[at(1,1)];p.leave(1,t+7s,g);assert(g.people.count(x)&&g.dropped==2);}
 g.seats.clear();g.misplace=true;{const auto n=g.prepared;p.seat(1,1,a,t+8s,g);assert(!p.count()&&g.prepared==n);}g.misplace=false;
 g.readable=false;{const auto n=g.made;p.seat(1,1,a,t+20s,g);assert(g.made==n);}g.readable=true;
 // Bounded over all vehicles; leaving cleans exactly our own.
 TrafficPassengers many;many.limit=5;g.seats.clear();for(uint32_t c=10;c<20;++c){g.scopes[c]=c;for(uint8_t s=1;s<=3;++s)many.seat(c,s,HostSeat{c,c*10+s,0x40000,s,0},t+30s,g);}assert(many.count()==5);
 // The first tick now distributes the five places to five distinct cars.
 {const auto n=g.dropped;many.leave(10,t+30010ms,g);assert(g.dropped==n+1&&many.count()==4);}
 // The raw slot can repeat across a pool replacement. The old witness may
 // not delete or classify a foreign person even at the same car/seat/model.
 {TrafficPassengers recycled;Game scenario;scenario.scopes[1]=1001;recycled.seat(1,1,a,t,scenario);const auto ped=scenario.seats[at(1,1)];assert(ped);scenario.pool.objects++;recycled.seat(1,1,nobody,t+10ms,scenario);assert(scenario.people.count(ped)&&scenario.dropped==0&&!recycled.uses(ped,t+20ms,scenario));recycled.seat(1,1,a,t+3s,scenario);assert(scenario.made==1);}
 {TrafficPassengers uncertain;Game scenario;scenario.scopes[1]=1001;uncertain.seat(1,1,a,t,scenario);const auto ped=scenario.seats[at(1,1)];scenario.pool={};uncertain.leave(1,t+10ms,scenario);assert(scenario.people.count(ped)&&!scenario.dropped);}
 {TrafficPassengers uncertain;Game scenario;scenario.scopes[1]=1001;scenario.pool={};uncertain.seat(1,1,a,t,scenario);assert(scenario.made==1&&!scenario.prepared);scenario.seats.clear();scenario.pool={1,2,3,4,5};uncertain.seat(1,1,a,t+3s,scenario);assert(scenario.made==1);scenario.scopes[2]=1002;uncertain.seat(2,1,a2,t+3s,scenario);assert(scenario.made==2&&scenario.prepared==1);}
 std::puts("traffic passengers: full seat read, states, exact person, unknown kept, foreign untouched, bounded PASS");
}
