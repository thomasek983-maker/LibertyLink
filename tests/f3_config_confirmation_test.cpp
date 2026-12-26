// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_minigames.h"
#include <cassert>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){
 const auto t=Clock::time_point{}+std::chrono::seconds(10);
 ModuleState s{};s.host=11;s.epoch=7;s.revision=3;s.supported=module_supported;s.seen=t;
 OnlineConfigWrite w;w.begin(s,11,module_gps,module_gps,t);
 assert(w.locked(t)&&w.status(t)==OnlineConfigStatus::Pending);
 auto observed=s;observed.enabled=module_gps;observed.seen=t+std::chrono::milliseconds(200);
 assert(!w.observe(observed,11)&&w.locked(observed.seen)); // same revision isn't confirmation
 observed.revision++;observed.enabled=module_jobs;assert(!w.observe(observed,11));
 assert(!w.observe({},0)&&w.locked(t+std::chrono::seconds(3))); // missing view never unlocks
 const auto timeout=t+std::chrono::seconds(3);assert(w.status(timeout)==OnlineConfigStatus::Unconfirmed);
 observed.seen=timeout;assert(!w.retry_allowed(observed,11,module_gps,timeout)); // unrelated mask
 observed.enabled=0;assert(!w.retry_allowed(observed,11,module_party|module_race,timeout));
 observed.race_active=true;assert(!w.retry_allowed(observed,11,module_gps,timeout));observed.race_active=false;
 assert(w.retry_allowed(observed,11,module_gps,timeout)&&w.expected()==module_gps);
 w.begin(observed,11,w.expected(),module_gps,timeout);assert(w.locked(timeout));
 observed.revision++;observed.enabled=module_gps;observed.seen=timeout-std::chrono::milliseconds(1);
 assert(!w.observe(observed,11)); // late old observation cannot unlock retry
 observed.seen=timeout+std::chrono::milliseconds(1);assert(w.observe(observed,11)&&!w.locked(observed.seen));
 w.begin(observed,11,module_gps|module_jobs,module_jobs,observed.seen);
 assert(!w.observe({},11)&&w.locked(observed.seen));
 observed.epoch++;assert(!w.observe(observed,11)&&w.status(observed.seen)==OnlineConfigStatus::Idle);
 w.begin(observed,11,module_jobs,module_jobs,observed.seen);
 assert(!w.observe({},22)&&w.status(observed.seen)==OnlineConfigStatus::Idle); // actual new identity
 // Sequence wrap follows the relay's serial arithmetic, not plain integer >=.
 observed.revision=0xffffffffu;observed.enabled=0;w.begin(observed,11,module_gps,module_gps,observed.seen);
 observed.revision=1;observed.enabled=module_gps;assert(w.observe(observed,11));
 // Actual F3 frame guard: deliberate retry of same option only, survives close,
 // stale/missing state, wrong mask and a re-rendered session revision.
 MiniGamesMenu menu;MiniGameKeyFrame keys;unsigned sends=0;uint16_t last=0;
 std::vector<std::string> lines;
 auto sender=[&](ModuleCommand cmd,uint16_t mask,uint8_t,const std::vector<ModulePoint>&){assert(cmd==ModuleCommand::Configure);++sends;last=mask;return true;};
 auto rect=[](float,float,float,float,unsigned,unsigned,unsigned,unsigned){};
 auto text=[&](float,float,const std::string& value,float,unsigned,unsigned,unsigned){lines.push_back(value);};
 auto frame=[&](ModuleState state,Clock::time_point now,std::initializer_list<int> in={}){keys.hit.fill(false);for(auto k:in)keys.hit[k]=true;lines.clear();menu.frame_online(now,MiniAccess::Ready,state,11,true,true,{500,500,20},keys,false,sender,rect,text);};
 auto has=[&](std::string_view value){return std::any_of(lines.begin(),lines.end(),[&](const auto& line){return line.find(value)!=std::string::npos;});};
 menu.toggle();frame(s,t,{0x0d});assert(sends==0); // must first render actual mask
 frame(s,t,{0x0d});assert(sends==1&&last==module_gps);
 menu.close_immediate();menu.reset_online();menu.toggle();frame({},t+std::chrono::seconds(1));frame(s,t+std::chrono::seconds(1),{0x0d});assert(sends==1);
 s.seen=timeout;s.revision++;frame(s,timeout,{0x28});frame(s,timeout,{0x0d});assert(sends==1); // different row forbidden
 frame(s,timeout,{0x26});frame(s,timeout,{0x0d});assert(sends==2&&last==module_gps); // exact explicit retry
 s.enabled=module_gps;s.revision++;s.seen=timeout+std::chrono::milliseconds(1);
 frame(s,s.seen);assert(has("Configuration confirmed")||czech_ui());
 frame(s,s.seen,{0x28});
 s.enabled=module_gps|module_jobs;s.revision++;frame(s,s.seen,{0x0d});assert(sends==2); // changed displayed mask: review first
 frame(s,s.seen,{0x0d});assert(sends==3&&last==(module_gps|module_jobs|module_party|module_race));
 if(argc!=2)return 0;
 unsigned port=unsigned(std::strtoul(argv[1],nullptr,10));assert(port>=1024&&port<=65535&&port!=27890&&port!=27891);
 Client host,guest;Pose pose{};MiniGamesMenu real;
 sends=0;lines.clear();
 auto pump=[&](bool receive_host){const auto now=Clock::now();if(receive_host){host.tick(pose,now,"127.0.0.1",port);host.send_story_sample(false,now);}guest.tick(pose,now,"127.0.0.1",port);if(host.story(now).id==host.identity())guest.send_story_sample(false,now);std::this_thread::sleep_for(std::chrono::milliseconds(25));};
 auto until=[&](auto condition,bool receive_host=true){const auto end=Clock::now()+std::chrono::seconds(4);while(Clock::now()<end){pump(receive_host);if(condition())return;}assert(false&&"loopback timed out");};
 auto actual=[&](std::initializer_list<int> in={}){const auto now=Clock::now();keys.hit.fill(false);for(auto k:in)keys.hit[k]=true;lines.clear();real.frame_online(now,MiniAccess::Ready,host.modules(now),host.identity(),true,true,{500,500,20},keys,false,[&](ModuleCommand cmd,uint16_t mask,uint8_t laps,const std::vector<ModulePoint>& points){bool sent=host.send_module(cmd,now,mask,laps,points);if(sent)++sends;return sent;},rect,text);};
 until([&]{return host.modules(Clock::now()).supported==module_supported&&guest.modules(Clock::now()).supported==module_supported;});
 assert(host.modules(Clock::now()).host==host.identity()&&host.modules(Clock::now()).enabled==0);
 std::this_thread::sleep_for(std::chrono::milliseconds(150));
 real.toggle();actual();actual({0x0d});assert(sends==1);
 until([&]{return guest.modules(Clock::now()).enabled==module_gps;},false);
 assert(host.modules(Clock::now()).enabled==0);
 std::this_thread::sleep_for(std::chrono::milliseconds(150));real.toggle();real.toggle();actual();actual({0x28});actual({0x0d});
 const auto wait=Clock::now()+std::chrono::milliseconds(450);while(Clock::now()<wait)pump(false);
 assert(sends==1&&guest.modules(Clock::now()).enabled==module_gps);
 until([&]{return host.modules(Clock::now()).enabled==module_gps;});actual();assert(has("Configuration confirmed")||czech_ui());
 std::this_thread::sleep_for(std::chrono::milliseconds(150));actual({0x0d});assert(sends==2);
 const auto expected=uint16_t(module_gps|module_party|module_race);
 until([&]{return host.modules(Clock::now()).enabled==expected&&guest.modules(Clock::now()).enabled==expected;});actual();
 std::this_thread::sleep_for(std::chrono::milliseconds(150));actual({0x28,0x0d});assert(sends==2);actual({0x0d});assert(sends==3);
 until([&]{return guest.modules(Clock::now()).enabled==(expected|module_trial);});
 std::cout<<"F3 stale mask, exact cumulative toggles, close/reopen and deliberate navigation passed\n";
}
