// SPDX-License-Identifier: GPL-3.0-only
// Actual matched Go relay and Native GuestCarTake / HostCarGrants classes.
// Game operations are synthetic exact allocation/occupancy readbacks.
#include "../game-adapters/liberty-pro-max/llmp_host_car.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <map>
#include <thread>
using namespace llmp_native;using namespace std::chrono_literals;
struct Car{uint32_t model=0;Pose at{};uint32_t driver=0;bool frozen=false;};
struct Game{
 std::map<uint32_t,Car> cars;AmbientVehicleAllocations allocation;Clock::time_point now{};uint32_t next=1000;unsigned made=0,deleted=0,rebounds=0,places=0,abandoned=0,forgotten=0,entered=0;
 EntityPoolCut cut()const{EntityPoolCut c;c.failure=PoolFailure::None;c.pool=0x10000;c.objects=0x20000;c.flags=0x30000;c.count=100;c.entry=256;for(auto& it:cars)c.handles.push_back(it.first);c.used=uint32_t(c.handles.size());return c;}
 void frame(Clock::time_point t){now=t;allocation.prune(cut());}
 bool identity(uint32_t h,uint32_t m){return cars.count(h)&&cars[h].model==m&&allocation.verify(h,m,cut(),now);}
 bool free(uint32_t h,uint32_t m){return identity(h,m)&&!cars[h].driver;}
 Pose position(uint32_t h){return cars.at(h).at;}
 void open(uint32_t h){assert(free(h,cars[h].model));cars[h].frozen=false;}
 void close(uint32_t h){assert(free(h,cars[h].model));cars[h].frozen=true;}
 void enter(uint32_t h){assert(free(h,cars[h].model));entered=h;}
 void stop(){entered=0;}
 void forget(uint32_t h){assert(free(h,cars[h].model));cars[h].frozen=false;allocation.abandon(h);++forgotten;}
 void abandon(uint32_t h){allocation.abandon(h);++abandoned;}
 bool return_identity(uint32_t h,uint64_t old,uint32_t m){return identity(h,m)&&allocation.matches_id(h,old,m,cut(),now);}
 bool return_rebind(uint32_t h,uint64_t old,uint64_t next_id,uint32_t m,const HostCarReturnBinding&){if(!return_identity(h,old,m)||!free(h,m)||!allocation.rebind(h,next_id,m,cut(),now))return false;++rebounds;return true;}
 bool return_place(uint32_t h,uint32_t m,Pose target,const HostCarReturnBinding& b){if(!free(h,m)||!allocation.matches_id(h,b.new_id,m,cut(),now))return false;cars[h].at=target;cars[h].frozen=true;++places;return true;}
};
// 1: the guest, 2: the host opens the pause menu between leaving the car and the
// return. Client::keep_alive then holds its last pose, which stays fresh on the
// wire although no game looked at anything: it must never pass for a proof.
#ifndef LL_IDENTITY_TRANSFER
#define LL_IDENTITY_TRANSFER 0
#endif
#ifndef LL_FRAME_MS
#define LL_FRAME_MS 8
#endif
#ifndef LL_PAUSE_SIDE
#define LL_PAUSE_SIDE 0
#endif
static int paused=0;
int main(int argc,char** argv){
 if(argc!=2)return 2;char* end=nullptr;const auto port=std::strtoul(argv[1],&end,10);if(!end||*end||port<1024||port>65535||port==27890||port==27891)return 2;
 assert(host_car_return_opted_in()&&!host_ped_vitality_enabled());
 const uint32_t futo=model_hash("futo"),kind=car_id(futo),instance=0x1234,body=2,me=1;assert(kind);
 Client host,guest;HostWorldPublisher pub;HostCarGrants grants;GuestCarTake take;AmbientVehicleVisuals visuals;Game H,G;
 H.cars[7]={futo,{104,100,5,0}};H.cars[8]={futo,{160,100,5,0}};
 Pose hp{100,100,5,0},gp{103,100,5,0};uint32_t local=0,given=0,mine=0;bool guest_on=false,key=false;unsigned deferred=0,taken=0,boards=0;uint64_t old_id=0,new_id=0,deferred_unmapped_id=0;Clock::time_point release_at{};GuestCarTake::Notice notice{};
 using S=GuestCarTake::State;using N=GuestCarTake::Notice;
 auto frame=[&](Clock::time_point now){
  H.frame(now);G.frame(now);
  if(paused==2)host.keep_alive(false,0,now);else{host.tick(hp,now,"127.0.0.1",unsigned(port));host.send_story_sample(false,now);}
  if(paused==1)guest.keep_alive(false,0,now);
  else if(guest_on){
   guest.tick(gp,now,"127.0.0.1",unsigned(port));guest.send_story_sample(false,now);
   WorldEntity self{};self.id=self.owner=guest.identity();self.kind=WorldPlayer;self.op=WorldSpawn;self.model=model_hash("m_y_multiplayer");self.x=gp.x;self.y=gp.y;self.z=gp.z;self.heading=gp.h;
   if(local)add_driver_seat_map(self,{kind,instance,3,0});
   guest.send_world({self},now);
  }
  if(LL_IDENTITY_TRANSFER){if(paused!=2)host.poll_host_identity_transfer(now);if(guest_on&&paused!=1){guest.poll_host_identity_transfer(now);guest.poll_host_identity(now);}}
  if(paused!=2){
  const Remote* peer=nullptr;
  for(const auto& r:host.peers)if(r.id&&r.id==guest.identity()&&remote_pose_fresh(r.seen,now))peer=&r;
  const bool foot=peer&&!peer->goal.car&&!peer->goal.owner&&!peer->goal.seat&&!peer->goal.vehicle;
  const auto seat=peer?driver_seat_map(host.world_entity(peer->id),peer->goal,now):DriverSeatMap{};
  const bool driver_pose=peer&&fresh_remote_driver(*peer,peer->id,kind,now)&&peer->goal.vehicle==instance;
  const bool named=driver_pose&&seat.serial==instance;
  if(given&&foot){H.cars[given].driver=0;given=0;}
  if(given&&driver_pose)H.cars[given].at={peer->goal.x,peer->goal.y,peer->goal.z,peer->goal.h};
  pub.publish(host,hp,host_world_vehicles,now,[]{EntityPoolCut c{};c.failure=PoolFailure::None;return c;},[&]{return H.cut();},
   [&](uint8_t,uint32_t h,WorldEntity& e){const auto& car=H.cars.at(h);if(car.driver||h==given)return HostRead::Excluded;e.model=car.model;e.x=car.at.x;e.y=car.at.y;e.z=car.at.z;e.heading=car.at.h;return HostRead::Eligible;},
   [](uint8_t,const EntityPoolCut&){return true;});
  const auto status=host.host_world_status(now);
  auto proof=[&](uint64_t id,uint32_t handle){if(!status.observation)return std::optional<HostWorldPublisher::PublishedVehicleProof>{};return pub.parked_proof(id,handle,status.host,status.incarnation,status.epoch,status.committed,now);};
  grants.observe_return(host,true,now,[&](uint64_t id,uint32_t h,uint32_t m){
   HostCarGrants::ReturnObservation o{};if(!peer||peer->id!=id||!H.cars.count(h)||H.cars[h].model!=m)return o;
   const auto wheel=H.cars[h].driver;if(wheel&&wheel!=body)return o;
   o.valid=true;o.empty=!wheel;o.at_wheel=wheel==body&&given==h;o.peer_driver=named;o.peer_driver_pose=driver_pose;o.peer_foot=foot;o.pool=EntityPoolReader::identity(H.cut());o.instance=peer->goal.vehicle;o.seq=peer->seq;return o;
  },[&](uint32_t h){if(release_at==Clock::time_point{}||now-release_at<350ms)return std::optional<HostWorldPublisher::PublishedVehicleProof>{};return proof(0,h);});
  grants.tick(host,true,now,[&](uint64_t id,bool mode)->std::optional<HostCarGrants::Car>{
   if(!mode)return {};const auto p=proof(id,0);if(!p)return {};return HostCarGrants::Car{p->handle,p->model,p->pose,p->pool,p->upload};
  },[&](const HostCarGrants::Car& c){return H.cars.count(c.handle)&&!H.cars[c.handle].driver&&H.cars[c.handle].model==c.model&&c.pool==EntityPoolReader::identity(H.cut());},
  [&](uint64_t,uint32_t,uint32_t,bool,EntityPoolLayout){++boards;});
  if(peer&&named&&grants.holds(peer->id)&&!given){
   const auto h=grants.adopt(peer->id,futo,[&](uint32_t h,bool mode,EntityPoolLayout pool){return mode&&H.cars.count(h)&&!H.cars[h].driver&&H.cars[h].model==futo&&pool==EntityPoolReader::identity(H.cut());});
   if(h){given=h;H.cars[given].driver=body;++taken;}
  }
  }
  if(!guest_on||paused==1)return;
  visuals.focus(gp);visuals.members(guest.host_world_members(now));
  visuals.tick(guest.connected(now),host.identity(),guest.world_entities,now,
   [&](const WorldEntity& e)->AmbientVehicleAllocation{
     if(take.defer_new_parked(local,now)){++deferred;if(take.state()==S::Returning&&e.id!=old_id&&!guest.host_car_return_binding(old_id,1,now))deferred_unmapped_id=e.id;auto r=take.readmit(guest,G,e,now);if(r.handle)new_id=e.id;if(!r.handle&&!r.abandoned)r.deferred=true;return r;}
     if(G.allocation.blocked(e.id))return {};
     const auto before=G.cut();const auto h=++G.next;G.cars[h]={e.model,{e.x,e.y,e.z,e.heading},0,true};++G.made;
     assert(G.allocation.birth(e.id,h,e.model,before,G.cut(),now));return {h,false};
   },
   [&](uint32_t h,uint32_t m,AmbientVehicleWitness& w){return G.free(h,m)&&w.matches(G.position(h));},
   [&](uint32_t h,const WorldEntity& e,AmbientVehicleWitness& w){assert(G.free(h,e.model));G.cars[h].at={e.x,e.y,e.z,e.heading};return w.observe_move(G.position(h),G.position(h));},
   [&](uint32_t h,uint32_t m,const AmbientVehicleWitness&){if(G.free(h,m)){G.cars.erase(h);++G.deleted;}G.allocation.abandon(h);});
  const auto n=take.tick(guest,visuals,G,true,key,local,local!=0,gp,now);key=false;if(n!=N::None)notice=n;
 };
 auto until=[&](auto condition,int ms=5000){const auto stop=Clock::now()+std::chrono::milliseconds(ms);while(Clock::now()<stop){const auto n=Clock::now();frame(n);if(condition(n))return true;std::this_thread::sleep_for(std::chrono::milliseconds(LL_FRAME_MS));}return false;};
 assert(until([&](auto t){return host.connected(t)&&host.story(t).id==host.identity()&&host.host_world_status(t).incarnation;}));
 guest_on=true;
 assert(until([&](auto t){return host.host_car_return_capable(t)&&guest.host_car_return_capable(t)&&host.host_world_status(t).observation&&visuals.nearest_parked(gp,5).has_value()&&G.cars.size()==2;}));
 old_id=visuals.nearest_parked(gp,5)->id;
 uint64_t canonical_token=0;uint64_t receipt_host=0,receipt_inc=0;uint32_t receipt_epoch=0;
 if(LL_IDENTITY_TRANSFER){assert(until([&](auto t){if(!host.host_identity_transfer_supported(t)||!guest.host_identity_transfer_supported(t))return false;auto ids=guest.host_identity_projection(t);if(!ids)return false;for(const auto& row:ids->rows)if(row.projection==old_id&&row.kind==WorldVehicle){canonical_token=row.token;receipt_host=ids->host;receipt_inc=ids->incarnation;receipt_epoch=ids->epoch;return true;}return false;}));assert(canonical_token);until([](auto){return false;},350);}
 const auto made=G.made;
 key=true;assert(until([&](auto){return take.state()==S::Entering;}));mine=take.handle();
 assert(mine&&boards==1&&G.entered==mine&&G.made==made);
 local=mine;G.cars[mine].driver=me;gp.car=kind;gp.owner=0;gp.seat=0;gp.vehicle=instance; // actual native own driver before Client normalization
 assert(until([&](auto t){return given==7&&guest.host_car_answer(old_id,1,t,true)==host_car_taken;}));
 assert(taken==1&&take.state()==S::Driving&&G.made==made);
 assert(until([&](auto t){return host.host_world_status(t).observation&&host.host_world_status(t).cars==1;}));
 if(LL_IDENTITY_TRANSFER){assert(until([&](auto t){auto a=guest.host_identity_transfer(guest.identity(),old_id,1,t);auto b=host.host_identity_transfer(guest.identity(),old_id,1,t);auto ids=guest.host_identity_projection(t);return a&&b&&ids&&a->state==host_car_taken&&b->state==host_car_taken&&a->token==canonical_token&&b->token==canonical_token&&a->instance==instance&&a->guest==guest.identity()&&a->inc==receipt_inc&&a->host==receipt_host&&a->epoch==receipt_epoch&&std::none_of(ids->rows.begin(),ids->rows.end(),[&](const auto& e){return e.token==canonical_token;});}));}

 G.cars[mine].driver=0;local=0;gp.car=gp.vehicle=0;release_at=Clock::now();notice=N::None;
 if(LL_PAUSE_SIDE){
  assert(until([&](auto){return take.state()==S::Returning;},1500)&&!G.rebounds);
  paused=LL_PAUSE_SIDE;const auto host_id=host.identity(),guest_id=guest.identity();
  assert(!until([&](auto){return G.rebounds||G.places;},1500));paused=0;
  assert(!until([&](auto){return notice==N::ReturnApplied||G.rebounds||G.places;},6000));
  // Nobody was dropped, the borrowed car is still there and nothing was
  // deleted; at worst the host's own car appears beside it. A paused host's
  // scene expires, so copies the guest made itself may go and come back.
  assert(host.identity()==host_id&&guest.identity()==guest_id&&G.cars.count(mine)&&(LL_PAUSE_SIDE==2||!G.deleted)&&take.state()==S::Idle&&!given&&H.cars.size()==2&&H.cars[7].driver==0);
  std::printf("LLV3 return across a paused %s with a held pose: never applied, car kept PASS\n",LL_PAUSE_SIDE==1?"guest":"host");return 0;
 }
 assert(until([&](auto){return notice==N::ReturnApplied;},5000));
 assert(new_id&&new_id!=old_id&&G.rebounds==1&&G.places==1&&deferred>0&&deferred_unmapped_id==new_id&&G.made==made&&G.deleted==0&&G.forgotten==0&&G.abandoned==0&&visuals.uses(mine)&&!given&&H.cars[7].driver==0);
 assert(until([&](auto t){return guest.host_car_answer(old_id,1,t,true)==host_car_applied;},1500));
 assert(G.rebounds==1&&G.places==1&&G.cars.size()==2);
 if(LL_IDENTITY_TRANSFER){uint32_t activated=0;assert(until([&](auto t){auto a=guest.host_identity_transfer(guest.identity(),old_id,1,t);auto b=host.host_identity_transfer(guest.identity(),old_id,1,t);auto ids=guest.host_identity_projection(t);if(!a||!b||!ids||a->state!=host_car_applied||b->state!=host_car_applied||a->token!=canonical_token||b->token!=canonical_token||a->new_id!=new_id||a->instance!=instance||!a->after_cut||int32_t(ids->commit-a->after_cut)<=0)return false;unsigned matches=0;for(auto& row:ids->rows)if(row.token==canonical_token&&row.kind==WorldVehicle&&row.projection==new_id)++matches;activated=a->after_cut;return matches==1;}));assert(activated&&G.rebounds==1&&G.places==1);const auto g=guest.identity();guest.disconnect();assert(!guest.host_identity_transfer(g,old_id,1,Clock::now()));assert(until([&](auto t){return guest.connected(t)&&guest.identity()!=g&&!guest.host_identity_transfer(g,old_id,1,t);}));std::puts("LLW3 explicit LLV3 transfer: same scoped token through host cut absence and once-only native-witnessed return; old guest receipt cleared PASS");}
 std::puts("LLV3 actual host/guest native classes + real Go relay: capability, physical wheel, retired old ID, delayed mapping, same local handle, ACK PASS");
}
