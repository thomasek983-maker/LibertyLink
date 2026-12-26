// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_menu.h"
#include <cassert>
#include <thread>
#include <cstdio>
using namespace llmp_native;
int main(int argc,char** argv){
 // Never request discovery; this fixture uses only pure frames or an explicit
 // caller-provided private ephemeral IPv4 loopback relay port.
 const auto port=argc==2?unsigned(std::strtoul(argv[1],nullptr,10)):0u;
 if(argc==2)assert(port>=1024&&port<=65535&&port!=27890&&port!=27891);
 Client host,guest;Menu hm,gm;Pose hp{},gp{};gp.x=100;
 hm.init("127.0.0.1",port?port:12345,true,DiscoveryScope::LoopbackOnly);
 gm.init("127.0.0.1",port?port:12345,true,DiscoveryScope::LoopbackOnly);
 hm.join_configured(host);gm.join_configured(guest);
 auto rect=[](float,float,float,float,unsigned,unsigned,unsigned,unsigned){};
 std::vector<std::string> lines;
 auto text=[&](float,float,const std::string& value,float,unsigned,unsigned,unsigned){lines.push_back(value);};
 auto frame=[&](Menu& m,Client& c,int first=0,int second=0){lines.clear();m.frame(c,Clock::now(),[&](int vk){return (first&&vk==first)||(second&&vk==second);},rect,text);};
 auto has=[&](const char* en,const char* cs){return std::find(lines.begin(),lines.end(),czech_ui()?cs:en)!=lines.end();};
 // Pending connection default Enter opens Session rather than reconnecting.
 for(auto pair:{std::pair{&hm,&host},std::pair{&gm,&guest}}){auto& m=*pair.first;auto& c=*pair.second;
  m.toggle(false);frame(m,c);assert(has("Connection in progress","Probiha pripojovani"));
  frame(m,c,0x0d);frame(m,c);assert(m.active()&&m.open()&&has("Permissions","Opravneni"));
  m.toggle(false);
 }
 if(!port)return 0;
 auto pump=[&](){auto now=Clock::now();host.tick(hp,now,"127.0.0.1",port);guest.tick(gp,now,"127.0.0.1",port);host.send_story_sample(false,now);if(host.story(now).id==host.identity())guest.send_story_sample(false,now);std::this_thread::sleep_for(std::chrono::milliseconds(25));};
 auto until=[&](auto condition){auto end=Clock::now()+std::chrono::seconds(5);while(Clock::now()<end){pump();if(condition())return;}assert(false&&"timed out");};
 until([&]{return host.host_permissions(Clock::now()).supported&&guest.host_permissions(Clock::now()).supported;});
 assert(host.story(Clock::now()).id==host.identity());
 until([&]{return host.send_acl(ACLCommand::SetPlayer,Clock::now(),aclHeal,guest.identity());});
 until([&]{return guest.trainer_rights(Clock::now())==aclHeal;});
 const auto hostID=host.identity(),guestID=guest.identity();const auto epoch=host.story(Clock::now()).epoch;
 for(auto pair:{std::pair{&hm,&host},std::pair{&gm,&guest}}){auto& m=*pair.first;auto& c=*pair.second;
  m.toggle(false);frame(m,c);assert(has("Current LAN session","Aktualni LAN relace"));
  frame(m,c,0x0d);frame(m,c);assert(m.active()&&m.open()&&has("Permissions","Opravneni"));
  // In Session, Down+Enter only selects Permissions; it must not open it or send ACL.
  frame(m,c,0x28,0x0d);frame(m,c);assert(has("LAN chat","LAN chat"));
  frame(m,c,0x0d);frame(m,c);assert(has("Back","Zpet"));
  m.toggle(false);
  assert(host.identity()==hostID&&guest.identity()==guestID&&host.story(Clock::now()).epoch==epoch);
 }
 until([&]{return guest.trainer_rights(Clock::now())==aclHeal&&host.connected(Clock::now())&&guest.connected(Clock::now());});
 assert(host.identity()==hostID&&guest.identity()==guestID);
 std::puts("F10 pending/active default Enter and navigation preserve exact host/guest/ACL session");
}
