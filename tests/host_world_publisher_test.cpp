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
