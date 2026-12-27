// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <map>
using namespace llmp_native;using namespace std::chrono_literals;
struct Game {std::map<uint32_t,uint32_t> seats;std::map<uint32_t,uint64_t> scopes;std::map<uint32_t,uint32_t> models;std::map<uint32_t,bool> actual_owned;bool ready=true,readable=true,misplace=false;EntityPoolLayout pool{1,2,3,4,5};uint32_t next=100;unsigned made=0,prepared=0,dropped=0,foreign_dropped=0;
 bool natives()const{return ready;}uint64_t scope(uint32_t car)const{auto i=scopes.find(car);return i==scopes.end()?0:i->second;}
 std::optional<uint32_t> driver(uint32_t car)const{if(!readable)return std::nullopt;auto i=seats.find(car);return i==seats.end()?0:i->second;}
 bool loaded=true;bool streaming(uint32_t)const{return !loaded;}
 uint32_t make(uint32_t car,uint32_t model){if(!loaded)return 0;++made;uint32_t h=++next;actual_owned[h]=true;models[h]=model;if(!misplace)seats[car]=h;return h;}
 uint32_t model(uint32_t car,uint32_t h)const{auto i=models.find(h);auto p=actual_owned.find(h);return i!=models.end()&&p!=actual_owned.end()&&driver(car)==h?i->second:0;}
 EntityPoolLayout proof(uint32_t h)const{return models.count(h)?pool:EntityPoolLayout{};}
 void prepare(uint32_t h){assert(actual_owned.at(h));++prepared;}
 void drop(uint32_t h){++dropped;if(!actual_owned.at(h))++foreign_dropped;actual_owned.erase(h);models.erase(h);for(auto& i:seats)if(i.second==h)i.second=0;}
};
int main(){TrafficDrivers d;Game g;auto t=Clock::now();g.scopes={{1,10001},{2,10002},{3,10003},{4,10004},{5,10005},{6,10006}};
 const auto who=[&](uint32_t car){return std::optional<HostSeat>{HostSeat{g.scopes.at(car),1,0x123456u,0}};};
 g.ready=false;d.seat(1,who(1),t,g);assert(!g.made);g.ready=true;d.seat(1,who(1),t,g);auto p=g.seats[1];assert(p&&d.is(1,p,t,g)&&d.uses(p,t,g)&&g.prepared==1);
 for(unsigned i=1;i<=30;++i)d.seat(1,who(1),t+i*100ms,g);t+=3s;assert(g.made==1);
 g.actual_owned.erase(p);g.models.erase(p);g.seats[1]=0;d.seat(1,who(1),t+100ms,g);assert(g.made==2&&!d.uses(p,t+100ms,g));p=g.seats[1];
 g.actual_owned[p]=false;g.models[p]=88;assert(!d.is(1,p,t+110ms,g)&&!d.uses(p,t+110ms,g));d.leave(1,t+111ms,g);assert(!g.dropped&&!g.foreign_dropped&&g.seats[1]==p);
 d.seat(2,who(2),t,g);p=g.seats[2];g.seats[2]=0;assert(!d.uses(p,t+10ms,g));d.seat(2,who(2),t+3s,g);assert(g.seats[2]!=p&&g.actual_owned.count(p)); // ejected, abandon old without deletion
 p=g.seats[2];g.scopes[2]=90002;assert(!d.is(2,p,t+3s+10ms,g));d.leave(2,t+3s+20ms,g);assert(g.actual_owned.count(p)); // reused car scope
 g.misplace=true;const auto before=g.prepared;d.seat(3,who(3),t,g);const auto misplaced=g.next;assert(g.actual_owned.count(misplaced)&&g.prepared==before&&!g.dropped);d.seat(3,who(3),t+4s,g);assert(g.next==misplaced); // unknown/misplaced never mutated
 g.misplace=false;d.seat(4,who(4),t,g);p=g.seats[4];g.readable=false;{TrafficDriverRelease release{d,4};}g.readable=true;assert(!d.uses(p,t+10ms,g)&&g.actual_owned.count(p)); // early release forgets, no blind delete
 d.seat(5,who(5),t,g);p=g.seats[5];assert(!d.is(5,p,t+1s,g));d.leave(5,t+1s,g);assert(g.actual_owned.count(p)); // interrupted continuity loses ownership
 d.seat(6,who(6),t,g);p=g.seats[6];d.leave(6,t+100ms,g);assert(!g.actual_owned.count(p)&&g.dropped==1&&!g.foreign_dropped);
 // Verify the exact AmbientVisuals allocation scope query, not raw car use.
 AmbientVehicleVisuals visual;WorldEntity e{};e.id=1000;e.owner=1;e.kind=WorldVehicle;e.op=WorldSpawn;e.model=model_hash("futo");e.x=10;e.seen=t;Pose actual{10,0,0,0};
 auto tick=[&](auto now){visual.tick(true,1,{e},now,[](const WorldEntity&){return 77u;},[](uint32_t,uint32_t,AmbientVehicleWitness&){return true;},[&](uint32_t,const WorldEntity& frame,AmbientVehicleWitness& witness){actual={frame.x,frame.y,frame.z,frame.heading};return witness.observe_move(actual,actual);},[](uint32_t,uint32_t,const AmbientVehicleWitness&){});};
 tick(t);assert(visual.vehicle_scope(77,e.model,actual)==e.id);assert(!visual.vehicle_scope(77,e.model+1,actual));assert(!visual.vehicle_scope(77,e.model,{100,0,0,0}));
 e.id=1001;visual.members(std::vector<uint64_t>{e.id});e.seen=t+100ms;tick(e.seen);assert(visual.vehicle_scope(77,e.model,actual)==e.id);
 // The host's own person: model as reported, unknown keeps, replaced when the
 // host reports someone else, removed when it reports nobody.
 {TrafficDrivers x;auto now=t+1h;g.scopes[7]=7007;x.seat(7,std::nullopt,now,g);assert(!g.seats[7]);x.seat(7,HostSeat{7007,0,0,0},now,g);assert(!g.seats[7]);
  g.loaded=false;x.seat(7,HostSeat{7007,5,0x123456,0},now,g);assert(!g.seats[7]);g.loaded=true;x.seat(7,HostSeat{7007,5,0x123456,0},now+10ms,g); // streamed in: no two-second wait
  const auto a=g.seats[7];assert(a&&g.models[a]==0x123456);x.seat(7,std::nullopt,now+20ms,g);assert(g.seats[7]==a);
  const auto drops=g.dropped;x.seat(7,HostSeat{7007,6,0x654321,0},now+30ms,g);assert(g.dropped==drops+1);g.seats[7]=0;x.seat(7,HostSeat{7007,6,0x654321,0},now+40ms,g);
  const auto b=g.seats[7];assert(b&&b!=a&&g.models[b]==0x654321);x.seat(7,HostSeat{7007,0,0,0},now+50ms,g);assert(g.dropped==drops+2&&!x.count());}
 {TrafficDrivers recycled;Game scenario;scenario.scopes[8]=8008;const HostSeat person{8008,1,0x123456,0};recycled.seat(8,person,t,scenario);const auto ped=scenario.seats[8];assert(ped);scenario.actual_owned[ped]=false;scenario.pool.objects++;/* actual engine still reports same model, handle, seat */ recycled.seat(8,HostSeat{8008,0,0,0},t+10ms,scenario);assert(!scenario.foreign_dropped&&scenario.models.count(ped));}
 {TrafficDrivers uncertain;Game scenario;scenario.scopes[8]=8008;scenario.scopes[9]=9009;scenario.pool={};uncertain.seat(8,HostSeat{8008,1,0x123456,0},t,scenario);assert(scenario.made==1&&!scenario.prepared);scenario.seats.clear();scenario.pool={1,2,3,4,5};uncertain.seat(8,HostSeat{8008,1,0x123456,0},t+3s,scenario);assert(scenario.made==1);uncertain.seat(9,HostSeat{9009,1,0x123456,0},t+3s,scenario);assert(scenario.made==2&&scenario.prepared==1);}
 std::puts("traffic driver scope/seat/model continuity, recovery, abandonment, safe drop PASS");}
