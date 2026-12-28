// SPDX-License-Identifier: GPL-3.0-only
// Occupied ambient cars are prioritized, but selection alone grants no native
// mutation authority. Synthetic callbacks/relay only, no game or network.
#include "../game-adapters/liberty-pro-max/llmp_host_world.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <map>
#include <string_view>
using namespace llmp_native;
using namespace std::chrono_literals;

struct Relay {
 uint64_t own=0x1234000000000001ull;uint32_t next=1,upload=0;
 HostStoryState host{own,3,false,{}};HostWorldObservation status{own,7,own,3};
 std::vector<WorldEntity> sent;HostWorldRegion region{};std::vector<HostSeat> seats;
 uint64_t identity()const{return own;}
 bool connected(Clock::time_point)const{return true;}
 HostStoryState story(Clock::time_point)const{return host;}
 HostWorldObservation host_world_status(Clock::time_point)const{return status;}
 uint64_t reserve_entity_id(){return (own&0xffffffff00000000ull)|next++;}
 void host_seats(std::vector<HostSeat> value){seats=std::move(value);}
 bool send_host_world(uint16_t,const std::vector<WorldEntity>& r,Clock::time_point,const HostWorldRegion& g){sent=r;region=g;status.observation=true;status.committed=++upload;return true;}
 uint32_t host_world_upload_sequence()const{return upload;}
};
static EntityPoolCut pool(bool ped,const std::vector<uint32_t>& handles){
 EntityPoolCut c;c.failure=PoolFailure::None;c.pool=ped?0x10000:0x40000;c.objects=c.pool+0x10000;c.flags=c.pool+0x20000;c.count=256;c.entry=256;c.handles=handles;c.used=uint32_t(handles.size());return c;
}
static void host_priority(bool mixed=false){
 Relay c;HostWorldPublisher pub;auto now=Clock::now();
 const uint32_t driver=0x101,moving=0x7101,far_car=0x7201;
 std::vector<uint32_t> cars,peds{driver};if(mixed)peds.insert(peds.end(),{0x201,0x301});
 for(uint32_t i=1;i<=112;++i)cars.push_back((i<<8)|1);
 cars.push_back(moving);cars.push_back(far_car);
 auto pc=[&](){return pool(true,peds);};
 auto cc=[&](){return pool(false,cars);};
 // Driver belongs to the settled ped cut; it is excluded only as a walking
 // pedestrian, not omitted once named in the exact seat roster.
 auto rd=[&](uint8_t kind,uint32_t h,WorldEntity& e){
  if(kind==WorldPed){
   e.model=0x123456u;e.seen=now;
   if(h==driver){e.x=55;return HostRead::Excluded;}
   e.flags=world_host_visual_ped;e.x=h==0x201?1.f:70.f;
   if(h==0x301){e.state=ped_vitality_alive_source;e.health=100;}
   return HostRead::Eligible;
  }
  e.model=model_hash("futo");e.x=h==moving?55.f:h==far_car?111.f:float(h>>8)*.4f;
  if(h==moving||h==far_car){e.flags=world_host_moving_vehicle;if(h==moving)pub.driver(h,driver,0x123456u);pub.passengers(h,std::vector<SeatRead>{});}
  return HostRead::Eligible;
 };
 auto same=[](uint8_t,const EntityPoolCut&){return true;};
 assert(pub.publish(c,Pose{},host_world_all,now,pc,cc,rd,same)==HostCut::Sent);
 auto count=std::count_if(c.sent.begin(),c.sent.end(),moving_traffic_record);
 std::fprintf(stderr,"host overflow: records=%zu moving=%td radius=%.2f omitted=%u\n",c.sent.size(),count,c.region.radius,unsigned(c.region.omitted));
 assert(count==1&&c.sent.size()==84&&c.region.radius>=55&&c.region.radius<=HostWorldPublisher::max_radius);
 assert(std::none_of(c.sent.begin(),c.sent.end(),[](auto& e){return e.x>HostWorldPublisher::max_radius;}));
 // 113 eligible cars inside declared radius, 84 records. Exact single
 // omission count per skipped entity, no invented name for outside car.
 if(mixed){
  // The near ordinary on-foot ped survives the vehicle-priority swap. A far
  // tagged vitality observation was already omitted for unverified effects;
  // it must not be double-counted when skipped by the sparse selection.
  assert(std::count_if(c.sent.begin(),c.sent.end(),[](auto& e){return e.kind==WorldPed&&e.x==1.f;})==1);
  assert(c.region.omitted==31&&pub.stats().omitted==31&&pub.stats().outside_cars==30&&pub.stats().outside_peds==1);
 }else assert(c.region.omitted==29&&pub.stats().omitted==29&&pub.stats().outside_cars==29);
 auto car=std::find_if(c.sent.begin(),c.sent.end(),moving_traffic_record);
 assert(car->x==55.f&&c.seats.size()==2&&c.seats[0].vehicle==car->id&&c.seats[0].model==0x123456u&&c.seats[1].state==host_seat_complete);
 auto id=car->id;
 now+=200ms;assert(pub.publish(c,Pose{},host_world_all,now,pc,cc,rd,same)==HostCut::Sent);
 assert(std::any_of(c.sent.begin(),c.sent.end(),[&](const auto& e){return e.id==id&&moving_traffic_record(e);}));
 // Even if already thinned, present sparse cut revokes the proof immediately;
 // cleaner's complete scene requirement is also false.
 GuestPopulation guest;GuestPopulationProof proof{};
 proof.guest=proof.playable=proof.wanted_clear=proof.host_fresh=true;
 HostWorldCoverage cover{};cover.flags=host_world_all;cover.region.radius=110.f;proof.cover=cover;
 assert(guest.wanted(proof,now));guest.finish(true,now,[](float x){return x==0.f;});assert(guest.thinned());
 cover.region=c.region;cover.records=c.sent;proof.proven=c.sent;proof.cover=cover;
 assert(!guest.complete(proof)&&guest.verdict(proof).block==MirrorBlock::HostLeftOut&&!guest.wanted(proof,now));
 guest.finish(false,now,[](float x){return x==1.f;});assert(!guest.thinned());
}
static void margin_scope(){
 Relay c;HostWorldPublisher pub;auto now=Clock::now();
 std::vector<uint32_t> cars;for(uint32_t i=1;i<=100;++i)cars.push_back((i<<8)|1);
 auto no=[](){return EntityPoolCut{};};auto cc=[&](){return pool(false,cars);};
 auto same=[](uint8_t,const EntityPoolCut&){return true;};
 bool overflow=false;
 auto read=[&](uint8_t,uint32_t h,WorldEntity& e){e.model=model_hash("futo");e.x=overflow?(h>>8<=100?120.f:10.f):100.f;return HostRead::Eligible;};
 assert(pub.publish(c,Pose{},host_world_vehicles,now,no,cc,read,same)==HostCut::Sent&&c.sent.size()==100);
 // Previously selected cars can remain within the ordinary exit margin.
 auto old=c.sent.front().id;overflow=true;now+=200ms;
 assert(pub.publish(c,Pose{},host_world_vehicles,now,no,cc,read,same)==HostCut::Sent&&c.sent.size()==100&&c.sent.front().id==old&&c.region.radius==110.f);
 // Overfull margin is dropped. It must not extend the declared core
 // radius to the 85th candidate in that margin.
 for(uint32_t i=101;i<=120;++i)cars.push_back((i<<8)|1);
 now+=200ms;assert(pub.publish(c,Pose{},host_world_vehicles,now,no,cc,read,same)==HostCut::Sent);
 assert(c.sent.size()==20&&c.region.radius==110.f&&!c.region.omitted&&std::none_of(c.sent.begin(),c.sent.end(),[](auto& e){return e.x>110.f;}));
}
struct Guest {
 AmbientVehicleVisuals visual;AmbientVehicleAllocations allocations;
 AmbientVehicleSource source{2,3,7,1};
 Clock::time_point now=Clock::now();
 std::map<uint32_t,WorldEntity> owned;
 unsigned slot=1,created=0,released=0,deleted=0,max_owned=0,cap;
 bool fail_new=false,unknown_new=false;uint64_t deny_id=0;
 std::vector<std::pair<Clock::time_point,uint64_t>> attempts;std::vector<uint64_t> released_ids;
 explicit Guest(unsigned n):cap(n){visual.capacity(cap);visual.focus(Pose{});}
 WorldEntity record(uint64_t id,float x,bool moving=false)const{
  WorldEntity e{};e.id=id;e.owner=source.host;e.kind=WorldVehicle;e.op=WorldSpawn;e.flags=moving?world_host_moving_vehicle:0;e.model=model_hash("futo");e.x=x;e.seen=now;return e;
 }
 EntityPoolCut cut(){std::vector<uint32_t> handles{0x101};for(auto& [h,_]:owned)handles.push_back(h);return pool(false,handles);}
 Pose pos(uint32_t h)const{auto& e=owned.at(h);return {e.x,e.y,e.z,e.heading};}
 bool read(uint32_t h,uint32_t model,AmbientVehicleWitness& w){
  return owned.count(h)&&allocations.verify(h,model,cut(),now)&&!(unknown_new&&owned.at(h).id==deny_id)&&w.matches(pos(h));
 }
 bool has(uint64_t id)const{auto ids=visual.live_ids();return std::find(ids.begin(),ids.end(),id)!=ids.end();}
 void fill_ledger(){
  // Uncertain previous allocations are retained in the actual hard64 ledger.
  while(allocations.room()){
   auto e=record(10000+slot,0);auto before=cut();auto h=(++slot<<8)|1;owned[h]=e;
   assert(allocations.birth(e.id,h,e.model,before,cut(),now));allocations.abandon(h);
  }
  assert(allocations.tracked()==64&&owned.size()==64);
 }
 void step(std::vector<WorldEntity> world,bool fresh=true,bool current=true,bool membership=true,std::chrono::milliseconds dt=16ms){
  now+=dt;allocations.prune(cut());
  source.current.clear();std::vector<uint64_t> ids;
  for(auto& e:world){if(fresh)e.seen=now;ids.push_back(e.id);}
  std::sort(ids.begin(),ids.end());if(current)source.current=ids;source.members=membership?std::optional{ids}:std::nullopt;
  visual.vehicle_source(source);
  auto create=[&](const WorldEntity& e)->AmbientVehicleAllocation{
   attempts.push_back({now,e.id});
   if(!allocations.room()||allocations.blocked(e.id)||(fail_new&&e.id==deny_id))return {};
   auto before=cut();auto h=(++slot<<8)|1;owned[h]=e;++created;
   assert(allocations.birth(e.id,h,e.model,before,cut(),now));max_owned=std::max<unsigned>(max_owned,owned.size());
   assert(allocations.tracked()<=64&&owned.size()<=64);
   return {h,false};
  };
  auto usable=[&](uint32_t h,uint32_t model,AmbientVehicleWitness& w){return read(h,model,w);};
  auto move=[&](uint32_t h,const WorldEntity& e,AmbientVehicleWitness& w){if(!read(h,e.model,w))return false;owned[h]=e;return w.observe_move({e.x,e.y,e.z,e.heading},pos(h));};
  auto release=[&](uint32_t h,uint32_t model,const AmbientVehicleWitness& w){
   ++released;if(owned.count(h))released_ids.push_back(owned.at(h).id);AmbientVehicleReleaseGuard guard{allocations,h};
   if(!owned.count(h)||!allocations.verify(h,model,cut(),now)||(unknown_new&&owned.at(h).id==deny_id)||!w.matches(pos(h)))return;
   owned.erase(h);++deleted;
  };
  auto abandon=[&](uint32_t h){allocations.abandon(h);};
  visual.tick(true,source.host,world,now,create,usable,move,release,abandon);
  assert(visual.stats().live<=cap&&allocations.tracked()<=64&&owned.size()<=64);
 }
};
static std::vector<WorldEntity> parked(Guest& g,unsigned n){std::vector<WorldEntity> v;for(unsigned i=0;i<n;++i)v.push_back(g.record(1000+i,5.f+float(i)));return v;}
static void enables(){
#ifdef _WIN32
 _putenv_s("LLMP_SYNC_MOVING_TRAFFIC","1");_putenv_s("LLMP_SYNC_MOVING_TRAFFIC_VISUAL_TEST","1");
#else
 setenv("LLMP_SYNC_MOVING_TRAFFIC","1",1);setenv("LLMP_SYNC_MOVING_TRAFFIC_VISUAL_TEST","1",1);
#endif
}
static void r2a(unsigned cap){
 Guest g(cap);auto w=parked(g,cap);g.step(w);assert(g.created==cap&&g.visual.stats().live==cap);
 w.push_back(g.record(2000,40,true));
 for(int i=0;i<12;++i)g.step(w);assert(g.released==0); // <200ms preference
 for(int i=0;i<70;++i)g.step(w);
 std::fprintf(stderr,"guest cap %u: occupied=%d released=%u\n",cap,int(g.has(2000)),g.released);
 assert(g.has(2000)&&g.created==cap+1&&g.released==1&&g.deleted==1&&g.max_owned==cap+1&&g.owned.size()==cap);
 assert(!g.has(1000+cap-1)); // only farthest lower-class replica sacrificed
}
static void r2c(){
 Guest g(32);auto w=parked(g,31);w.push_back(g.record(2000,50,true));g.step(w);assert(g.has(2000));
 w.push_back(g.record(3000,10));for(int i=0;i<100;++i)g.step(w);
 std::fprintf(stderr,"guest retained occupied=%d nearer empty=%d\n",int(g.has(2000)),int(g.has(3000)));
 assert(g.has(2000)&&g.has(3000)&&!g.has(1030)&&g.released==1&&g.created==33);
}
static void bounded(){
 // Missing source/receipt must never let a moving flag displace anything.
 {Guest g(1);auto w=parked(g,1);g.step(w);w.push_back(g.record(2000,40,true));
  for(int i=0;i<25;++i)g.step(w,true,false,false);assert(g.created==1&&g.released==0&&g.owned.size()==1);
  // Current source but repeated old sample must not authorize a swap.
  auto stale=g.now;for(auto& e:w)e.seen=stale;
  for(int i=0;i<15;++i)g.step(w,false);assert(g.created==1&&g.released==0);
  for(int i=0;i<20;++i)g.step(w);assert(g.has(2000)&&g.released==1);
 }
 // Failure and physical limit preserve current record; no pre-release.
 {Guest g(1);auto w=parked(g,1);g.step(w);w.push_back(g.record(2000,40,true));
  g.fail_new=true;g.deny_id=2000;
  for(int i=0;i<60;++i)g.step(w);
  assert(g.has(1000)&&g.created==1&&g.deleted==0&&g.released==0);
  assert(std::count_if(g.attempts.begin(),g.attempts.end(),[](const auto& a){return a.second==2000;})>0);
  g.fail_new=false;g.fill_ledger();
  for(int i=0;i<100;++i)g.step(w);
  assert(g.has(1000)&&g.created==1&&g.released==0&&g.owned.size()==64&&g.allocations.tracked()==64);
 }
 // A native allocation whose local proof fails is not replacement credit.
 // Its proving-release attempt must never release the old occupant, and the
 // uncertain new ID is not allocated again while the ledger retains it.
 {Guest g(1);auto w=parked(g,1);g.step(w);w.push_back(g.record(2000,40,true));
  g.unknown_new=true;g.deny_id=2000;
  for(int i=0;i<60;++i)g.step(w);
  assert(g.has(1000)&&!g.has(2000)&&g.created==2&&g.deleted==0&&g.released_ids==std::vector<uint64_t>{2000}&&g.owned.size()==2);
 }
 // All candidates equal priority: retain original 20m hysteresis and
 // at-most-one successful probe per 250ms after new-sample dwell.
 {Guest g(3);std::vector<WorldEntity> w;for(unsigned i=0;i<3;++i)w.push_back(g.record(1000+i,50+i,true));g.step(w);
  w.push_back(g.record(2000,40,true));for(unsigned i=0;i<50;++i)g.step(w);assert(g.released==0);
  for(unsigned i=0;i<3;++i)w.push_back(g.record(3000+i,1+i,true));
  for(unsigned i=0;i<100;++i)g.step(w);assert(g.released==3&&g.has(3000)&&g.has(3001)&&g.has(3002)&&g.max_owned==4);
  std::vector<Clock::time_point> swaps;for(const auto& [t,id]:g.attempts)if(id>=3000)swaps.push_back(t);
  assert(swaps.size()==3);for(size_t i=1;i<swaps.size();++i)assert(swaps[i]-swaps[i-1]>=250ms);
 }
}
int main(int argc,char** argv){
 enables();std::string_view mode=argc>1?argv[1]:"all";
 if(mode=="all"||mode=="R1"){host_priority();host_priority(true);}
 if(mode=="all"||mode=="R2a"){r2a(32);r2a(9);}
 if(mode=="all"||mode=="R2c")r2c();
 if(mode=="all"||mode=="bounds"){bounded();margin_scope();}
 std::puts("Occupied-host-roster and guest capacity priority PASS");
}
