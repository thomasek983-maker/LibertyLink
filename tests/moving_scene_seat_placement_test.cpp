// SPDX-License-Identifier: GPL-3.0-only
// Actual live replica/seat state machines with fake read-only native evidence.
#include "../game-adapters/liberty-pro-max/llmp_host_world.h"
#undef NDEBUG
#include <cassert>
#include <map>
using namespace llmp_native;using namespace std::chrono_literals;
struct Game{
 uint32_t count=2,next=100,driver_handle=0;uint64_t id=100;bool loaded=true,known=true;unsigned creates=0,drops=0,prepares=0;
 EntityPoolLayout pool{1,2,3,4,5};std::array<uint32_t,9> seats{};std::map<uint32_t,uint32_t> models;
 bool natives(){return true;}uint64_t scope(uint32_t car){return car==1?id:0;}bool streaming(uint32_t){return !loaded;}
 std::optional<uint32_t> driver(uint32_t){return known?std::optional<uint32_t>{driver_handle}:std::nullopt;}
 std::optional<uint32_t> occupant(uint32_t,uint8_t seat){return known?std::optional<uint32_t>{seats.at(seat)}:std::nullopt;}
 uint32_t model(uint32_t,uint32_t ped){const auto i=models.find(ped);return i==models.end()?0:i->second;}
 EntityPoolLayout proof(uint32_t ped){return models.count(ped)?pool:EntityPoolLayout{};}
 uint32_t make(uint32_t,uint32_t m){if(!loaded)return 0;driver_handle=++next;models[next]=m;++creates;return next;}
 uint32_t make(uint32_t,uint8_t seat,uint32_t m){if(!loaded)return 0;seats[seat]=++next;models[next]=m;++creates;return next;}
 void prepare(uint32_t){++prepares;}void drop(uint32_t ped){++drops;models.erase(ped);if(driver_handle==ped)driver_handle=0;for(auto& s:seats)if(s==ped)s=0;}
};
int main(){
#ifdef _WIN32
 assert(_putenv_s("LLMP_SYNC_MOVING_TRAFFIC","1")==0);
 assert(_putenv_s("LLMP_SYNC_MOVING_TRAFFIC_VISUAL_TEST","1")==0);
#else
 assert(setenv("LLMP_SYNC_MOVING_TRAFFIC","1",1)==0);
 assert(setenv("LLMP_SYNC_MOVING_TRAFFIC_VISUAL_TEST","1",1)==0);
#endif
 auto now=Clock::now();WorldEntity e{};e.id=100;e.owner=9;e.kind=WorldVehicle;e.op=WorldSpawn;e.flags=world_host_moving_vehicle;e.model=car_hash(1);e.x=10;e.seen=now;
 AmbientVehicleVisuals visual;visual.tick(true,9,{e},now,[](const WorldEntity&){return 1u;},[](uint32_t,uint32_t,AmbientVehicleWitness&){return true;},[](uint32_t,const WorldEntity& a,AmbientVehicleWitness& w){Pose p{a.x,a.y,a.z,a.heading};return w.observe_move(p,p);},[](uint32_t,uint32_t,const AmbientVehicleWitness&){});
 GuestPopulationProof p{};p.guest=p.playable=p.host_fresh=p.wanted_clear=true;HostWorldCoverage c{};c.flags=host_world_all;c.commit=1;c.region.commit=1;c.region.inc=2;c.region.epoch=3;c.region.radius=100;c.region.host=9;c.records={e};p.cover=c;p.proven=visual.verified_records();assert(p.proven.size()==1&&visual.verified_vehicle_handle(e.id)==1);
 GuestPopulation pop;assert(!pop.complete(p)); // baseline incorrectly credited the moving car alone
 TrafficDrivers drivers;TrafficPassengers passengers;Game game;std::optional<HostSeat> driver=HostSeat{100,10,0x123456,0,0};std::array<std::optional<HostSeat>,9> roster{};for(uint8_t seat=1;seat<=8;++seat)roster[seat]=HostSeat{100,0,0,seat,0};roster[1]=HostSeat{100,11,0x234567,1,0};
 const auto current=[&](){return moving_seats_verified(e,visual.verified_vehicle_handle(e.id),now,drivers,passengers,game,game,[&](uint32_t){return game.count;},[&](uint64_t){return driver;},[&](uint64_t,uint8_t seat){return roster[seat];});};
 // The seat controllers genuinely create/verify exact named models only when loaded.
 game.loaded=false;drivers.seat(1,driver,now,game);passengers.seat(1,1,roster[1],now,game);assert(!current()&&!game.creates);
 game.loaded=true;now+=10ms;drivers.seat(1,driver,now,game);assert(!current()&&game.creates==1);passengers.seat(1,1,roster[1],now,game);assert(current()&&game.creates==2);
 const auto creates=game.creates,drops=game.drops,prepares=game.prepares;
 // A same-model changed serial, stale/unknown roster or withheld person never counts.
 auto d=driver;driver->serial++;assert(!current());driver=d;
 auto r=roster[1];roster[1]->serial++;assert(!current());roster[1]=r;
 r=roster[2];roster[2].reset();assert(!current());roster[2]=HostSeat{100,0,0,2,host_seat_withheld};assert(!current());roster[2]=r;
 // Host occupant beyond guest capacity, native unknown, or unexpected local occupant.
 r=roster[3];roster[3]=HostSeat{100,12,0x345678,3,0};assert(!current());roster[3]=r;
 game.known=false;assert(!current());game.known=true;
 // Unknown observation loses ownership; use a fresh, independent car allocation for the next positive tests.
 TrafficDrivers d2;TrafficPassengers p2;Game g2;d2.seat(1,driver,now,g2);p2.seat(1,1,roster[1],now,g2);
 auto observed=[&](){return moving_seats_verified(e,1,now,d2,p2,g2,g2,[&](uint32_t){return g2.count;},[&](uint64_t){return driver;},[&](uint64_t,uint8_t seat){return roster[seat];});};
 g2.seats[2]=900;assert(!observed());g2.seats[2]=0;assert(observed());g2.pool.objects++;assert(!observed());
 assert(game.creates==creates&&game.drops==drops&&game.prepares==prepares); // proof readbacks never mutate natives
 // Pose+same-cut seats are sufficient, but a new/stale commit is not. Current
 // known missing seats end density suppression immediately, not after hold.
 p.moving_seats={{100,9,2,3,1}};assert(pop.complete(p)&&pop.wanted(p,now));float density=1;pop.finish(true,now,[&](float value){density=value;return true;});assert(density==0);
 p.cover->commit=p.cover->region.commit=2;assert(!pop.complete(p)&&!pop.wanted(p,now+1ms));pop.finish(false,now+1ms,[&](float value){density=value;return true;});assert(density==1);
 p.moving_seats={{100,9,2,3,2}};assert(pop.complete(p));p.moving_seats.front().epoch=4;assert(!pop.complete(p));
 // A moving car outside the local neighbourhood does not block legitimate completion.
 p.cover->records[0].x=61;p.proven.clear();assert(pop.complete(p));
 std::puts("moving scene: actual car placement alone rejected; exact current named and empty seats, no unconfirmed thinning, cut changes restore PASS");
}
