// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_minigames.h"
#include <cassert>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){
 assert(argc==2);unsigned port=unsigned(std::strtoul(argv[1],nullptr,10));
 Client host,guest;Pose pose{};MiniGamesMenu menu;
 unsigned sends=0;std::vector<std::string> text;
 auto pump=[&](bool receive_host){
  const auto now=Clock::now();
  if(receive_host){host.tick(pose,now,"127.0.0.1",port);host.send_story_sample(false,now);}
  guest.tick(pose,now,"127.0.0.1",port);
  if(host.story(now).id==host.identity())guest.send_story_sample(false,now);
  std::this_thread::sleep_for(std::chrono::milliseconds(25));
 };
 auto until=[&](auto condition,bool receive_host=true){
  const auto end=Clock::now()+std::chrono::seconds(4);
  while(Clock::now()<end){pump(receive_host);if(condition())return;}assert(false&&"loopback relay timed out");
 };
 auto frame=[&](std::initializer_list<int> keys={},bool toggled=false){
  const auto now=Clock::now();MiniGameKeyFrame input;
  for(int k:keys)input.hit[k]=true;
  text.clear();menu.frame_online(now,MiniAccess::Ready,host.modules(now),host.identity(),true,true,{500,500,20},input,toggled,
   [&](ModuleCommand cmd,uint16_t mask,uint8_t laps,const std::vector<ModulePoint>& pts){
    const auto sent=host.send_module(cmd,now,mask,laps,pts);if(sent)++sends;return sent;},
   [](float x,float y,float w,float h,unsigned r,unsigned g,unsigned b,unsigned a){
    assert(x>=0&&y>=0&&w>0&&h>0&&x+w<=1.001f&&y+h<=1.001f&&r<256&&g<256&&b<256&&a<256);},
   [&](float,float,const std::string& s,float,unsigned,unsigned,unsigned){text.push_back(s);});
 };
 auto has=[&](std::string_view value){return std::any_of(text.begin(),text.end(),[&](const auto& s){return s.find(value)!=std::string::npos;});};
 until([&]{const auto now=Clock::now();return host.modules(now).supported==module_supported&&guest.modules(now).supported==module_supported;});
 auto initial=host.modules(Clock::now());assert(initial.host==host.identity()&&initial.enabled==0);
 // Wait past the client's ordinary send throttle, then immediately withhold
 // host receives so its UI continues displaying the actual older mask.
 std::this_thread::sleep_for(std::chrono::milliseconds(130));
 menu.toggle();frame({},true);frame({0x0d});assert(sends==1);
 until([&]{return guest.modules(Clock::now()).enabled==module_gps;},false);
 assert(host.modules(Clock::now()).enabled==0);
 std::this_thread::sleep_for(std::chrono::milliseconds(130));
 menu.toggle();menu.toggle();frame({},true);frame({0x28});frame({0x0d});
 const auto wait=Clock::now()+std::chrono::milliseconds(500);
 while(Clock::now()<wait)pump(false);
 if(sends!=1||guest.modules(Clock::now()).enabled!=module_gps){
  std::cerr<<"F3 second toggle overwrote an earlier relay-confirmed mask from stale state\n";return 2;
 }
 assert(has("Waiting for server confirmation")||has("Configuration pending"));
 until([&]{return host.modules(Clock::now()).enabled==module_gps;});
 frame();assert(has("Configuration confirmed"));
 std::this_thread::sleep_for(std::chrono::milliseconds(130));
 frame({0x0d});assert(sends==2);
 until([&]{return guest.modules(Clock::now()).enabled==(module_gps|module_party|module_race)&&host.modules(Clock::now()).enabled==(module_gps|module_party|module_race);});
 frame();assert(has("Configuration confirmed"));
 // Move to Trial + Enter in the same key frame: should only move the cursor.
 std::this_thread::sleep_for(std::chrono::milliseconds(130));
 frame({0x28,0x0d});assert(sends==2);
 frame({0x0d});assert(sends==3);
 until([&]{auto m=guest.modules(Clock::now());return m.enabled==(module_gps|module_party|module_race|module_trial);});
 std::cout<<"F3 actual relay: stale configuration blocked, cumulative enabled mask and deliberate navigation preserved\n";
}
