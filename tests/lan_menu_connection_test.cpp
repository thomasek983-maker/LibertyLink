// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_menu.h"
#include <cassert>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv) {
 assert(argc==3);
 const unsigned port=unsigned(std::strtoul(argv[1],nullptr,10));
 const std::filesystem::path request=argv[2];assert(!std::filesystem::exists(request));
 Client host,guest;Menu menu;menu.init("127.0.0.1",port,true,DiscoveryScope::LoopbackOnly);
 menu.controls("127.0.0.1",port==65535?port-1:port+1,request,"0123456789abcdef0123456789abcdef");
 menu.join_configured(host);Pose pose{};
 std::vector<std::string> words;
 auto step=[&](std::initializer_list<int> keys={},bool pump=true) {
  auto now=Clock::now();
  if(pump){
   if(menu.active()) host.tick(pose,now,menu.target().ip.c_str(),menu.target().port);
   guest.tick(pose,now,"127.0.0.1",port);
   if(menu.active())host.send_story_sample(false,now);
   if(host.story(now).id==host.identity())guest.send_story_sample(false,now);
  }
  words.clear();
  menu.frame(host,now,[&](int k){return std::find(keys.begin(),keys.end(),k)!=keys.end();},
    [](float x,float y,float w,float h,unsigned r,unsigned g,unsigned b,unsigned a){
      assert(x>=0&&y>=0&&x+w<=1.001f&&y+h<=1.001f&&w>0&&h>0&&r<256&&g<256&&b<256&&a<256);
    },[&](float,float,const std::string& s,float,unsigned,unsigned,unsigned){words.push_back(s);});
  std::this_thread::sleep_for(std::chrono::milliseconds(25));
 };
 auto has=[&](std::string_view label){return std::find(words.begin(),words.end(),label)!=words.end();};
 auto until=[&](auto cond){auto end=Clock::now()+std::chrono::seconds(5);while(Clock::now()<end){step();if(cond())return;}assert(false&&"actual relay timed out");};
 until([&]{auto now=Clock::now();return host.host_permissions(now).supported==aclAll&&guest.host_permissions(now).supported==aclAll&&host.identity()==host.story(now).id;});
 const auto host_id=host.identity(),guest_id=guest.identity();assert(host_id&&guest_id&&host_id!=guest_id);
 // Preserve a real authority grant, not just the client's active flag.
 until([&]{return host.send_acl(ACLCommand::SetPlayer,Clock::now(),aclHeal,guest_id);});
 until([&]{return guest.trainer_rights(Clock::now())==aclHeal;});
 step({0x79});assert(menu.open());
 step({0x0d},false);
 if(!menu.open()||!host.connected(Clock::now())||host.identity()!=host_id){
   std::cerr<<"F10 default Enter destroyed the live session/identity\n";return 2;
 }
 step();assert(has("SESSION CONTROLS")&&host.identity()==host_id);
 step({0x25});assert(has("Current LAN session")&&has("Disconnect before hosting"));
 step({0x28});step({0x28});step({0x0d});step();
 assert(menu.active()&&menu.open()&&host.identity()==host_id&&!std::filesystem::exists(request));
 assert(guest.trainer_rights(Clock::now())==aclHeal);
 // Deliberately leave via Session. Moving to Disconnect + Enter in the same frame
 // is not equivalent to selecting it and explicitly confirming.
 step({0x27});for(int i=0;i<4;++i)step({0x28});
 step({0x28,0x0d});assert(menu.active()&&host.identity()==host_id);
 step({0x0d},false);assert(!menu.active()&&!host.connected(Clock::now())&&host.identity()==0);
 step({},false);assert(has("Quick connect")&&has("Disconnected"));
 // A new join remains an explicit action; F10 Enter while pending manages it
 // instead of resetting the connection. Cancel works before first packet.
 step({0x0d},false);assert(menu.active()&&!menu.open());
 step({0x79},false);assert(has("Connection in progress")&&has("WAITING FOR RELAY"));
 step({0x0d},false);step({},false);assert(menu.open()&&menu.active()&&has("Cancel connection"));
 for(int i=0;i<5;++i)step({0x28},false);
 step({0x0d},false);assert(menu.open()&&!menu.active()&&!std::filesystem::exists(request));
 std::cout<<"LAN F10 live session identity, guest ACL, explicit leave, pending cancel passed\n";
}
