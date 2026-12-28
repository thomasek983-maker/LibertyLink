// SPDX-License-Identifier: GPL-3.0-only
// Adversarial publisher cases against a scripted relay view (no sockets, no game):
// status gating before enumeration, bounded attempts, lost first confirmation,
// stale commit correlation, frozen radius, unknown reads.
#include "../game-adapters/liberty-pro-max/llmp_host_world.h"
#include <cassert>
#include <cstdio>
#include <map>
using namespace llmp_native;
using namespace std::chrono_literals;
struct FakeClient {
 uint64_t own=0x1234000000000001ull;uint32_t next=1,upload=0;HostStoryState host{own,3,false,{}};HostWorldObservation status{};bool has_status=true,accept=true;
 std::vector<std::vector<WorldEntity>> sent;HostWorldRegion region{};std::vector<HostSeat> seats;void host_seats(std::vector<HostSeat> value){seats=std::move(value);}
 uint64_t identity()const{return own;}
 bool connected(Clock::time_point)const{return true;}
 HostStoryState story(Clock::time_point)const{return host;}
 HostWorldObservation host_world_status(Clock::time_point)const{return has_status?status:HostWorldObservation{};}
 uint64_t reserve_entity_id(){return (own&0xffffffff00000000ull)|next++;}
 bool send_host_world(uint16_t,const std::vector<WorldEntity>& r,Clock::time_point,const HostWorldRegion& g={}){region=g;++upload;if(!accept)return false;sent.push_back(r);return true;}
 uint32_t host_world_upload_sequence()const{return upload;}
 void relay_committed(uint32_t seq){status.observation=true;status.committed=seq;status.flags=host_world_all;}
};
struct Entity {Pose p;bool readable=true;};
int main(){
 auto now=Clock::now();FakeClient c;c.status.incarnation=7;c.status.host=c.own;c.status.epoch=3;
 std::map<uint32_t,Entity> peds;for(uint32_t i=0;i<5;++i)peds[(i+1)<<8|1]={{float(i*10),0,0,0}};
 unsigned enumerations=0;
 auto cut=[&](){++enumerations;EntityPoolCut x;x.failure=PoolFailure::None;for(auto& [h,e]:peds)x.handles.push_back(h);return x;};
 auto none=[&](){++enumerations;return EntityPoolCut{};};
 auto read=[&](uint8_t,uint32_t h,WorldEntity& e){const auto& x=peds.at(h);if(!x.readable)return HostRead::Unreadable;e.model=5;e.x=x.p.x;e.y=x.p.y;e.z=x.p.z;e.flags=world_host_visual_ped;return HostRead::Eligible;};
 auto same=[](uint8_t,const EntityPoolCut&){return true;};
 HostWorldPublisher pub;const Pose centre{0,0,0,0};
 auto step=[&](auto dt){now+=dt;return pub.publish(c,centre,host_world_peds,now,cut,none,read,same);};
 // 1. No relay status: no enumeration at all, and attempts are throttled.
 c.has_status=false;
 for(int i=0;i<100;++i)assert(step(10ms)==HostCut::NoStatus||pub.stats().last==HostCut::NoStatus);
 assert(enumerations==0&&c.upload==0);
 c.has_status=true;
 // Attempts are bounded to one per interval even while every attempt fails.
 c.accept=false;const auto before=c.upload;for(int i=0;i<100;++i)step(10ms);
 assert(c.upload-before<=6&&enumerations<=6);c.accept=true;enumerations=0;
 // 2. First sends; the relay commits but every positive status is lost.
 pub.reset();c.status.observation=false;c.status.committed=0;c.sent.clear();
 std::vector<uint64_t> first;
 assert(step(200ms)==HostCut::Sent);for(auto& e:c.sent.back())first.push_back(e.id);assert(first.size()==5);
 for(int i=0;i<6;++i)step(200ms);               // 1.2 s: still the same IDs
 assert(c.sent.back()[0].id==first[0]&&pub.stats().renewed==0);
 for(int i=0;i<3;++i)step(200ms);               // > 1.5 s without confirmation
 assert(pub.stats().renewed==1&&c.sent.back()[0].id!=first[0]);
 // Renewal is bounded: at most once per window, not every attempt.
 for(int i=0;i<20;++i)step(200ms);              // 4 s
 assert(pub.stats().renewed<=1+3);
 // 3. A stale positive status (commit from before the last renewal) does not
 // confirm the new IDs; a commit inside the current window does.
 const auto renewed=pub.stats().renewed;c.relay_committed(1);
 for(int i=0;i<9;++i)step(200ms);
 assert(pub.stats().renewed>renewed&&!pub.stats().confirmed);
 c.relay_committed(c.upload);const auto stable=c.sent.back()[0].id;const auto r2=pub.stats().renewed;
 for(int i=0;i<20;++i){step(200ms);c.relay_committed(c.upload);}
 assert(pub.stats().confirmed&&pub.stats().renewed==r2&&c.sent.back()[0].id!=0);(void)stable;
 // 4. One unreadable entity: nothing is sent.
 const auto uploads=c.upload;peds[(3)<<8|1].readable=false;assert(step(200ms)==HostCut::EntityUnreadable&&c.upload==uploads);
 peds[(3)<<8|1].readable=true;
 // 5. Frozen radius: an entity just outside is not taken into this cut even
 // though the next radius grows; the reported radius is the one used.
 pub.reset();c.relay_committed(1);
 peds.clear();peds[1<<8|1]={{0,0,0,0}};peds[2<<8|1]={{112,0,0,0}};
 step(200ms);assert(pub.stats().radius==HostWorldPublisher::max_radius&&c.sent.back().size()==1);
 // 6. A pool slot that vanished is counted as left_pool, never as "destroyed".
 peds.erase(1<<8|1);step(200ms);assert(pub.stats().left_pool==1&&pub.stats().withdrawn==0);
 // Native damage requires the exact currently sent settled ped layout, pose
 // and generation. A pool replacement cannot reuse the old network ID.
 {HostWorldPublisher hp;FakeClient hc;hc.status.incarnation=7;hc.status.host=hc.own;hc.status.epoch=3;uint32_t objects=0x20000;bool known=true;
  auto cut=[&](){EntityPoolCut q;if(!known)return q;q.failure=PoolFailure::None;q.pool=0x10000;q.objects=objects;q.flags=0x30000;q.count=4;q.entry=256;q.handles={0x101};return q;};
  auto read=[](uint8_t,uint32_t,WorldEntity& e){e.model=42;e.x=10;e.y=2;e.z=3;e.flags=world_host_visual_ped;return HostRead::Eligible;};
  auto step=[&](auto dt){now+=dt;return hp.publish(hc,centre,host_world_peds,now,cut,none,read,same);};
  assert(step(200ms)==HostCut::Sent);const auto old=hc.sent.back()[0].id;auto proof=hp.published_ped_proof(old,now);assert(proof&&proof->pool.objects==objects&&proof->pose.x==10);assert(!hp.published_ped_proof(old,now+1ms));
  known=false;assert(step(200ms)==HostCut::PoolRefused&&!hp.published_ped_proof(old,now));known=true;objects+=0x100;assert(step(200ms)==HostCut::Sent);const auto fresh=hc.sent.back()[0].id;assert(fresh!=old&&!hp.published_ped_proof(old,now)&&hp.published_ped_proof(fresh,now));
  assert(step(700ms)==HostCut::Sent);assert(hc.sent.back()[0].id!=fresh&&!hp.published_ped_proof(fresh,now));
  hc.accept=false;assert(step(200ms)==HostCut::NotSent&&!hp.published_ped_proof(hc.sent.back()[0].id,now));}
 // 7b. A vehicle pool replacement can recycle the same raw handles and
 // models, just like ped pools. Keep the ped's identity; retire every old
 // car ID and cached parked proof. Never calculate velocity across layouts.
 {HostWorldPublisher hp;FakeClient hc;hc.status.incarnation=7;hc.status.host=hc.own;hc.status.epoch=3;uint32_t car_objects=0x50000;
  const uint32_t ped=0x101,parked=0x201,moving=0x301;const uint32_t futo=model_hash("futo");float x=30;bool known=true;
  auto pc=[&](){EntityPoolCut q;q.failure=PoolFailure::None;q.pool=0x10000;q.objects=0x20000;q.flags=0x30000;q.count=4;q.entry=256;q.handles={ped};return q;};
  auto cc=[&](){EntityPoolCut q;if(!known)return q;q.failure=PoolFailure::None;q.pool=0x40000;q.objects=car_objects;q.flags=0x60000;q.count=4;q.entry=256;q.handles={parked,moving};return q;};
  auto rd=[&](uint8_t kind,uint32_t h,WorldEntity& e){if(kind==WorldPed){e.model=42;e.flags=world_host_visual_ped;e.x=1;return HostRead::Eligible;}e.model=futo;e.x=h==parked?10:x;if(h==moving)e.flags=world_host_moving_vehicle;return HostRead::Eligible;};
  auto step=[&](auto dt){now+=dt;return hp.publish(hc,centre,host_world_all,now,pc,cc,rd,same);};
  assert(step(200ms)==HostCut::Sent);auto old=hc.sent.back();auto old_cut=hc.upload;auto old_parked=hp.parked_proof(old[1].id,parked,hc.own,7,3,old_cut,now);assert(old_parked&&old_parked->pool.objects==car_objects);hc.relay_committed(old_cut);
  x+=2;assert(step(200ms)==HostCut::Sent);assert(hc.sent.back()[0].id==old[0].id&&hc.sent.back()[1].id==old[1].id&&hc.sent.back()[2].id==old[2].id&&hc.sent.back()[2].vx>9.f);hc.relay_committed(hc.upload);
  car_objects+=0x1000;x+=2;assert(step(200ms)==HostCut::Sent);auto fresh=hc.sent.back();assert(fresh[0].id==old[0].id&&fresh[1].id!=old[1].id&&fresh[2].id!=old[2].id&&fresh[2].vx==0.f);assert(!hp.parked_proof(old[1].id,parked,hc.own,7,3,old_cut,now));auto proof=hp.parked_proof(fresh[1].id,parked,hc.own,7,3,hc.upload,now);assert(proof&&proof->pool.objects==car_objects);hc.relay_committed(hc.upload);
  assert(uint32_t(old[0].id)==1&&uint32_t(old[1].id)==2&&uint32_t(old[2].id)==3&&uint32_t(fresh[0].id)==1&&uint32_t(fresh[1].id)==4&&uint32_t(fresh[2].id)==5);
  std::puts("Vehicle pool replaced: synthetic ped ID 1 unchanged, parked 2->4, moving 3->5; old proof retired and new velocity zero");
  // A known changed layout invalidates the historical proof immediately even
  // if the replacement cut cannot be sent; no stale claim authority remains.
  const auto commit=hc.upload;hc.accept=false;car_objects+=0x1000;assert(step(200ms)==HostCut::NotSent);assert(!hp.parked_proof(fresh[1].id,parked,hc.own,7,3,commit,now));hc.accept=true;
  assert(step(200ms)==HostCut::Sent);auto recovered=hc.sent.back();assert(recovered[0].id==old[0].id&&recovered[1].id!=fresh[1].id&&recovered[2].id!=fresh[2].id);hc.relay_committed(hc.upload);
  // Both categories are refused while the vehicle pool is unknown. A
  // subsequent complete cut may not carry the old car continuity over a gap.
  known=false;assert(step(200ms)==HostCut::PoolRefused);known=true;assert(step(500ms)==HostCut::Sent);assert(hc.sent.back()[1].id!=recovered[1].id&&hc.sent.back()[2].id!=recovered[2].id&&hc.sent.back()[2].vx==0.f);}
 // 7c. The parked vehicle verdict was read in the previous settlement
 // pass: replacing its pool mid-pass must discard that cache and re-read
 // the new allocation's coordinates even with the same handle and model.
 {HostWorldPublisher hp;FakeClient hc;hc.status.incarnation=7;hc.status.host=hc.own;hc.status.epoch=3;uint32_t objects=0x50000;float x=10;unsigned reads=0;
  auto cc=[&](){EntityPoolCut q;q.failure=PoolFailure::None;q.pool=0x40000;q.objects=objects;q.flags=0x60000;q.count=4;q.entry=256;q.handles={0x101};return q;};
  auto rd=[&](uint8_t,uint32_t,WorldEntity& e){++reads;e.model=model_hash("futo");e.x=x;return HostRead::Eligible;};
  bool changed=false;auto unchanged=[&](uint8_t,const EntityPoolCut& k){if(!changed){changed=true;objects+=0x1000;x=20;return false;}return k.objects==objects;};
  now+=200ms;assert(hp.publish(hc,centre,host_world_vehicles,now,none,cc,rd,unchanged)==HostCut::Sent);assert(reads==2&&hc.sent.back()[0].x==20&&hp.stats().rounds==2);auto proof=hp.parked_proof(hc.sent.back()[0].id,0x101,hc.own,7,3,hc.upload,now);assert(proof&&proof->pool.objects==objects&&proof->pose.x==20);}
 // 7d. Shared occupancy spans both categories. A replacement during the
 // bounded settlement can invalidate a previously read on-foot/seat verdict
 // even if the other pool's raw handles and layout survive. A final settled
 // cut may not show a named driver twice, or lose a newly walking ped.
 for(uint8_t replaced:{uint8_t(WorldPed),uint8_t(WorldVehicle)})for(bool was_seated:{false,true}){
  HostWorldPublisher hp;FakeClient hc;hc.status.incarnation=7;hc.status.host=hc.own;hc.status.epoch=3;
  const uint32_t ped=0x101,car=0x201,person_model=0x123456u;
  uint32_t ped_objects=0x20000,car_objects=0x50000;bool seated=was_seated,changed=false;unsigned ped_reads=0,car_reads=0;
  auto pc=[&](){EntityPoolCut q;q.failure=PoolFailure::None;q.pool=0x10000;q.objects=ped_objects;q.flags=0x30000;q.count=4;q.entry=256;q.handles={ped};return q;};
  auto cc=[&](){EntityPoolCut q;q.failure=PoolFailure::None;q.pool=0x40000;q.objects=car_objects;q.flags=0x60000;q.count=4;q.entry=256;q.handles={car};return q;};
  auto rd=[&](uint8_t kind,uint32_t h,WorldEntity& e){if(kind==WorldPed){++ped_reads;e.model=person_model;e.flags=world_host_visual_ped;e.x=1;e.seen=now;return seated?HostRead::Excluded:HostRead::Eligible;}
   ++car_reads;e.model=model_hash("futo");e.x=10;if(seated){e.flags=world_host_moving_vehicle;hp.driver(h,ped,person_model);hp.passengers(h,std::vector<SeatRead>{});}return HostRead::Eligible;};
  auto stable=[&](uint8_t kind,const EntityPoolCut& q){if(kind==replaced&&!changed){changed=true;(kind==WorldPed?ped_objects:car_objects)+=0x1000;seated=!was_seated;return false;}return q.objects==(kind==WorldPed?ped_objects:car_objects);};
  now+=200ms;assert(hp.publish(hc,centre,host_world_all,now,pc,cc,rd,stable)==HostCut::Sent&&hp.stats().rounds==2&&ped_reads==2&&car_reads==2);
  unsigned peds=0,cars=0,named=0;for(const auto& e:hc.sent.back()){peds+=e.kind==WorldPed;cars+=e.kind==WorldVehicle;}for(const auto& q:hc.seats)named+=q.state==host_seat_person&&q.model==person_model;
  assert(cars==1&&peds==(seated?0u:1u)&&named==(seated?1u:0u)&&hp.stats().omitted==0);
 }
 // Ordinary slot growth in the same witnessed layout is not a replacement;
 // preserve survivors. A count-only layout resize is not proven contiguous,
 // so conservatively retire only the vehicle IDs, keeping the ped ID.
 {HostWorldPublisher hp;FakeClient hc;hc.status.incarnation=7;hc.status.host=hc.own;hc.status.epoch=3;
  const uint32_t ped=0x101,car=0x201,other=0x301;uint32_t count=4;bool growth=false;
  auto pc=[&](){EntityPoolCut q;q.failure=PoolFailure::None;q.pool=0x10000;q.objects=0x20000;q.flags=0x30000;q.count=4;q.entry=256;q.handles={ped};q.used=1;return q;};
  auto cc=[&](){EntityPoolCut q;q.failure=PoolFailure::None;q.pool=0x40000;q.objects=0x50000;q.flags=0x60000;q.count=count;q.entry=256;q.handles={car};if(growth)q.handles.push_back(other);q.used=uint32_t(q.handles.size());return q;};
  auto rd=[&](uint8_t kind,uint32_t h,WorldEntity& e){e.model=kind==WorldPed?0x123456u:model_hash("futo");e.x=kind==WorldPed?1:h==car?10:20;e.flags=kind==WorldPed?world_host_visual_ped:0;return HostRead::Eligible;};
  auto step=[&](){now+=200ms;assert(hp.publish(hc,centre,host_world_all,now,pc,cc,rd,same)==HostCut::Sent);hc.relay_committed(hc.upload);};
  step();const auto old=hc.sent.back();auto old_proof=hp.parked_proof(old[1].id,car,hc.own,7,3,hc.upload,now);assert(old_proof);growth=true;step();const auto expanded=hc.sent.back();assert(expanded.size()==3&&old[0].id==expanded[0].id&&old[1].id==expanded[1].id);const auto expanded_cut=hc.upload;
  count=5;step();const auto resized=hc.sent.back();assert(resized.size()==3&&expanded[0].id==resized[0].id&&expanded[1].id!=resized[1].id&&expanded[2].id!=resized[2].id&&!hp.parked_proof(expanded[1].id,car,hc.own,7,3,expanded_cut,now));
 }
 std::puts("Cross-category layout transition re-reads both occupancy sides; ordinary slot growth stable, count resize conservatively renews only affected vehicles PASS");
 // Same-layout membership growth during settlement can change occupancy
 // without changing the existing raw handles. The prior walking verdict and
 // parked/moving declaration must never leak across the detected retry.
 for(bool initially_moving:{false,true}){
  HostWorldPublisher hp;FakeClient hc;hc.status.incarnation=7;hc.status.host=hc.own;hc.status.epoch=3;
  const uint32_t target=0x101,driver=0x201,extra=0x301,car=0x401,target_model=0x123456u,driver_model=0x234567u;
  bool seated=false,growth=false;unsigned ped_reads=0,car_reads=0;
  auto pc=[&](){EntityPoolCut q;q.failure=PoolFailure::None;q.pool=0x10000;q.objects=0x20000;q.flags=0x30000;q.count=8;q.entry=256;q.handles={target,driver};if(growth)q.handles.push_back(extra);q.used=uint32_t(q.handles.size());return q;};
  auto cc=[&](){EntityPoolCut q;q.failure=PoolFailure::None;q.pool=0x40000;q.objects=0x50000;q.flags=0x60000;q.count=8;q.entry=256;q.handles={car};q.used=1;return q;};
  auto rd=[&](uint8_t kind,uint32_t h,WorldEntity& e){
   if(kind==WorldPed){++ped_reads;e.model=h==target?target_model:h==driver?driver_model:0x345678u;e.flags=world_host_visual_ped;e.x=h==target?1:2;e.seen=now;
    return (h==target&&seated)||(h==driver&&initially_moving)?HostRead::Excluded:HostRead::Eligible;}
   ++car_reads;e.model=model_hash("futo");e.x=10;
   if(initially_moving||seated){e.flags=world_host_moving_vehicle;hp.driver(h,initially_moving?driver:target,initially_moving?driver_model:target_model);
    std::vector<SeatRead> v;if(initially_moving&&seated)v.push_back({1,SeatRead::State::Person,target,target_model});hp.passengers(h,v);}
   return HostRead::Eligible;
  };
  auto stable=[&](uint8_t kind,const EntityPoolCut& q){if(kind==WorldPed&&!growth){growth=true;seated=true;return false;}return kind==WorldPed?q.handles.size()==3:q.handles.size()==1;};
  now+=200ms;assert(hp.publish(hc,centre,host_world_all,now,pc,cc,rd,stable)==HostCut::Sent&&hp.stats().rounds==2&&hp.stats().joined==1&&hp.stats().left==0);
  unsigned foot=0,seat=0,parked_count=0;for(const auto& e:hc.sent.back()){foot+=e.kind==WorldPed&&e.model==target_model;parked_count+=e.kind==WorldVehicle&&!e.flags;}
  for(const auto& q:hc.seats)seat+=q.state==host_seat_person&&q.model==target_model;
  assert(ped_reads==5&&car_reads==2&&foot==0&&seat==1&&parked_count==0&&hp.stats().omitted==0);
 }
 // Stable first pass: one read per entity. Repeated same-layout growth is
 // bounded by five complete passes and no publication. A due retry which
 // settles preserves the surviving IDs; a <200ms retry does no enumeration.
 {HostWorldPublisher hp;FakeClient hc;hc.status.incarnation=7;hc.status.host=hc.own;hc.status.epoch=3;
  uint32_t n=2;unsigned reads=0,pc_calls=0;
  auto pc=[&](){++pc_calls;EntityPoolCut q;q.failure=PoolFailure::None;q.pool=0x10000;q.objects=0x20000;q.flags=0x30000;q.count=16;q.entry=256;for(uint32_t i=1;i<=n;++i)q.handles.push_back((i<<8)|1);q.used=n;return q;};
  auto cc=[&](){EntityPoolCut q;q.failure=PoolFailure::None;q.pool=0x40000;q.objects=0x50000;q.flags=0x60000;q.count=16;q.entry=256;q.handles={0x101};q.used=1;return q;};
  auto rd=[&](uint8_t kind,uint32_t h,WorldEntity& e){++reads;e.model=kind==WorldPed?0x123456u:model_hash("futo");e.flags=kind==WorldPed?world_host_visual_ped:0;e.x=kind==WorldPed?float(h>>8):10.f;return HostRead::Eligible;};
  now+=200ms;assert(hp.publish(hc,centre,host_world_all,now,pc,cc,rd,same)==HostCut::Sent&&reads==3&&pc_calls==1);const auto first=hc.sent.back();hc.relay_committed(hc.upload);
  reads=pc_calls=0;auto churn=[&](uint8_t k,const EntityPoolCut&){if(k==WorldPed){++n;return false;}return true;};
  now+=200ms;assert(hp.publish(hc,centre,host_world_all,now,pc,cc,rd,churn)==HostCut::PoolChanged&&hp.stats().rounds==5&&hc.sent.size()==1&&reads==25&&pc_calls==5);
  now+=199ms;assert(hp.publish(hc,centre,host_world_all,now,pc,cc,rd,churn)==HostCut::PoolChanged&&reads==25&&pc_calls==5&&hc.sent.size()==1);
  reads=pc_calls=0;now+=1ms;assert(hp.publish(hc,centre,host_world_all,now,pc,cc,rd,same)==HostCut::Sent&&reads==8&&pc_calls==1&&hc.sent.size()==2);
  const auto current=hc.sent.back();for(const auto& old:first){auto at=std::find_if(current.begin(),current.end(),[&](const auto& x){return x.kind==old.kind&&x.x==old.x;});assert(at!=current.end()&&at->id==old.id);}
 }
 std::puts("Same-layout unsettled occupancy: consistent re-read; stable once; churn bounded 5 passes/25 reads, retry throttled and surviving IDs retained PASS");
 // The real pool reader caps each category at 1024 slots. A stable
 // saturated cut still reads every entity once. Continuous instability may
 // perform only one more full pass; do not even enumerate a third pass.
 // Keep the 5-round cap for small pools and the existing 200ms retry throttle.
 for(bool both:{false,true})for(bool moving:{false,true}){
  HostWorldPublisher hp;FakeClient hc;hc.status.incarnation=7;hc.status.host=hc.own;hc.status.epoch=3;
  const uint32_t slots=EntityPoolReader::slot_limit();const uint16_t scope=both?host_world_all:host_world_vehicles;
  uint32_t generation=1;unsigned reads=0,exists=0,enumerations=0,checks=0;
  auto pool=[&](bool cars){++enumerations;EntityPoolCut q;q.failure=PoolFailure::None;q.pool=cars?0x40000:0x10000;q.objects=cars?0x50000:0x20000;q.flags=cars?0x60000:0x30000;q.count=slots;q.entry=256;q.used=slots;for(uint32_t i=0;i<slots;++i)q.handles.push_back((i<<8)|(i==0&&(!both||!cars)?generation:1u));exists+=slots;return q;};
  auto pc=[&](){return pool(false);};auto cc=[&](){return pool(true);};
  auto rd=[&](uint8_t kind,uint32_t h,WorldEntity& e){++reads;e.model=kind==WorldPed?0x123456u:model_hash("futo");e.flags=kind==WorldPed?world_host_visual_ped:(moving?world_host_moving_vehicle:0);e.x=float(h>>8)*.04f;return HostRead::Eligible;};
  auto stable=[&](uint8_t,const EntityPoolCut&){++checks;return true;};
  const unsigned categories=both?2u:1u,all=categories*slots,one_pass=2u*all+2u*categories;
  now+=200ms;assert(hp.publish(hc,centre,scope,now,pc,cc,rd,stable)==HostCut::Sent&&hp.stats().rounds==1&&reads==all&&exists==all&&enumerations==categories&&checks==categories&&hp.stats().settlement_work==one_pass&&!hp.stats().settlement_deferred);
  const auto original=hc.sent.back();const auto commit=hc.upload;hc.relay_committed(commit);
  uint64_t parked_id=0;uint32_t parked_handle=0;
  if(!moving)for(const auto& e:original)if(e.kind==WorldVehicle&&e.x>0){parked_id=e.id;parked_handle=(uint32_t(std::lround(e.x/.04f))<<8)|1;break;}
  if(parked_id)assert(hp.parked_proof(parked_id,parked_handle,hc.own,7,3,commit,now));
  reads=exists=enumerations=checks=0;
  auto churn=[&](uint8_t kind,const EntityPoolCut&){++checks;if((both&&kind==WorldPed)||(!both&&kind==WorldVehicle)){++generation;return false;}return true;};
  now+=200ms;assert(hp.publish(hc,centre,scope,now,pc,cc,rd,churn)==HostCut::PoolChanged&&hp.stats().rounds==2&&hp.stats().settlement_deferred&&hp.stats().settlement_work==2u*one_pass&&reads==2u*all&&exists==2u*all&&enumerations==2u*categories&&checks==2u*categories&&hc.upload==commit);
  if(parked_id)assert(!hp.parked_proof(parked_id,parked_handle,hc.own,7,3,commit,now));
  now+=199ms;assert(hp.publish(hc,centre,scope,now,pc,cc,rd,churn)==HostCut::PoolChanged&&reads==2u*all&&enumerations==2u*categories&&hc.upload==commit);
  reads=exists=enumerations=checks=0;now+=1ms;
  assert(hp.publish(hc,centre,scope,now,pc,cc,rd,stable)==HostCut::Sent&&reads==all&&exists==all&&enumerations==categories&&checks==categories&&hp.stats().settlement_work==one_pass&&!hp.stats().settlement_deferred&&hc.upload==commit+1);
  // One changed slot may create a new identity, but the guard does not
  // churn unaffected IDs (all other original records remain present).
  const auto& fresh=hc.sent.back();for(const auto& e:original)if(e.x>0){auto found=std::find_if(fresh.begin(),fresh.end(),[&](const auto& a){return a.kind==e.kind&&a.x==e.x;});assert(found!=fresh.end()&&found->id==e.id);}
 }
 std::puts("Saturated retry budget: stable unchanged; max two full passes including existence+witness; refused proof retired, no send, retry throttled PASS");
 // 8. Moving host traffic: velocity from consecutive cuts, first sighting still.
 {HostWorldPublisher mp;FakeClient mc;mc.status=c.status;mc.relay_committed(1);float x=0;const auto futo=model_hash("futo");
  auto car=[&](){EntityPoolCut k;k.failure=PoolFailure::None;k.handles={7<<8|1};return k;};
  auto rd=[&](uint8_t,uint32_t,WorldEntity& e){e.model=futo;e.x=x;e.y=0;e.z=0;e.flags=world_host_moving_vehicle;return HostRead::Eligible;};
  auto st=[&](auto dt){now+=dt;return mp.publish(mc,centre,host_world_vehicles,now,none,car,rd,same);};
  assert(st(200ms)==HostCut::Sent&&mc.sent.back()[0].vx==0.f);
  x=2;st(200ms);assert(std::abs(mc.sent.back()[0].vx-10.f)<.01f&&moving_traffic_record(mc.sent.back()[0]));
  x=60;st(200ms);assert(mc.sent.back().size()==1&&mc.sent.back()[0].vx==0.f); // 290 m/s is a discontinuity, not speed
  x=62;st(2000ms);assert(mc.sent.back().size()==1&&mc.sent.back()[0].vx==0.f);} // too long a gap: no inferred speed
 // 9. Windows log of 27 Dec 02:08-02:15: 50-90 cars, every cut "pool changed",
 // nothing sent for six minutes. Asking a car for its driver turns a pretend
 // occupant into a real ped, so the ped pool grows while it is being read.
 {HostWorldPublisher gp;FakeClient gc;gc.status=c.status;gc.relay_committed(1);
  std::map<uint32_t,bool> pool;uint32_t next_slot=1;const auto spawn=[&](bool walking){pool[(next_slot++)<<8|1]=walking;};
  for(int i=0;i<40;++i)spawn(true);
  std::map<uint32_t,uint32_t> car_driver;for(uint32_t i=0;i<60;++i)car_driver[(i+1)<<8|2]=0;
  unsigned refill=0;const auto futo=model_hash("futo");
  auto pc=[&](){EntityPoolCut k;k.failure=PoolFailure::None;for(auto& [h,w]:pool)k.handles.push_back(h);return k;};
  auto cc=[&](){EntityPoolCut k;k.failure=PoolFailure::None;for(auto& [h,d]:car_driver)k.handles.push_back(h);return k;};
  auto rd=[&](uint8_t kind,uint32_t h,WorldEntity& e){
   if(kind==WorldPed){if(!pool.count(h))return HostRead::Unreadable;if(!pool[h])return HostRead::Excluded;e.model=5;e.x=float(h>>8);e.flags=world_host_visual_ped;return HostRead::Eligible;}
   auto& d=car_driver.at(h);if(!d){d=next_slot<<8|1;spawn(false);}
   if(gp.driver_member(d))gp.driver(h,d,0x123456u);gp.passengers(h,std::vector<SeatRead>{});
   e.model=futo;e.x=float(h>>8);e.y=50;e.flags=world_host_moving_vehicle;return HostRead::Eligible;};
  auto un=[&](uint8_t kind,const EntityPoolCut& k){return kind==WorldPed?pc().handles==k.handles:cc().handles==k.handles;};
  auto go=[&]{now+=200ms;return gp.publish(gc,centre,host_world_all,now,pc,cc,rd,un);};
  assert(go()==HostCut::Sent&&gp.stats().rounds==2&&gp.stats().joined==60&&gc.sent.back().size()==100&&gp.stats().omitted==0&&gc.seats.size()==120); // 60 people, 60 vehicles read completely
  // The engine makes them pretend again: every single cut grows, every one is sent.
  for(int i=0;i<30;++i){for(auto& [h,d]:car_driver){pool.erase(d);d=0;}assert(go()==HostCut::Sent&&gc.sent.back().size()==100&&gc.seats.size()==120);}
  // A walking ped that vanishes during the read is dropped, not reported.
  {const auto gone=pool.begin()->first;bool once=true;auto un2=[&](uint8_t k,const EntityPoolCut& q){if(once&&k==WorldPed){once=false;pool.erase(gone);}return un(k,q);};
   now+=200ms;assert(gp.publish(gc,centre,host_world_all,now,pc,cc,rd,un2)==HostCut::Sent&&gc.sent.back().size()==99&&gp.stats().left==1);}
  // A pool that never settles is still no cut: bounded, refused, nothing sent.
  {const auto sent=gc.sent.size();auto never=[&](uint8_t,const EntityPoolCut&){++refill;return false;};now+=200ms;
   assert(gp.publish(gc,centre,host_world_all,now,pc,cc,rd,never)==HostCut::PoolChanged&&gc.sent.size()==sent&&gp.stats().rounds==HostWorldPublisher::max_rounds);}}
 // 10. A definitely empty car is a different visual class and gets a new ID;
 // moving driver identity is only emitted while that generation is witnessed.
 {HostWorldPublisher sp;FakeClient sc;sc.status=c.status;sc.relay_committed(1);bool occupied=true,witnessed=true;std::optional<std::vector<SeatRead>> riders=std::vector<SeatRead>{};const uint32_t car=5<<8|1,ped=9<<8|1;
  auto pc=[&](){EntityPoolCut q;q.failure=PoolFailure::None;if(witnessed)q.handles={ped};return q;};auto cc=[&](){EntityPoolCut q;q.failure=PoolFailure::None;q.handles={car};return q;};
  auto rd=[&](uint8_t kind,uint32_t h,WorldEntity& e){if(kind==WorldPed)return HostRead::Excluded;e.model=model_hash("futo");e.flags=occupied?world_host_moving_vehicle:0;if(occupied&&sp.driver_member(ped))sp.driver(h,ped,0x123456u);if(occupied)sp.passengers(h,riders);return HostRead::Eligible;};
  auto cut=[&](){now+=200ms;return sp.publish(sc,centre,host_world_all,now,pc,cc,rd,same);};
  assert(cut()==HostCut::Sent&&sc.seats.size()==2&&sc.seats[1].state==host_seat_complete&&sp.stats().omitted==0);const auto moving=sc.sent.back()[0].id;assert(sc.seats[0].vehicle==moving&&sc.seats[0].model==0x123456u);
  occupied=false;assert(cut()==HostCut::Sent&&sc.seats.empty()&&sc.sent.back()[0].flags==0&&sc.sent.back()[0].id!=moving);const auto parked=sc.sent.back()[0].id;
  occupied=true;witnessed=false;assert(cut()==HostCut::Sent&&sc.seats.size()==1&&sc.seats[0].state==host_seat_complete&&moving_traffic_record(sc.sent.back()[0])&&sc.sent.back()[0].id!=parked&&sp.stats().omitted>0);
  witnessed=true;assert(cut()==HostCut::Sent&&sc.seats.size()==2&&sc.seats[0].vehicle==sc.sent.back()[0].id);
  // A passenger outside this cut's pool is an unknown seat, somebody withheld
  // is a taken one, an unread vehicle is unknown as a whole; all are omissions.
  riders=std::vector<SeatRead>{{1,SeatRead::State::Person,77u<<8|1,0x222222u},{2,SeatRead::State::Withheld,0,0}};
  assert(cut()==HostCut::Sent&&sc.seats.size()==4&&sc.seats[2].seat==1&&sc.seats[2].state==host_seat_unknown&&!sc.seats[2].serial&&sc.seats[3].state==host_seat_withheld&&sp.stats().omitted==2);
  riders=std::nullopt;assert(cut()==HostCut::Sent&&sc.seats.size()==2&&sc.seats[1].state==host_seat_unknown&&sc.seats[1].seat==host_seat_all_passengers&&sp.stats().omitted==1);}
 // 11. Two real players: the partner's body and both players' cars are not left
 // out, nor is anybody beyond the region. Everybody else inside it is, and an
 // unread position counts as here. The far car's driver must not hide a near one.
 {HostWorldPublisher op;FakeClient oc;oc.status=c.status;oc.relay_committed(1);const uint32_t partner=3<<8|1,near_vendor=4<<8|1,far_vendor=5<<8|1,driver=6<<8|1,players_car=7<<8|1,near_car=8<<8|1;
  std::vector<uint32_t> people{partner,far_vendor,driver},vehicles{players_car,near_car};float driver_at=60,vendor_at=400;bool lost=false,stale=false;
  auto pc=[&](){EntityPoolCut q;q.failure=PoolFailure::None;q.handles=people;return q;};auto cc=[&](){EntityPoolCut q;q.failure=PoolFailure::None;q.handles=vehicles;return q;};
  auto rd=[&](uint8_t kind,uint32_t h,WorldEntity& e){if(h==partner||h==players_car)return HostRead::LocalPlayer;
   if(kind==WorldPed){e.x=centre.x+(h==far_vendor?vendor_at:h==driver?driver_at:20.f);e.y=centre.y;e.z=centre.z;if(!(lost&&h==far_vendor))e.seen=stale&&h==far_vendor?now-200ms:now;return HostRead::Excluded;}
   e.model=model_hash("futo");e.x=centre.x+driver_at;e.y=centre.y;e.z=centre.z;e.flags=world_host_moving_vehicle;if(op.driver_member(driver))op.driver(h,driver,0x123456u);op.passengers(h,std::vector<SeatRead>{});return HostRead::Eligible;};
  auto cut=[&](){now+=200ms;assert(op.publish(oc,centre,host_world_all,now,pc,cc,rd,same)==HostCut::Sent);return op.stats().omitted;};
  assert(cut()==0&&oc.seats.size()==2);
  driver_at=300;assert(cut()==0&&oc.seats.empty());driver_at=60;
  people={partner,near_vendor,far_vendor,driver};assert(cut()==1&&op.stats().outside_peds==1&&!op.stats().outside_cars);
  driver_at=op.stats().radius+8;assert(cut()==1&&oc.seats.size()==2); // named just past the edge, inside the exit margin: hides nobody
  people={partner,far_vendor,driver};lost=true;assert(cut()==1);lost=false;vendor_at=100000.f;assert(cut()==1);vendor_at=400;stale=true;assert(cut()==1);stale=false;assert(cut()==0);}
 // 7. Authority loss resets; mission host never enumerates.
 c.host.active=true;const auto e0=enumerations;assert(step(200ms)==HostCut::Idle&&enumerations==e0);
 std::puts("Publisher: status gating before enumeration, bounded attempts, lost confirmation recovery, stale commit, unknown read, frozen radius PASS");
}
