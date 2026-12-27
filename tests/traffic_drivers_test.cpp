// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <map>
#include <set>
using namespace llmp_native;using namespace std::chrono_literals;
struct Game{std::map<uint32_t,uint32_t> seat;std::set<uint32_t> people;uint32_t next=500;bool ready=true,readable=true,misplace=false;unsigned made=0;
 bool natives()const{return ready;}std::optional<uint32_t> driver(uint32_t c)const{if(!readable)return std::nullopt;const auto i=seat.find(c);return i==seat.end()?0:i->second;}
 uint32_t make(uint32_t c){++made;people.insert(++next);if(!misplace)seat[c]=next;return next;}
 bool ours(uint32_t p)const{return people.count(p);}void drop(uint32_t p){people.erase(p);for(auto& s:seat)if(s.second==p)s.second=0;}};
int main(){
 TrafficDrivers d;Game g;auto now=Clock::now();
 g.ready=false;d.seat(1,now,g);assert(!g.made);g.ready=true;
 d.seat(1,now,g);assert(g.made==1&&d.is(1,g.seat[1])&&d.uses(g.seat[1])&&!d.is(2,g.seat[1])&&!d.is(1,0)&&d.count()==1);
 for(int i=0;i<100;++i)d.seat(1,now+i*100ms,g);assert(g.made==1); // one driver, once
 g.seat[2]=77;g.people.insert(77);d.seat(2,now,g);d.leave(2,g);assert(g.people.count(77)&&g.made==1); // someone else's seat
 g.misplace=true;d.seat(3,now,g);assert(g.made==2&&g.people.size()==2&&!d.count()==false);d.seat(3,now+1s,g);assert(g.made==2);d.seat(3,now+3s,g);assert(g.made==3&&g.people.size()==2); // stray removed, bounded retry
 g.readable=false;d.seat(4,now,g);assert(g.made==3);g.readable=true;
 // A player took the seat meanwhile: the player is never dropped.
 {const auto ours=g.seat[1];g.seat[1]=88;g.people.insert(88);d.leave(1,g);assert(g.people.count(88)&&!d.uses(ours));}
 g.misplace=false;d.seat(5,now,g);const auto p=g.seat[5];d.leave(5,g);assert(!g.people.count(p)&&!d.count());
 std::puts("traffic drivers: one per car, bounded, never a stray or someone else PASS");
}
