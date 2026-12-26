// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){
 if(argc!=2)return 2;
 const unsigned port=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));
 Client host,guest,legacy;Pose p{10,10,5,0},q{14,14,5,0},r{18,18,5,0};
 // Establish the local host before registering additional loopback peers.
 const auto boot_deadline=Clock::now()+std::chrono::seconds(6);
 bool host_ready=false;while(Clock::now()<boot_deadline){auto t=Clock::now();host.tick(p,t,"127.0.0.1",port);host.send_story_sample(false,t);if(host.connected(t)&&host.story(t).id==host.identity()){host_ready=true;break;}std::this_thread::sleep_for(std::chrono::milliseconds(25));}
 assert(host_ready);
 auto tick=[&](Clock::time_point t,bool story_active,bool publish,unsigned level){
  host.tick(p,t,"127.0.0.1",port);host.send_story_sample(story_active,t);if(publish)host.send_wanted(true,level,t);
  guest.tick(q,t,"127.0.0.1",port);guest.send_story_sample(false,t);guest.send_wanted(true,6,t); // guest API converts any present argument to poll
  legacy.tick(r,t,"127.0.0.1",port); // ordinary older-peer traffic; does not know LLPW
 };
 auto until=[&](bool active,bool publish,unsigned level,auto check){
  auto deadline=Clock::now()+std::chrono::seconds(6);while(Clock::now()<deadline){auto t=Clock::now();tick(t,active,publish,level);if(check(t))return true;std::this_thread::sleep_for(std::chrono::milliseconds(25));}return false;
 };
 auto seen=[&](Clock::time_point t,unsigned level){auto v=guest.host_wanted(t);return guest.connected(t)&&legacy.connected(t)&&v.present&&v.id==host.identity()&&v.level==level;};
 assert(until(false,true,0,[&](auto t){return seen(t,0);}));
 assert(until(false,true,4,[&](auto t){return seen(t,4);}));
 // Keep actual LLN3/story and polls flowing. Stop only original wanted data;
 // repeated replies must not make its age fresh, nor accept the guest's 6.
 assert(until(false,false,0,[&](auto t){return host.connected(t)&&guest.connected(t)&&legacy.connected(t)&&guest.story(t).id==host.identity()&&!guest.host_wanted(t).present;}));
 assert(until(false,true,2,[&](auto t){return seen(t,2);}));
 assert(until(true,true,6,[&](auto t){return guest.story(t).active&&!guest.host_wanted(t).present;}));
 assert(until(false,true,1,[&](auto t){return seen(t,1);}));
 host.withdraw_wanted(Clock::now());assert(until(false,false,0,[&](auto t){return !guest.host_wanted(t).present&&guest.connected(t);}));
 assert(!legacy.host_wanted(Clock::now()).present);
 std::cout<<"Native host read-only wanted sample, zero, expiry, mission epoch and withdrawal over real C++/Go UDP passed\n";
}
