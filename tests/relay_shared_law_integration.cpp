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
 { // rules without a network (exact production classes, fake native readback)
  GuestLaw g;HostStoryState h{9,4,false,Clock::now()};auto t=Clock::now();unsigned sent=0,clears=0;bool clear_allowed=true;CrimeReport last{};
  auto go=[&](bool ok,std::optional<uint8_t> stars,std::optional<CrimeReceipt> r){g.tick(ok,5,h,stars,r,t,[&](const CrimeReport& c){++sent;last=c;},[&]{if(!clear_allowed)return false;++clears;return true;});t+=milliseconds(300);};
  auto receipt=[&](CrimeReport r){return CrimeReceipt{r,t};};
  go(true,std::nullopt,{});go(false,3,{});go(true,0,{});assert(!sent);
  go(true,2,{});assert(sent==1&&last.level==2);const auto first=last;
  auto wrong=first;++wrong.incident;go(true,2,receipt(wrong));wrong=first;wrong.level=1;go(true,2,receipt(wrong));wrong=first;++wrong.epoch;go(true,2,receipt(wrong));assert(!clears);
  go(true,4,receipt(first));assert(!clears&&last.level==4&&last.incident!=first.incident);
  go(true,4,receipt(first));assert(!clears);go(false,4,receipt(last));assert(!clears&&!g.open().incident);
  go(true,4,receipt(last));assert(!clears);
  clear_allowed=false;go(true,4,receipt(last));assert(!clears&&g.open().incident==last.incident);
  clear_allowed=true;go(true,4,receipt(last));assert(clears==1);
  const auto n=sent;go(true,4,receipt(last));assert(sent==n&&clears==1);
  go(true,0,{});t+=milliseconds(2100);go(true,3,{});const auto late=last;
  auto stale=receipt(late);t+=milliseconds(1600);go(true,3,stale);assert(clears==1);
  t+=milliseconds(1600);go(true,3,receipt(late));assert(clears==1&&g.open().incident==late.incident); // no late clear or automatic rotation
  const auto exhausted=sent;go(true,3,{});assert(sent==exhausted);
  auto wronghost=receipt(late);h.id=10;go(true,3,wronghost);assert(clears==1&&!g.open().incident);
  // Client receive ordering continues across frame drains. Duplicate retry
  // is accepted but can never overwrite the new incident.
  CrimeInbox inbox;CrimeReport r{5,9,4,77,3};auto newer=r;++newer.incident;
  assert(inbox.accept(r)&&inbox.accept(newer)&&!inbox.accept(r));
  auto conflict=newer;conflict.level=4;assert(!inbox.accept(conflict));
  auto cut=inbox.take();assert(cut.size()==1&&cut[0]==newer);
  assert(!inbox.accept(r)&&inbox.accept(newer)&&inbox.take()[0]==newer);
  std::optional<CrimeReceipt> cached;
  assert(accept_crime_receipt(cached,newer,t));const auto seen=cached->seen;
  assert(!accept_crime_receipt(cached,r,t+milliseconds(100))&&!accept_crime_receipt(cached,newer,t+milliseconds(100))&&cached->seen==seen);
  HostLaw host;HostStoryState mine{9,4,false,t};unsigned raises=0,answers=0,last_answer=0;bool raise_allowed=true;
  auto serve=[&](bool ok,std::optional<uint8_t> stars,CrimeReport report){host.tick(ok,9,mine,stars,{report},t,[&](uint8_t){if(!raise_allowed)return false;++raises;return true;},[&](const CrimeReport& c){++answers;last_answer=c.level;});};
  serve(false,0,r);serve(true,std::nullopt,r);assert(!raises&&!answers);
  raise_allowed=false;serve(true,0,r);assert(!raises&&!answers);
  raise_allowed=true;serve(true,0,r);assert(raises==1&&!answers);serve(true,0,r);assert(raises==1&&!answers);
  t+=milliseconds(1600);serve(true,5,r);assert(!answers); // unrelated later rise is no proof
  serve(true,5,newer);assert(raises==1&&answers==1&&last_answer==5);
  serve(true,4,newer);assert(answers==2&&last_answer==4); // retry from current readback
  serve(false,4,newer);serve(true,0,newer);serve(true,5,newer);assert(answers==2);
  serve(true,0,r);serve(true,5,conflict);assert(raises==1&&answers==2); // delayed/conflicting incident cannot re-raise
  ++newer.incident;serve(true,5,newer);assert(answers==3);
  t+=milliseconds(1600);serve(true,5,newer);assert(answers==3);
  std::cout<<"Shared law production classes: stale/reordered/denied/expired proof rejected; current readback retry PASS\n";
 }
 Client hc,gc,lc;Game h,g,l;h.at={10,10,5,0};g.at={30,10,5,0};l.at={50,10,5,0};bool story=false,host_plays=true,host_serves=true;
 auto stars=[](const Game& x){return std::optional<uint8_t>(uint8_t(x.stars));};
 auto side=[&](Client& c,Game& x,bool law,bool mission){
  const auto t=Clock::now();c.tick(x.at,t,"127.0.0.1",port);c.send_story_sample(mission,t);const auto s=c.story(t);const bool ok=law&&c.connected(t)&&s.id&&!s.active;
  if(c.wanted_due(t))c.send_wanted(s.id==c.identity(),x.stars,t);
  x.guest.tick(ok,c.identity(),s,stars(x),c.crime_receipt(),t,[&](const CrimeReport& r){c.send_crime(r,t);},[&]{++x.clears;x.stars=0;return true;});
  x.host.tick(ok,c.identity(),s,stars(x),c.take_crimes(),t,[&](uint8_t v){++x.raises;if(!x.stuck)x.stars=v;return true;},[&](const CrimeReport& r){c.confirm_crime(r,t);});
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
