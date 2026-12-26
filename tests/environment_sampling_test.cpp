// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){
 using namespace std::chrono;
 const auto t=Clock::now();
 EnvironmentFollower follower;
 EnvironmentState target{7,2,1,true,23,59,4,t};
 unsigned clocks=0,weathers=0,releases=0;
 auto clock=[&](unsigned h,unsigned m){assert(h==23&&m==59);++clocks;};
 auto weather=[&](unsigned w){assert(w==4);++weathers;};
 auto release=[&]{assert(weathers==releases+1);++releases;};
 assert(!follower.sample_due(false,target,t));
 assert(follower.sample_due(true,target,t));assert(!follower.sample_due(true,target,t+milliseconds(100)));
 follower.tick(true,target,99,0,1,t,true,clock,weather,release);assert(clocks==0);
 assert(follower.sample_due(true,target,t+milliseconds(750)));
 follower.tick(true,target,23,0,0xffffffffu,t+milliseconds(750),true,clock,weather,release);
 assert(clocks==1&&!weathers&&!releases); // failed weather read does not block clock
 target.seq=2;target.seen=t+seconds(3);
 assert(follower.sample_due(true,target,target.seen));follower.tick(true,target,23,0,1,target.seen,true,clock,weather,release);
 assert(clocks==2&&weathers==1&&releases==1);
 target.seq=3;target.seen=t+seconds(6);
 follower.tick(true,target,0,1,1,target.seen,true,clock,weather,release);
 assert(clocks==2&&weathers==1); // 2-minute wrap tolerance; don't repeat weather
 target.seq=4;target.seen=t+seconds(9);
 assert(!follower.sample_due(true,target,target.seen+milliseconds(1500)));
 assert(!follower.sample_due(true,target,target.seen-milliseconds(1)));
 assert(!follower.sample_due(false,target,target.seen)); // mode transition out
 target.seq=5;target.seen=t+seconds(14);
 assert(follower.sample_due(true,target,target.seen));
 follower.tick(true,target,23,0,1,target.seen,true,clock,weather,release);
 assert(clocks==3&&weathers==2&&releases==2);
 ModuleState module{};assert(environment_module_clear(module));
 for(int i=0;i<7;++i){auto m=module;switch(i){case 0:m.race_active=true;break;case 1:m.trial_active=true;break;case 2:m.cops_active=true;break;case 3:m.vip_active=true;break;case 4:m.zombie_active=true;break;case 5:m.job_active=true;break;case 6:m.job_draft=1;break;}assert(!environment_module_clear(m));}
 std::cout<<"Bounded environment sampling, clock without weather, weather cooldown and mode guards PASS\n";
 if(argc==1)return 0;
 assert(argc==2);const unsigned port=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));
 Client host,guest;Pose hp{10,10,5,0},gp{15,15,5,0};
 bool active=false,publish=true;
 auto tick=[&](auto now){host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(active,now);
  if(publish)host.send_environment(true,22,17,4,now);else host.withdraw_environment(now);
  guest.tick(gp,now,"127.0.0.1",port);guest.send_story_sample(false,now);
  if(guest.story(now).id==host.identity()&&host.identity()&&guest.identity()!=host.identity()){
   guest.request_environment(now);guest.send_environment(true,1,2,9,now);assert(guest.environment_due(now));
  }
 };
 auto until=[&](auto check){auto end=Clock::now()+seconds(6);while(Clock::now()<end){auto now=Clock::now();tick(now);if(check(now))return true;std::this_thread::sleep_for(milliseconds(25));}return false;};
 assert(until([&](auto now){return host.connected(now)&&host.story(now).id==host.identity();}));
 assert(until([&](auto now){auto e=guest.environment(now);return guest.connected(now)&&e.present&&e.id==host.identity()&&e.hour==22&&e.minute==17&&e.weather==4;}));
 publish=false;
 assert(until([&](auto now){return !guest.environment(now).present;}));
 publish=true;
 assert(until([&](auto now){return guest.environment(now).present;}));
 active=true;
 assert(until([&](auto now){return guest.story(now).active&&!guest.environment(now).present;}));
 std::cout<<"Real C++/Go relay host clock/weather sample, guest no publication, withdrawal and mission guards PASS\n";
}
