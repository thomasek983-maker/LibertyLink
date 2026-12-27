// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_host_car.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
using namespace llmp_native;using namespace std::chrono_literals;
const uint32_t futo=model_hash("futo"),kind=car_id(futo);
struct Wire {
 uint64_t self=7;uint32_t ep=3;bool cap=true,live=true;uint8_t reply=0;uint32_t seq=0;unsigned applied=0,failed=0,maps=0;
 uint8_t sent=0,decision=0;bool mode=false,snapshot=false;std::optional<HostCarReturnBinding> binding;WorldEntity record{};HostCarClaim claim{};
 bool connected(Clock::time_point)const{return live;}
 bool host_car_return_capable(Clock::time_point)const{return cap;}
 uint64_t identity()const{return self;}
 HostStoryState story(Clock::time_point)const{return {9,ep,false,{}};}
 HostWorldObservation host_world_status(Clock::time_point)const{HostWorldObservation s{};s.incarnation=11;return s;}
 uint32_t next_host_car_seq(){return ++seq;}
 bool send_host_car(uint64_t,uint32_t,uint8_t op,Clock::time_point,bool m){sent=op;mode=m;return true;}
 uint8_t host_car_answer(uint64_t,uint32_t,Clock::time_point,bool m){return mode==m?reply:0;}
 std::optional<HostCarReturnBinding> host_car_return_binding(uint64_t,uint32_t,Clock::time_point)const{return binding;}
 std::optional<WorldEntity> host_car_return_record(const HostCarReturnBinding&,Clock::time_point)const{return snapshot?std::optional(record):std::nullopt;}
 bool acknowledge_host_car_return(const HostCarReturnBinding&,bool ok,Clock::time_point){if(ok)++applied;else ++failed;return true;}
 bool send_host_car_return(const HostCarReturnBinding& b,Clock::time_point){binding=b;++maps;return true;}
 std::vector<HostCarClaim> host_car_requests(Clock::time_point){return claim.guest?std::vector{claim}:std::vector<HostCarClaim>{};}
 bool send_host_car_decision(const HostCarClaim&,uint8_t op){decision=op;return true;}
};
struct Native {
 bool valid=true,empty=true,place_ok=true;uint64_t id=10;unsigned opens=0,enters=0,rebinds=0,writes=0,abandoned=0,forgotten=0;
 bool identity(uint32_t h,uint32_t m){return h==77&&m==futo&&valid;}
 bool free(uint32_t h,uint32_t m){return identity(h,m)&&empty;}
 Pose position(uint32_t){return {100,100,5,0};}
 void open(uint32_t){++opens;}void enter(uint32_t){++enters;}void close(uint32_t){}void stop(){}
 void abandon(uint32_t){++abandoned;valid=false;}void forget(uint32_t){++forgotten;valid=false;}
 bool return_identity(uint32_t h,uint64_t old,uint32_t m){return identity(h,m)&&id==old;}
 bool return_rebind(uint32_t h,uint64_t old,uint64_t next,uint32_t m,const HostCarReturnBinding&){if(!return_identity(h,old,m)||!empty)return false;id=next;++rebinds;return true;}
 bool return_place(uint32_t,uint32_t,Pose,const HostCarReturnBinding&){++writes;return place_ok;}
};
struct Visual {WorldEntity e{};std::optional<WorldEntity> nearest_parked(Pose,float){return e;}
 uint32_t detach(uint64_t id){assert(e.id==id);return 77;}
 bool attach(uint64_t,uint32_t,Pose){return true;}};
WorldEntity parked(uint64_t id,float x){WorldEntity e{};e.id=id;e.owner=9;e.kind=WorldVehicle;e.op=WorldSpawn;e.model=futo;e.x=x;e.y=100;e.z=5;return e;}
HostCarReturnBinding mapping(){HostCarReturnBinding b{};b.inc=11;b.host=9;b.guest=7;b.old_id=10;b.new_id=12;b.epoch=3;b.seq=1;b.cut=21;b.model=futo;b.driver_instance=44;b.state=host_car_bound;return b;}
int main(){
 assert(kind);using S=GuestCarTake::State;using N=GuestCarTake::Notice;const auto t=Clock::now();const Pose foot{100,100,5,0},drive{100,100,5,0,kind,0,0,44}; // actual local driver owner is zero pre-wire normalization
 for(int scenario=0;scenario<11;++scenario){
  Wire c;Native n;Visual v{parked(10,100)};GuestCarTake take;
  if(scenario==7)c.cap=false;
  assert(take.tick(c,v,n,true,true,0,false,foot,t)==N::Asked);
  assert(c.mode==(scenario!=7));c.reply=host_car_granted;
  assert(take.tick(c,v,n,true,false,0,false,foot,t+10ms)==N::Granted);
  n.empty=false;c.reply=host_car_taken;
  auto observed_drive=drive;if(scenario==8)observed_drive.owner=99;if(scenario==9)observed_drive.car=kind+1;
  take.tick(c,v,n,true,false,77,true,observed_drive,t+20ms);
  assert(take.state()==S::Driving);
  if(scenario==10)observed_drive.vehicle=45;
  take.tick(c,v,n,true,false,77,true,observed_drive,t+30ms);
  n.empty=true;c.reply=scenario==7?host_car_ended:host_car_returning;
  assert(!take.defer_new_parked(77,t+40ms));
  assert(take.defer_new_parked(0,t+40ms)==(scenario<7));
  const auto status=take.tick(c,v,n,true,false,0,false,foot,t+40ms);
  if(scenario>=7){assert(status==N::ReturnUnproven&&n.forgotten==1&&!n.rebinds);continue;}
  assert(status==N::None&&take.state()==S::Returning);
  // Snapshot first, mapping first, wrong same-model adjacent entity and
  // duplicate receive never rebind until exact matching complete cut exists.
  c.record=parked(12,101);
  if(scenario==0){c.snapshot=true;assert(!take.readmit(c,n,c.record,t+50ms).handle);c.binding=mapping();}
  else{c.binding=mapping();assert(!take.readmit(c,n,c.record,t+50ms).handle);c.snapshot=true;}
  assert(!take.readmit(c,n,parked(11,99),t+60ms).handle&&!n.rebinds);
  if(scenario==2)c.binding->driver_instance=45;
  if(scenario==3)c.ep=4;
  if(scenario==4)n.empty=false;
  if(scenario==5)n.place_ok=false;
  if(scenario==6){take.skipped();assert(!take.defer_new_parked(0,t+70ms));}
  const auto result=take.readmit(c,n,c.record,t+70ms);
  if(scenario==0||scenario==1){
   assert(result.handle==77&&n.id==12&&n.rebinds==1&&n.writes==1&&c.applied==1);
   assert(!take.readmit(c,n,c.record,t+80ms).handle&&n.rebinds==1&&c.applied==1);
   assert(take.tick(c,v,n,true,false,0,false,foot,t+80ms)==N::ReturnApplied);
  }else if(scenario==4||scenario==5){assert(!result.handle&&result.abandoned&&n.abandoned==1&&c.failed==1);}
  else{assert(!result.handle&&!n.rebinds&&!n.writes);}
 }
 // Host: grant alone/adopt flag does not authorize TAKEN. Current wheel,
 // instance, departure, exact layout and acknowledged new cut all required.
 Wire c;c.self=9;c.claim={11,9,7,3,1,10,host_car_pending,t,true};
 HostCarGrants grants;EntityPoolLayout pool{100,200,300,4,256};
 auto find=[&](uint64_t,bool mode)->std::optional<HostCarGrants::Car>{assert(mode);return HostCarGrants::Car{77,futo,foot,pool,20};};
 auto tick=[&](Clock::time_point n){grants.tick(c,true,n,find,[](const auto&){return true;},[](uint64_t,uint32_t){});};
 HostCarGrants::ReturnObservation obs{true,true,false,false,true,pool,0,1};
 std::optional<HostWorldPublisher::PublishedVehicleProof> proof;
 auto observe=[&](Clock::time_point n){grants.observe_return(c,true,n,[&](uint64_t,uint32_t,uint32_t){return obs;},[&](uint32_t){return proof;});};
 tick(t);assert(c.decision==host_car_granted&&grants.adopt(7,futo,[](uint32_t){return true;})==77);
 c.claim.state=host_car_granted;c.decision=0;observe(t+10ms);tick(t+10ms);assert(!c.decision);
 obs={true,false,true,false,false,pool,44,2,true};observe(t+15ms);tick(t+15ms);assert(!c.decision); // pose before seat map is pending, not TAKEN
 obs={true,false,true,true,false,pool,44,2,true};observe(t+20ms);tick(t+20ms);assert(c.decision==host_car_taken);
 c.claim.state=host_car_taken;observe(t+30ms);tick(t+30ms);
 c.claim.state=host_car_returning;tick(t+40ms);
 obs={true,false,true,false,true,pool,0,3};observe(t+40ms);assert(!c.maps);
 obs.empty=true;obs.at_wheel=false;observe(t+50ms);assert(!c.maps);
 proof=HostWorldPublisher::PublishedVehicleProof{12,9,11,3,21,77,futo,pool,foot,t+50ms};
 observe(t+60ms);assert(c.maps==1&&c.binding->new_id==12&&c.binding->cut==21&&c.binding->driver_instance==44);
 proof->id=13;observe(t+70ms);assert(c.maps==1);proof->id=12;observe(t+80ms);assert(c.maps==1);
 {
  // A repeat of one cut waits 200 ms; a newly acknowledged cut does not.
  Wire w;w.self=9;w.claim={11,9,7,3,1,10,host_car_pending,t,true};HostCarGrants g;obs={true,true,false,false,true,pool,0,1};proof.reset();
  auto step=[&](Clock::time_point n){g.observe_return(w,true,n,[&](uint64_t,uint32_t,uint32_t){return obs;},[&](uint32_t){return proof;});g.tick(w,true,n,find,[](const auto&){return true;},[](uint64_t,uint32_t){});};
  step(t);assert(g.adopt(7,futo,[](uint32_t){return true;})==77);
  w.claim.state=host_car_granted;obs={true,false,true,true,false,pool,44,2,true};step(t+10ms);
  w.claim.state=host_car_taken;step(t+20ms);w.claim.state=host_car_returning;step(t+30ms);
  obs={true,true,false,false,true,pool,0,3};
  proof=HostWorldPublisher::PublishedVehicleProof{12,9,11,3,21,77,futo,pool,foot,t+40ms};
  step(t+40ms);assert(w.maps==1&&w.binding->cut==21);
  step(t+100ms);assert(w.maps==1);
  proof->upload=22;step(t+110ms);assert(w.maps==2&&w.binding->cut==22&&w.binding->new_id==12);
  step(t+300ms);assert(w.maps==2);step(t+320ms);assert(w.maps==3);
 }
 std::puts("LLV3 native guest reorder/scope/instance/occupied/one-shot and host actual driver/return/ID continuity PASS");
}
