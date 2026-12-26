// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_menu.h"
#include <cassert>
#include <string_view>
#include <iostream>
using namespace llmp_native;
int main(){
 const auto now=Clock::now();
 const HostStoryState host{7,3,true,now}, next{7,4,true,now}, other{9,3,true,now};
 GuestMissionGate gate;
 using S=GuestGuardStatus;
 const auto status=[&](bool enabled=true,bool joined=true,bool connected=true,uint64_t self=8,HostStoryState authority=HostStoryState{7,3,true,{}}){
  return gate.status(enabled,joined,connected,self,authority);
 };
 assert(status(false)==S::Disabled);
 assert(status(true,false)==S::Idle);
 assert(status()==S::HooksUnconfirmed);
 gate.set_available(true);assert(status()==S::HooksUnconfirmed);
 gate.set_launch_available(true);assert(status()==S::AwaitingAuthority);
 gate.frame(true,true,false,8,{});assert(status()==S::AwaitingAuthority);
 assert(status(true,true,false)==S::AwaitingAuthority);
 assert(status(true,true,true,0)==S::AwaitingAuthority);
 assert(status(true,true,true,8,{})==S::AwaitingAuthority);
 gate.frame(true,true,true,8,host);
 assert(gate.block("main")&&gate.confirmed_guest());
 assert(status()==S::GuestGateReady);
 assert(status(true,true,true,8,next)==S::AwaitingAuthority);
 assert(status(true,true,true,8,other)==S::AwaitingAuthority);
 assert(status(true,true,true,7,host)==S::AwaitingAuthority);
 assert(std::string_view(guest_guard_status_detail(status(),false)).find("saves unverified")!=std::string_view::npos);
 assert(std::string_view(guest_guard_status_detail(status(),true)).find("savy neovereny")!=std::string_view::npos);
 gate.set_launch_available(false);assert(status()==S::HooksUnconfirmed);
 gate.set_launch_available(true);assert(status()==S::GuestGateReady);
 gate.observe_local_story(true,true);assert(status()==S::Conflict&&!gate.confirmed_guest());
 gate.frame(true,true,false,8,{});assert(status()==S::AwaitingAuthority);
 gate.frame(true,true,true,8,next);assert(status(true,true,true,8,next)==S::Conflict);
 gate.frame(true,false,false,8,{});assert(status(true,false)==S::Idle);
 gate.frame(true,true,true,7,host);assert(status(true,true,true,7,host)==S::LocalHost);
 assert(!gate.block("main")&&!gate.confirmed_guest());
 gate.frame(true,true,true,8,host);assert(status()==S::GuestGateReady);
 gate.frame(false,true,true,8,host);assert(status(false)==S::Disabled);
 assert(!gate.block("main")&&!gate.confirmed_guest());
 for(const auto item:{S::Disabled,S::Idle,S::HooksUnconfirmed,S::AwaitingAuthority,S::LocalHost,S::Conflict,S::GuestGateReady})
  for(bool cs:{false,true}) assert(std::string_view(guest_guard_status_detail(item,cs)).size()>0);
 // Actual F10 shared renderer with programmatic open(false), never discovery
 // or connect; move to Session and scroll the non-action diagnostic into view.
#ifndef _WIN32
 unsetenv("LLMP_SYNC_MISSION_RESULTS");unsetenv("LLMP_HOST_STORY_GUARD");setenv("LLMP_UI_LANGUAGE","en",1);
 Menu menu;Client client;menu.init("127.0.0.1",12345,false,DiscoveryScope::LoopbackOnly);
 menu.toggle(false);std::vector<std::string> labels;
 const auto frame=[&](int k){
  labels.clear();menu.frame(client,Clock::now(),[&](int code){return code==k;},
   [](float,float,float,float,unsigned,unsigned,unsigned,unsigned){},
   [&](float,float,const std::string& value,float,unsigned,unsigned,unsigned){labels.push_back(value);});
 };
 frame(0x27);for(int i=0;i<7;++i)frame(0x28);
 const auto has=[&](std::string_view expected){return std::find(labels.begin(),labels.end(),expected)!=labels.end();};
 assert(has("Local guest story guard")&&has("Opt-in guard disabled"));
 // Enter on status row is informational, cannot connect or change guard.
 frame(0x0d);assert(menu.open()&&!menu.active());
#endif
 std::cout<<"GUEST GUARD STATUS: actual hooks, frame authority identity, conflict, bilingual save warning PASS\n";
}
