// SPDX-License-Identifier: GPL-3.0-only
// Actual C++ host and guest clients, actual local Go relay: complete synthetic
// engine-pool cuts published through LLW2. No game process.
#include "../game-adapters/liberty-pro-max/llmp_host_world.h"
#include <cassert>
#include <cstdio>
#include <map>
#include <thread>
using namespace llmp_native;
struct Entity {uint8_t kind;uint32_t model;Pose p;bool eligible=true,readable=true;};
int main(int argc,char** argv){if(argc!=2)return 2;const unsigned port=unsigned(std::strtoul(argv[1],nullptr,10));if(!port||port==27890||port==27891||port>65535)return 2;
 Client host,guest;Pose hp{100,100,5,0},gp{104,100,5,0};
 // Fake engine pools: one byte per slot, as the engine stores them.
 std::map<uint32_t,uint8_t> mem;const uint32_t pvar=0x1000,phdr=0x20000,pflags=0x30000,cvar=0x2000,chdr=0x40000,cflags=0x50000,slots=256;
 std::map<uint32_t,Entity> live; // handle -> entity
 uint32_t car_objects=0x60000;
 auto put32=[&](uint32_t a,uint32_t v){for(int i=0;i<4;++i)mem[a+i]=uint8_t(v>>(8*i));};
 struct PoolSpec {uint32_t var,hdr,fl;uint8_t kind;};
 const PoolSpec pools[]={{pvar,phdr,pflags,WorldPed},{cvar,chdr,cflags,WorldVehicle}};
 auto sync=[&](){for(const auto& [var,hdr,fl,kind]:pools){put32(var,hdr);put32(hdr,kind==WorldVehicle?car_objects:0x60000);put32(hdr+4,fl);put32(hdr+8,slots);put32(hdr+12,0x1000);put32(hdr+16,0);
  uint32_t used=0;for(uint32_t i=0;i<slots;++i)mem[fl+i]=0x81;for(auto& [h,e]:live)if(e.kind==kind){mem[fl+(h>>8)]=uint8_t(h&0x7f);++used;}put32(hdr+20,used);}};
 auto read=[&](uint32_t a,uint8_t* o,uint32_t n){for(uint32_t i=0;i<n;++i){auto it=mem.find(a+i);if(it==mem.end())return false;o[i]=it->second;}return true;};
 EntityPoolReader peds(pvar),cars(cvar);HostWorldPublisher pub;
 const uint32_t me=1<<8|1;live[me]={WorldPed,0x11111111u,hp,false};
 const uint32_t model=0x22222222u,car_model=model_hash("futo");
 for(uint32_t i=0;i<10;++i)live[(10+i)<<8|1]={WorldPed,model,{hp.x+float(i),hp.y+3,5,0}};
 for(uint32_t i=0;i<3;++i)live[(20+i)<<8|1]={WorldVehicle,car_model,{hp.x-float(i)*4,hp.y-6,5,90}};
 sync();
 HostCut last=HostCut::Idle;bool mission=false;
 auto frame=[&](auto now){host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(mission,now);guest.tick(gp,now,"127.0.0.1",port);guest.send_story_sample(false,now);
  last=pub.publish(host,hp,host_world_all,now,
   [&](){return peds.enumerate(read,[&](uint32_t h){return live.count(h)&&live[h].kind==WorldPed;},{me});},
   [&](){return cars.enumerate(read,[&](uint32_t h){return live.count(h)&&live[h].kind==WorldVehicle;},{uint32_t(20<<8|1)});},[&](uint8_t,uint32_t h,WorldEntity& e){const auto& x=live.at(h);if(!x.eligible)return HostRead::Excluded;if(!x.readable)return HostRead::Unreadable;
    e.model=x.model;e.x=x.p.x;e.y=x.p.y;e.z=x.p.z;e.heading=x.p.h;e.flags=x.kind==WorldPed?world_host_visual_ped:0;return HostRead::Eligible;},
   [&](uint8_t kind,const EntityPoolCut& c){return (kind==WorldPed?peds:cars).unchanged(read,c);});};
 auto until=[&](auto predicate,int seconds=6){const auto end=Clock::now()+std::chrono::seconds(seconds);while(Clock::now()<end){auto now=Clock::now();frame(now);if(predicate(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(20));}return false;};
 auto guest_live=[&](uint8_t kind){size_t n=0;for(const auto& e:guest.world_entities)if(e.kind==kind&&e.owner==host.identity()&&e.op!=WorldDespawn)++n;return n;};
 auto guest_has=[&](uint64_t id){const auto* e=guest.world_entity(id);return e&&e->op!=WorldDespawn;};
 assert(until([&](auto now){auto s=guest.host_world_status(now);return s.observation&&s.peds==10&&s.cars==3&&guest_live(WorldPed)==10&&guest_live(WorldVehicle)==3;}));
 assert(last==HostCut::Sent&&pub.stats().live_peds==11&&pub.stats().live_cars==3);
 // Guest receipt reaches only the host, carrying the commit the guest applied (never a newer one).
 // Only records of the guest's own complete, bound snapshot count: a made-up
 // record is ignored, and the guest names the snapshot's own commit.
 assert(until([&](auto now){std::vector<WorldEntity> applied;for(const auto& e:guest.world_entities)if(e.owner==host.identity()&&e.op!=WorldDespawn&&e.kind==WorldPed)applied.push_back(e);
  WorldEntity fake=applied.front();fake.id=(host.identity()&0xffffffff00000000ull)|0xfffffff0u;applied.push_back(fake);guest.send_host_world_receipt(applied,now);
  const auto r=host.host_world_receipts(now);return r.size()==1&&r[0].guest==guest.identity()&&r[0].applied==10&&r[0].eligible==13&&r[0].committed&&int32_t(host.host_world_status(now).committed-r[0].committed)>=0&&int32_t(host.host_world_status(now).committed-r[0].committed)<8;}));
 assert(guest.host_world_receipts().empty()&&!host.send_host_world_receipt({}));
 // The slot is freed in the pool (destroyed or streamed out by the engine). Exactly that record retires.
 auto id_of=[&](Pose p){for(const auto& e:guest.world_entities)if(e.owner==host.identity()&&e.op!=WorldDespawn&&e.x==p.x&&e.y==p.y)return e.id;return uint64_t(0);};
 // The same raw vehicle handles and models in a different engine pool are
 // replacement allocations. Both share complete LLW2 cuts via real UDP:
 // old car IDs must retire, new cars arrive, unchanged peds retain their IDs.
 {std::vector<uint64_t> old_cars;for(uint32_t i=0;i<3;++i){const auto id=id_of(live[(20+i)<<8|1].p);assert(id);old_cars.push_back(id);}
  const auto ped_id=id_of(live[10<<8|1].p);assert(ped_id);
  car_objects+=0x10000;sync();
  assert(until([&](auto now){const auto s=guest.host_world_status(now);if(!s.observation||guest_live(WorldVehicle)!=3||!guest_has(ped_id))return false;
   for(uint32_t i=0;i<3;++i){const auto id=id_of(live[(20+i)<<8|1].p);if(!id||id==old_cars[i]||guest_has(old_cars[i]))return false;}return true;}));}
 const uint64_t killed=id_of(live[11<<8|1].p);assert(killed);
 live.erase(11<<8|1);sync();
 assert(until([&](auto){return !guest_has(killed)&&guest_live(WorldPed)==9;}));assert(pub.stats().left_pool==1&&pub.stats().withdrawn==0);
 // Streaming: still live but leaves the region. Withdrawn, never counted as destroyed.
 const uint64_t walker=id_of(live[12<<8|1].p);assert(walker);live[12<<8|1].p.x+=400;
 assert(until([&](auto){return !guest_has(walker)&&guest_live(WorldPed)==8;}));assert(pub.stats().left_pool==1&&pub.stats().withdrawn==1);
 // Coming back gets a fresh network ID: the relay keeps the old one retired.
 live[12<<8|1].p.x-=400;assert(until([&](auto){return guest_live(WorldPed)==9;}));assert(!guest_has(walker));
 // Slot reused (new generation) by a different person: a new identity too.
 const uint64_t reused=id_of(live[13<<8|1].p);live.erase(13<<8|1);live[13<<8|2]={WorldPed,model,{hp.x+3,hp.y+3,5,0}};sync();
 assert(until([&](auto){return !guest_has(reused)&&guest_live(WorldPed)==9;}));
 // One unreadable entity: nothing is published (no partial cut, no deletions).
 const auto before=guest_live(WorldPed);live[14<<8|1].readable=false;
 assert(until([&](auto){return last==HostCut::EntityUnreadable;}));assert(guest_live(WorldPed)==before);
 live[14<<8|1].readable=true;assert(until([&](auto){return last==HostCut::Sent;}));
 // Pool header that disagrees with live slots: refused, never treated as empty.
 put32(phdr+20,99);assert(until([&](auto){return last==HostCut::PoolRefused;}));sync();
 // Guest reconnect: fresh identity receives the current atomic cut, not history.
 guest.disconnect();assert(until([&](auto now){auto s=guest.host_world_status(now);return s.observation&&guest_live(WorldPed)==9&&guest_live(WorldVehicle)==3;}));
 // Crowded host: more than one LLW2 cut can hold. The region shrinks so that
 // every eligible entity inside it is still in the cut.
 for(uint32_t i=0;i<150;++i)live[(60+(i%190))<<8|3]={WorldPed,model,{hp.x+float(i%15)*3,hp.y+float(i/15)*3,5,0}};
 for(uint32_t i=150;i<190;++i)live.erase((60+i)<<8|3);sync();
 assert(until([&](auto now){auto s=guest.host_world_status(now);return last==HostCut::Sent&&s.observation&&s.peds+s.cars<=host_world_max&&s.peds>60;}));
 {const float r=pub.stats().radius;size_t inside=0;for(const auto& [h,e]:live)if(e.eligible){const float dx=e.p.x-hp.x,dy=e.p.y-hp.y;if(std::sqrt(dx*dx+dy*dy)<=r)++inside;}
  assert(inside<=size_t(pub.stats().peds+pub.stats().cars)&&r<HostWorldPublisher::max_radius);}
 // Host stall longer than the relay lease (lost uploads): the relay retires
 // the cut; the host continues with fresh IDs instead of reviving old ones.
 {std::vector<uint64_t> old;for(const auto& e:guest.world_entities)if(e.owner==host.identity()&&e.op!=WorldDespawn&&e.kind==WorldPed)old.push_back(e.id);
  const auto renewed=pub.stats().renewed;const auto end=Clock::now()+std::chrono::milliseconds(1700);
  while(Clock::now()<end){auto now=Clock::now();host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(false,now);guest.tick(gp,now,"127.0.0.1",port);guest.send_story_sample(false,now);std::this_thread::sleep_for(std::chrono::milliseconds(20));}
  assert(until([&](auto now){auto s=guest.host_world_status(now);return pub.stats().renewed>renewed&&s.observation&&s.peds>60;}));
  for(uint64_t id:old)assert(!guest_has(id));}
 // A guest that stops reporting disappears from the host's receipts.
 assert(until([&](auto now){return host.host_world_receipts(now).empty();}));
 // Mission start: authority ends; relay retires all host cut records.
 mission=true;assert(until([&](auto now){auto s=guest.host_world_status(now);return guest.story(now).active&&!s.observation&&guest_live(WorldPed)==0;}));assert(until([&](auto){return last==HostCut::Idle;}));
 std::puts("Actual C++ host/guest with Go relay: complete pool cut, destruction vs streaming, ID renewal, refusal, reconnect, crowding and mission retirement PASS");
}
