// SPDX-License-Identifier: GPL-3.0-only
// LLV1 through the actual Go relay with actual C++ clients. Each side has its
// own small fake game; the adapters' native lambdas are replaced by it.
#include "../game-adapters/liberty-pro-max/llmp_host_world.h"
#include "../game-adapters/liberty-pro-max/llmp_host_car.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <map>
#include <thread>
using namespace llmp_native;
struct Car {uint32_t model;Pose p;uint32_t driver=0;bool frozen=false,locked=false;};
struct Game {std::map<uint32_t,Car> cars;uint32_t next=1000;unsigned made=0,deleted=0;
 AmbientVehicleAllocations allocation;Clock::time_point now{};bool guarded=false;
 EntityPoolCut cut()const{EntityPoolCut c{};c.failure=PoolFailure::None;c.pool=0x10000;c.objects=0x20000;c.flags=0x30000;c.count=100;c.entry=256;for(auto& it:cars)c.handles.push_back(it.first);c.used=uint32_t(c.handles.size());return c;}
 void frame(Clock::time_point t){now=t;allocation.prune(cut());}
 bool identity(uint32_t h,uint32_t m){return cars.count(h)&&cars[h].model==m&&(!guarded||allocation.verify(h,m,cut(),now));}
 void authorized(uint32_t h){if(guarded)assert(identity(h,cars.at(h).model));}
 bool free(uint32_t h,uint32_t m){return identity(h,m)&&!cars[h].driver;}
 Pose position(uint32_t h){return cars.at(h).p;}
 void open(uint32_t h){authorized(h);cars[h].frozen=cars[h].locked=false;}void close(uint32_t h){authorized(h);cars[h].frozen=true;}
 uint32_t entering=0;void enter(uint32_t h){authorized(h);entering=h;}void stop(){entering=0;}
 void lock(uint32_t h,bool on){authorized(h);cars[h].locked=on;}void place(uint32_t h,Pose p){authorized(h);cars[h].p=p;}
 unsigned abandoned=0;void abandon(uint32_t h){allocation.abandon(h);++abandoned;}
 unsigned forgotten=0;void forget(uint32_t h){authorized(h);cars[h].frozen=false;allocation.abandon(h);++forgotten;}
};
// Production GuestCarTake must not touch an occupied/disconnected or
// identity-uncertain allocation just because two same-model cars are nearby.
void return_safety(){
 using S=GuestCarTake::State;using N=GuestCarTake::Notice;using namespace std::chrono_literals;
 struct Claim {uint8_t answer=0;bool live=true;uint32_t next_host_car_seq(){return 1;}
  uint8_t host_car_answer(uint64_t,uint32_t,Clock::time_point){return answer;}
  bool send_host_car(uint64_t,uint32_t,uint8_t,Clock::time_point){return true;}
  bool connected(Clock::time_point){return live;}} c;
 struct Visuals {WorldEntity e{};std::optional<WorldEntity> nearest_parked(Pose,float){return e;}
  uint32_t detach(uint64_t id){assert(id==e.id);return 77;}
  bool attach(uint64_t,uint32_t,Pose){return true;}} v;
 v.e.id=10;v.e.owner=99;v.e.kind=WorldVehicle;v.e.model=123;v.e.x=100;v.e.y=100;v.e.z=5;
 for(int scenario=0;scenario<4;++scenario){
  c={};Game g;GuestCarTake take;const Pose pos{100,100,5,0};g.cars[77]={123,pos};auto t=Clock::now();
  assert(take.tick(c,v,g,true,true,0,false,pos,t)==N::Asked);
  c.answer=host_car_granted;assert(take.tick(c,v,g,true,false,0,false,pos,t+1ms)==N::Granted);
  c.answer=host_car_taken;g.cars[77].driver=1;take.tick(c,v,g,true,false,77,true,pos,t+2ms);
  assert(take.state()==S::Driving);
  if(scenario==0)g.cars[77].driver=0;
  if(scenario==1)g.cars[77].driver=33;
  if(scenario==2)c.live=false;
  if(scenario==3){g.cars[77].driver=0;g.cars[77].model=456;}
  // Actual same-model nearby records are not a return binding, regardless
  // of their order. No return-identity/native movement API is called.
  g.cars[78]={123,{101,100,5,0}};g.cars[79]={123,pos};
  const auto notice=take.tick(c,v,g,true,false,scenario==2?77:0,false,pos,t+3ms);
  assert(take.state()==S::Idle&&take.handle()==0&&!g.cars[77].locked&&!g.cars[77].frozen);
  assert(g.cars[77].p.x==100&&g.cars[78].p.x==101&&g.cars[79].p.x==100&&g.deleted==0);
  if(scenario==0)assert(notice==N::ReturnUnproven&&g.forgotten==1&&!g.abandoned);
  else if(scenario==1)assert(notice==N::ReturnUnproven&&g.cars[77].driver==33&&!g.forgotten&&g.abandoned==1);
  else assert(notice==N::None&&!g.forgotten&&g.abandoned==1);
 }
 // Foreign occupant arrives while Asking (before detach/free proof), or
 // while Entering (after guest opened it but before mission/claim failure).
 for(int scenario=0;scenario<3;++scenario){
  c={};Game g;GuestCarTake take;const Pose pos{100,100,5,0};g.cars[77]={123,pos};auto t=Clock::now();
  assert(take.tick(c,v,g,true,true,0,false,pos,t)==N::Asked);
  c.answer=host_car_granted;
  if(scenario==0)g.cars[77].driver=33;
  const auto granted=take.tick(c,v,g,true,false,0,false,pos,t+1ms);
  if(scenario==0){assert(granted==N::Refused&&g.abandoned==1&&!g.forgotten&&g.cars[77].driver==33);continue;}
  assert(granted==N::Granted&&take.state()==S::Entering);
  if(scenario==1)g.cars[77].driver=33;else g.cars[77].model=456;
  c.answer=host_car_ended;
  assert(take.tick(c,v,g,false,false,0,false,pos,t+2ms)==N::Refused);
  assert(g.abandoned==1&&!g.forgotten&&!g.cars[77].frozen);
  if(scenario==1)assert(g.cars[77].driver==33);
 }
}
int main(int argc,char** argv){if(argc!=2)return 2;const unsigned port=unsigned(std::strtoul(argv[1],nullptr,10));if(port<1024||port==27890||port==27891)return 2;
 return_safety();
#ifndef _WIN32
 setenv("LLMP_SYNC_AMBIENT_VEHICLES","1",1);
#else
 _putenv_s("LLMP_SYNC_AMBIENT_VEHICLES","1");
#endif
 const uint32_t futo=model_hash("futo"),kind=car_id(futo),me=1,body=2; // body: guest's ped in the host's game
 assert(kind);
 Client host,guest;Game H,G;G.guarded=true;HostWorldPublisher pub;HostCarGrants grants;GuestCarTake take;AmbientVehicleVisuals visuals;
 Pose hp{100,100,5,0},gp{104,100,5,0};uint32_t local_car=0,given=0;bool key=false,net=true,host_available=true;unsigned host_made=0;
 H.cars[7]={futo,{106,101,5,90}};H.cars[8]={futo,{160,101,5,90}};
 GuestCarTake::Notice said{},last{};unsigned boards=0;
 auto frame=[&](Clock::time_point now){
  host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(false,now);
  // Host game: publish every car that is empty and not the guest body's.
  pub.publish(host,hp,host_world_vehicles,now,[]{EntityPoolCut c{};c.failure=PoolFailure::None;return c;},[&]{EntityPoolCut c{};c.failure=PoolFailure::None;for(auto& [h,x]:H.cars)c.handles.push_back(h);return c;},
   [&](uint8_t,uint32_t h,WorldEntity& e){const auto& c=H.cars.at(h);if(c.driver||h==given)return HostRead::Excluded;e.model=c.model;e.x=c.p.x;e.y=c.p.y;e.z=c.p.z;e.heading=c.p.h;return HostRead::Eligible;},[](uint8_t,const EntityPoolCut&){return true;});
  auto usable=[&](uint32_t h,uint32_t ped){return H.cars.count(h)&&h!=given&&(!H.cars[h].driver||H.cars[h].driver==ped);};
  grants.tick(host,host_available,now,[&](uint64_t id)->std::optional<HostCarGrants::Car>{const auto v=pub.published_vehicle(id);if(!v)return std::nullopt;return HostCarGrants::Car{v->handle,v->model,H.cars[v->handle].p};},
   [&](const HostCarGrants::Car& c){return usable(c.handle,0);},[&](uint64_t,uint32_t){++boards;});
  const Remote* r=nullptr;for(const auto& p:host.peers)if(p.id==guest.identity())r=&p;
  if(r&&fresh_remote_driver(*r,r->id,kind,now)){
   if(!given){given=grants.adopt(r->id,futo,[&](uint32_t h){return usable(h,body);});if(given)H.cars[given].driver=body;else ++host_made;}
   if(given)H.cars[given].p={r->goal.x,r->goal.y,r->goal.z,r->goal.h};
  }else if(given&&(!r||!r->goal.car)){H.cars[given].driver=0;given=0;} // borrowed: left standing, never deleted
  if(!net)return;
  G.frame(now);
  Pose pose=gp;if(local_car){pose=G.cars[local_car].p;pose.car=kind;pose.owner=guest.identity();}
  guest.tick(pose,now,"127.0.0.1",port);guest.send_story_sample(false,now);
  visuals.focus(gp);visuals.members(guest.host_world_members(now));
  visuals.tick(guest.connected(now),host.identity(),guest.world_entities,now,
   [&](const WorldEntity& e)->AmbientVehicleAllocation{
     if(G.allocation.blocked(e.id))return {};
     const auto before=G.cut();const auto h=++G.next;G.cars[h]={e.model,{e.x,e.y,e.z,e.heading}};++G.made;
     assert(G.allocation.birth(e.id,h,e.model,before,G.cut(),now));return {h,false};},
   [&](uint32_t h,uint32_t m,AmbientVehicleWitness& w){return G.free(h,m)&&w.matches(G.position(h));},
   [&](uint32_t h,const WorldEntity& e,AmbientVehicleWitness& w)->bool{G.place(h,{e.x,e.y,e.z,e.heading});return w.observe_move({e.x,e.y,e.z,e.heading},G.position(h));},
   [&](uint32_t h,uint32_t m,const AmbientVehicleWitness&){if(G.free(h,m)){G.cars.erase(h);++G.deleted;}G.allocation.abandon(h);});
  last=take.tick(guest,visuals,G,guest.connected(now),key,local_car,local_car!=0,gp,now);key=false;if(last!=GuestCarTake::Notice::None)said=last;
 };
 auto until=[&](auto ok,int ms=6000){const auto end=Clock::now()+std::chrono::milliseconds(ms);while(Clock::now()<end){frame(Clock::now());if(ok())return true;std::this_thread::sleep_for(std::chrono::milliseconds(8));}return false;};
 auto run=[&](int ms){until([]{return false;},ms);};
 using S=GuestCarTake::State;using N=GuestCarTake::Notice;
 assert(until([&]{return G.cars.size()==2&&visuals.nearest_parked(gp,5.f).has_value();}));
 const auto made=G.made;
 // Taking: the same replica becomes the guest's car; the same host car follows.
 key=true;assert(until([&]{return take.state()==S::Entering;})&&boards==1);
 const uint32_t mine=take.handle();assert(mine&&G.cars[mine].model==futo&&!G.cars[mine].frozen&&G.entering==mine);
 run(400);assert(take.state()==S::Entering&&G.made==made&&!H.cars[7].driver); // polling keeps the grant while climbing in
 local_car=mine;G.cars[mine].driver=me;
 assert(until([&]{return given==7;}));assert(host_made==0);
 for(int i=0;i<60;++i){G.cars[mine].p.x+=.3f;gp=G.cars[mine].p;run(10);}
 assert(until([&]{return std::abs(H.cars[7].p.x-G.cars[mine].p.x)<.5f;}));
 run(1800); // several cuts later: still one car on each side, nothing made or deleted
 assert(G.made==made&&G.deleted==0&&H.cars.size()==2&&G.cars.size()==2&&host_made==0&&take.state()==S::Driving);
 // Getting out: no authoritative return ID exists in LLV1.
 const Pose returned_position=G.cars[mine].p;
 G.cars[mine].driver=0;local_car=0;said=N::None;
 assert(until([&]{return take.state()==S::Idle&&!given;}));
 assert(said==N::ReturnUnproven&&!GuestCarTake::authoritative_return_supported);
 assert(until([&]{const auto e=visuals.nearest_parked(gp,5.f);return e&&!visuals.uses(mine);}));
 assert(G.made==made+1&&G.deleted==0&&G.cars.size()==3&&!G.cars[mine].frozen&&!G.cars[mine].locked&&!H.cars[7].driver&&G.forgotten==1);
 assert(G.cars[mine].p.x==returned_position.x&&G.cars[mine].p.y==returned_position.y&&G.cars[mine].p.z==returned_position.z);
 // The host sits down first: refused, and the replica stays a replica.
 run(300);H.cars[7].driver=99;said=N::None;key=true;
 assert(until([&]{return said==N::Refused||said==N::NoCar;}));run(300);assert(take.state()==S::Idle&&!given);
 H.cars[7].driver=0;assert(until([&]{return visuals.nearest_parked(gp,5.f).has_value();}));
 // Granted but never entered: everything goes back, same handle.
 run(300);key=true;assert(until([&]{return take.state()==S::Entering;}));const auto held=take.handle();
 host_available=false;assert(until([&]{return take.state()==S::Idle;},9000));host_available=true;
 assert(G.cars.count(held)&&G.forgotten==1&&!H.cars[7].driver&&host_made==0);
 // Connection lost at the wheel: the guest keeps the car, the host gets its own back.
 assert(until([&]{return visuals.nearest_parked(gp,5.f).has_value();}));run(2300);key=true;
 assert(until([&]{return take.state()==S::Entering;}));const auto taken=take.handle();local_car=taken;G.cars[taken].driver=me;
 assert(until([&]{return given!=0;}));const auto lent=given;
 net=false;assert(until([&]{return !given;},12000));assert(H.cars.count(lent)&&!H.cars[lent].driver&&H.cars.size()==2&&H.deleted==0);
 net=true;run(1500);assert(G.cars.count(taken)&&G.cars[taken].driver==me); // rejoin never removes the player's car
 std::puts("LLV1 parked car hand-over: grant/drive same car, unproven return left ordinary, refusal, loss and rejoin PASS");
}
