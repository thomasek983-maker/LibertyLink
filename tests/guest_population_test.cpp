// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_host_world.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <map>
using namespace llmp_native;using namespace std::chrono_literals;
int main(){
 GuestPopulation g;std::vector<float> calls;bool natives=true;auto now=Clock::now();
 auto set=[&](float d){if(!natives)return false;calls.push_back(d);return true;};
 GuestPopulationProof ok{};ok.guest=ok.playable=ok.wanted_clear=ok.host_fresh=true;
 HostWorldCoverage c{};c.flags=host_world_all;c.region.radius=110;c.region.x=40;
 for(uint64_t i=1;i<=6;++i){WorldEntity e{};e.id=i;e.kind=i<4?WorldPed:WorldVehicle;e.x=float(i*9);c.records.push_back(e);ok.proven.push_back(e);}
 {WorldEntity away{};away.id=99;away.kind=WorldPed;away.x=61;c.records.push_back(away);} // outside the needed surroundings
 ok.cover=c;
 g.finish(false,now,set);assert(calls.empty()); // never touches the game unless it thinned it
 assert(g.wanted(ok,now));
 // One missing piece of evidence is enough to keep the guest's own world.
 for(int m=0;m<10;++m){auto p=ok;if(m==0)p.guest=false;if(m==1)p.playable=false;if(m==2)p.wanted_clear=false;if(m==3)p.host_fresh=false;
  if(m==4)p.cover.reset();if(m==5)p.cover->flags=host_world_peds;if(m==6)p.proven.pop_back();if(m==7)p.cover->region.radius=30;if(m==8)p.cover->region.x=60;if(m==9)p.own.x=NAN;
  GuestPopulation fresh;assert(!fresh.wanted(p,now));}
 {auto p=ok;p.proven={p.proven.front()};GuestPopulation fresh;assert(!fresh.wanted(p,now));} // the reported case: one of many
 {auto p=ok;p.cover->region.omitted=2;GuestPopulation fresh;assert(!fresh.wanted(p,now));}
 {auto p=ok;p.proven.front().x+=10;GuestPopulation fresh;assert(!fresh.wanted(p,now));}
 // An empty but fully covered neighbourhood is complete too.
 {auto p=ok;p.cover->records.clear();p.proven.clear();GuestPopulation fresh;assert(fresh.wanted(p,now));}
 g.finish(true,now,set);assert(calls==std::vector<float>{0.f}&&g.thinned());
 g.finish(true,now+16ms,set);assert(calls.size()==1);
 g.finish(true,now+3s,set);assert(calls.size()==2);
 // Thinned: one short gap is bridged, a lasting one restores, danger at once.
 auto gap=ok;gap.cover.reset();
 assert(g.wanted(ok,now+4s)&&g.wanted(gap,now+4400ms)&&!g.wanted(gap,now+4600ms));
 assert(g.wanted(ok,now+5s));{auto p=ok;p.playable=false;assert(!g.wanted(p,now+5s)&&!g.wanted(gap,now+5s));}
 // Lost natives keep the obligation; the restore happens exactly once.
 natives=false;g.finish(false,now,set);assert(g.thinned()&&calls.size()==2);
 natives=true;g.finish(false,now,set);assert(!g.thinned()&&calls.back()==1.f&&calls.size()==3);
 g.finish(false,now,set);assert(calls.size()==3);
 // The rehearsal names the obstacle and never thins anything.
 {MirrorRehearsal r;GuestPopulation v;auto t=now+100s;std::optional<std::string> line;auto run=[&](const GuestPopulationProof& p,int ms){for(int i=0;i<ms;i+=20){t+=20ms;if(auto l=r.frame(v.verdict(p),t))line=l;}};
  run(ok,5100);assert(line&&line->find("ready 100%")==0&&line->find("mostly")==std::string::npos);line.reset();
  auto p=ok;p.cover->region.omitted=3;run(p,1000);run(ok,4100);assert(line&&line->find("host left entities out (3)")!=std::string::npos&&line->find("longest gap 1020 ms")!=std::string::npos);line.reset();
  r={};p=ok;p.proven.erase(p.proven.begin());p.cover->records[0].model=77;run(p,5100);assert(line&&line->find("ready 0%")!=std::string::npos&&line->find("person model 77 at 9 m")!=std::string::npos);
  r={};line.reset();p=ok;p.host_fresh=false;run(p,5100);assert(line&&line->find("host silent")!=std::string::npos);line.reset();t+=10s;run(ok,4000);assert(!line&&!v.thinned());}
 // Read-only diagnostic: recovery closes the gap at the recovered proof,
 // uninterrupted blocked duration survives report boundaries, and incomplete
 // proof windows do not masquerade as ready samples after a short reconnect.
 {const MirrorVerdict good{},bad{MirrorBlock::NotShown,1};
  const auto t=Clock::now();std::optional<std::string> line;
  {MirrorRehearsal m;
   for(int i=0;i<=500;++i){auto l=m.frame((i>=100&&i<110)?bad:good,t+i*10ms);if(l)line=l;}
   assert(line&&line->find("longest gap 110 ms")!=std::string::npos);}
  {MirrorRehearsal m;line.reset();
   for(int i=0;i<=1000;++i){auto l=m.frame(bad,t+i*10ms);if(l)line=l;}
   assert(line&&line->find("longest gap 10000 ms")!=std::string::npos);}
  {MirrorRehearsal m;line.reset();
   for(int i=0;i<=200;++i)assert(!m.frame(good,t+i*10ms,7,9,1));
   // Real RAII early exit, without ever reaching a proof sample.
   {MirrorRehearsalFrame skipped{m};}
   for(int i=250;i<750;++i)assert(!m.frame(bad,t+i*10ms,7,9,1));
   line=m.frame(bad,t+7500ms,7,9,1);
   assert(line&&line->find("ready 0% of 501 sampled frames")!=std::string::npos&&line->find("prior incomplete windows discarded: 1")!=std::string::npos);}
  {MirrorRehearsal m;line.reset();
   for(int i=0;i<=200;++i)assert(!m.frame(good,t+i*10ms,7,9,1));
   for(int i=201;i<701;++i)assert(!m.frame(bad,t+i*10ms,7,9,2));
   line=m.frame(bad,t+7010ms,7,9,2);
   assert(line&&line->find("ready 0% of 501 sampled frames")!=std::string::npos&&line->find("prior incomplete windows discarded: 1")!=std::string::npos);}
  {MirrorRehearsal m;line.reset();
   for(int i=0;i<=200;++i)assert(!m.frame(good,t+i*10ms,7,9,1));
   for(int i=600;i<1100;++i)assert(!m.frame(good,t+i*10ms,7,9,1));
   line=m.frame(good,t+11000ms,7,9,1);
   assert(line&&line->find("ready 100% of 501 sampled frames")!=std::string::npos&&line->find("longest unobserved span 4000 ms")!=std::string::npos);}
 }
 // Any early return from the frame restores.
 auto frame=[&](bool early){GuestPopulationFrame f{g,set};if(early)return;f.want=true;};
 frame(false);assert(g.thinned());frame(true);assert(!g.thinned()&&calls.back()==1.f);
 // Cleaner: only proven candidates, only close by, three per pass, only while complete.
 struct World{std::map<uint32_t,Pose> peds,cars;std::vector<uint32_t> keep;unsigned asked=0,turn=0;
  uint32_t pick(std::map<uint32_t,Pose>& m){++asked;if(m.empty())return 0;auto it=m.begin();std::advance(it,turn++%m.size());return it->first;}
  uint32_t ped(Pose,float){return pick(peds);}uint32_t car(Pose,float){return pick(cars);}
  bool removable(std::map<uint32_t,Pose>& m,uint32_t h,Pose& at){if(std::find(keep.begin(),keep.end(),h)!=keep.end())return false;at=m.at(h);return true;}
  bool removable_ped(uint32_t h,Pose& at){return removable(peds,h,at);}bool removable_car(uint32_t h,Pose& at){return removable(cars,h,at);}
  SceneErase erase_ped(uint32_t h,Pose){peds.erase(h);return SceneErase::Confirmed;}SceneErase erase_car(uint32_t h,Pose){cars.erase(h);return SceneErase::Confirmed;}} w;
 for(uint32_t i=1;i<=20;++i){w.peds[i]={float(i),0,0,0};w.cars[100+i]={float(i),5,0,0};}
 w.peds[50]={200,0,0,0};w.cars[150]={200,0,0,0};w.keep={3,103}; // far away; a player's, mission or on-screen one
 GuestSceneCleaner cleaner;cleaner.tick(false,{},now,w);assert(!w.asked);
 cleaner.tick(true,{},now,w);assert(w.peds.size()+w.cars.size()==42-3);cleaner.tick(true,{},now+300ms,w);assert(w.peds.size()+w.cars.size()==39);
 for(int i=1;i<200;++i)cleaner.tick(true,{},now+i*700ms,w);
 assert(w.peds.size()==2&&w.cars.size()==2&&w.peds.count(3)&&w.peds.count(50)&&w.cars.count(103)&&w.cars.count(150));
 // Native writes that could not be confirmed never increment counts or retry
 // raw identity, even after the next interval. Unrelated identities remain usable.
 {struct Unknown{unsigned writes=0;uint32_t active=12;uint32_t car(Pose,float){return active;}uint32_t ped(Pose,float){return 0;}bool removable_car(uint32_t,Pose& at){at={1,0,0,0};return true;}bool removable_ped(uint32_t,Pose&){return false;}SceneErase erase_car(uint32_t h,Pose){++writes;return h==12?SceneErase::Unconfirmed:SceneErase::Confirmed;}SceneErase erase_ped(uint32_t,Pose){return SceneErase::Skipped;}} u;GuestSceneCleaner c;c.tick(true,{},now,u);assert(u.writes==1&&!c.removed_cars);c.tick(true,{},now+1s,u);assert(u.writes==1&&!c.removed_cars);u.active=13;c.tick(true,{},now+2s,u);assert(u.writes==2&&c.removed_cars==1);}
 std::puts("guest population: complete proven scene only, bounded gap, restore, bounded cleanup PASS");
}
