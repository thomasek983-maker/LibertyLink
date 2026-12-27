// SPDX-License-Identifier: GPL-3.0-only
// Real C++ clients and the real relay; only the two games' wanted levels are fakes.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#undef NDEBUG
#include <cassert>
#include <iostream>
#include <thread>
using namespace llmp_native;
struct Game {unsigned stars=0,raises=0,clears=0;bool stuck=false;Pose at;GuestLaw guest;HostLaw host;};
int main(int argc,char** argv){
 if(argc!=2)return 2;
#ifdef _WIN32
 _putenv_s("LLMP_SYNC_LAW","1");
#else
 setenv("LLMP_SYNC_LAW","1",1);
#endif
 const unsigned port=unsigned(std::strtoul(argv[1],nullptr,10));using std::chrono::milliseconds;
 { // rules without a network
  GuestLaw g;HostStoryState h{9,4,false,Clock::now()};auto t=Clock::now();unsigned sent=0,clears=0;CrimeReport last{};
  auto go=[&](bool ok,std::optional<uint8_t> stars,std::optional<CrimeReport> r){g.tick(ok,5,h,stars,r,t,[&](const CrimeReport& c){++sent;last=c;},[&]{++clears;});t+=milliseconds(300);};
  go(true,std::nullopt,{});go(false,3,{});go(true,0,{});assert(!sent);
  go(true,2,{});assert(sent==1&&last.level==2);const auto first=last;
  auto wrong=first;++wrong.incident;go(true,2,wrong);wrong=first;wrong.level=1;go(true,2,wrong);wrong=first;++wrong.epoch;go(true,2,wrong);assert(!clears);
  go(true,4,first);assert(!clears&&last.level==4&&last.incident!=first.incident); // more stars than were taken over
  go(true,4,first);assert(!clears);go(false,4,last);assert(!clears&&!g.open().incident); // mission or menu: keep them
  go(true,4,last);assert(!clears);go(true,4,last);assert(clears==1);
  const auto n=sent;go(true,4,last);assert(sent==n&&clears==1); // the clear has not shown yet
  HostLaw host;HostStoryState mine{9,4,false,t};unsigned raises=0,answers=0;
  auto serve=[&](bool ok,std::optional<uint8_t> stars,CrimeReport r){host.tick(ok,9,mine,stars,{r},t,[&](uint8_t){++raises;},[&](const CrimeReport&){++answers;});};
  CrimeReport r{5,9,4,77,3};serve(false,0,r);serve(true,std::nullopt,r);assert(!raises&&!answers);
  serve(true,0,r);assert(raises==1&&!answers);serve(true,0,r);assert(raises==1&&!answers); // e.g. "never wanted": no claim
  t+=milliseconds(1600);serve(true,5,r);assert(!answers); // an unrelated later rise is no proof
  r.incident=78;serve(true,5,r);assert(raises==1&&answers==1);serve(true,0,r);assert(raises==1&&answers==2); // repeat of a done one
 }
 Client hc,gc,lc;Game h,g,l;h.at={10,10,5,0};g.at={30,10,5,0};l.at={50,10,5,0};bool story=false,host_plays=true,host_serves=true;
 auto stars=[](const Game& x){return std::optional<uint8_t>(uint8_t(x.stars));};
 auto side=[&](Client& c,Game& x,bool law,bool mission){
  const auto t=Clock::now();c.tick(x.at,t,"127.0.0.1",port);c.send_story_sample(mission,t);const auto s=c.story(t);const bool ok=law&&c.connected(t)&&s.id&&!s.active;
  if(c.wanted_due(t))c.send_wanted(s.id==c.identity(),x.stars,t);
  x.guest.tick(ok,c.identity(),s,stars(x),c.crime_receipt(),t,[&](const CrimeReport& r){c.send_crime(r,t);},[&]{++x.clears;x.stars=0;});
  x.host.tick(ok,c.identity(),s,stars(x),c.take_crimes(),t,[&](uint8_t v){++x.raises;if(!x.stuck)x.stars=v;},[&](const CrimeReport& r){c.confirm_crime(r,t);});
 };
 auto run=[&](milliseconds limit,auto done){const auto stop=Clock::now()+limit;while(Clock::now()<stop){side(hc,h,host_plays,story);if(host_serves)side(gc,g,true,false),side(lc,l,true,false);if(done())return true;std::this_thread::sleep_for(milliseconds(10));}return false;};
 host_serves=false;assert(run(milliseconds(6000),[&]{return hc.story(Clock::now()).id==hc.identity()&&hc.identity();}));host_serves=true;
 assert(run(milliseconds(6000),[&]{const auto t=Clock::now();return gc.story(t).id==hc.identity()&&lc.story(t).id==hc.identity();}));
 // The guest's three stars become the host's, once, and everybody sees them.
 g.stars=3;assert(run(milliseconds(4000),[&]{return g.clears==1;}));assert(h.stars==3&&h.raises==1&&g.stars==0);
 assert(run(milliseconds(3000),[&]{const auto w=gc.host_wanted(Clock::now());return w.present&&w.level==3;}));
 // Fewer stars than the host has: taken over without touching the host.
 run(milliseconds(2100),[]{return false;});g.stars=2;assert(run(milliseconds(4000),[&]{return g.clears==2;}));assert(h.stars==3&&h.raises==1);
 // Two guests at once.
 run(milliseconds(2100),[]{return false;});h.stars=0;g.stars=2;l.stars=4;assert(run(milliseconds(5000),[&]{return g.clears==3&&l.clears==1;}));assert(h.stars==4);
 // Too far apart, a host that cannot be wanted, a busy host and a host mission
 // all leave the guest's own stars alone.
 run(milliseconds(2100),[]{return false;});h.stars=0;const auto raises=h.raises;g.at.x=400;run(milliseconds(300),[]{return false;});g.stars=3;
 assert(!run(milliseconds(1200),[&]{return g.clears!=3||h.raises!=raises;}));g.stars=0;g.at.x=30;run(milliseconds(300),[]{return false;});
 h.stuck=true;g.stars=3;assert(!run(milliseconds(1800),[&]{return g.clears!=3;}));assert(h.raises==raises+1&&g.stars==3);g.stars=0;run(milliseconds(100),[]{return false;});h.stuck=false;
 host_plays=false;g.stars=2;assert(!run(milliseconds(900),[&]{return g.clears!=3;}));host_plays=true;assert(run(milliseconds(3000),[&]{return g.clears==4;}));assert(h.stars==2);
 run(milliseconds(2100),[]{return false;});story=true;assert(run(milliseconds(4000),[&]{return gc.story(Clock::now()).active;}));h.stars=0;g.stars=5;
 assert(!run(milliseconds(1200),[&]{return g.clears!=4||h.stars;}));assert(g.stars==5);
 std::cout<<"Shared law: guest stars move to the host once and only after its readback; distance, mission, busy and immune host leave them PASS\n";
}
