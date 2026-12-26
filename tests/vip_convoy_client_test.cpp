// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_minigames.h"
#include <cassert>
#include <cstdlib>
#include <thread>
#include <cstdio>
using namespace llmp_native;
int main(int argc,char** argv){
 ModulePacket p{};assert(module_request(p,42,1,1,ModuleCommand::RoleVIP,0,0,{}));
 assert(!module_request(p,42,1,1,ModuleCommand::StartVIP,0,2,{{0,0,0},{100,0,0}}));
 assert(module_request(p,42,1,1,ModuleCommand::StartVIP,0,1,{{0,0,0},{100,0,0}}));
 if(argc!=2)return 0;
 Client host,guest;Pose h{},g{};h.car=1;g.car=1;g.x=100;bool mission=false,pauseEscort=false;auto port=unsigned(std::strtoul(argv[1],nullptr,10));
 auto pump=[&](){
  auto now=Clock::now();
  host.tick(h,now,"127.0.0.1",port);
  if(!pauseEscort)guest.tick(g,now,"127.0.0.1",port);
  host.send_story_sample(mission,now);
  if(!pauseEscort&&host.story(now).id==host.identity())guest.send_story_sample(false,now);
  std::this_thread::sleep_for(std::chrono::milliseconds(25));
 };
 auto until=[&](auto condition){
  auto end=Clock::now()+std::chrono::seconds(5);
  while(Clock::now()<end){pump();if(condition())return;}
  std::fputs("VIP convoy timed out\n",stderr);
  std::exit(1);
 };
 until([&]{return host.modules(Clock::now()).supported==module_supported&&guest.modules(Clock::now()).supported==module_supported;});
 assert(host.story(Clock::now()).id==host.identity());
 auto send=[&](Client& c,ModuleCommand cmd,uint16_t mask=0,uint8_t laps=0,std::vector<ModulePoint> pts={}){until([&]{return c.send_module(cmd,Clock::now(),mask,laps,pts);});};
 until([&]{return host.send_acl(ACLCommand::SetPlayer,Clock::now(),aclHeal,guest.identity());});until([&]{return guest.trainer_rights(Clock::now())==aclHeal;});
 MiniGamesMenu hostMenu,guestMenu;
 auto choose=[&](Client& c,MiniGamesMenu& menu,unsigned row){
  bool sent=false;
  auto frame=[&](unsigned vk){
   auto now=Clock::now();
   MiniGameKeyFrame keys{};keys.hit[vk]=true;
   const auto pos=c.acknowledged;
   auto send=[&](ModuleCommand cmd,uint16_t mask,uint8_t laps,const std::vector<ModulePoint>& points){
    sent=c.send_module(cmd,now,mask,laps,points);return sent;
   };
   auto noop=[](auto&&...){};
   menu.frame_online(now,MiniAccess::Ready,c.modules(now),c.identity(),true,
    driving(pos)&&pos.owner==c.identity(),{pos.x,pos.y,pos.z},keys,false,send,noop,noop);
  };
  menu.close_immediate();menu.toggle();
  for(unsigned i=0;i<row;++i)frame(0x28);
  frame(0x0d);
  return sent;
 };
 until([&]{return choose(host,hostMenu,15);});until([&]{return guest.modules(Clock::now()).enabled==module_vip;});
 assert(!guest.send_module(ModuleCommand::RoleVIP,Clock::now()));
 until([&]{return choose(host,hostMenu,16);});
 until([&]{return choose(guest,guestMenu,17);});
 until([&]{return host.modules(Clock::now()).role==3&&guest.modules(Clock::now()).role==4&&host.modules(Clock::now()).count==2;});
 assert(!guest.send_module(ModuleCommand::StartVIP,Clock::now(),0,1,{{0,0,0},{100,0,0}}));
 // Capture the real F3 course from acknowledged driver samples.
 until([&]{return driving(host.acknowledged)&&host.acknowledged.x==0;});
 choose(host,hostMenu,9);
 h.x=100;
 until([&]{return host.acknowledged.x==100;});
 choose(host,hostMenu,9);
 h.x=0;g.x=0;
 until([&]{return host.acknowledged.x==0&&guest.acknowledged.x==0&&driving(guest.acknowledged);});
 pauseEscort=true;
 until([&]{return choose(host,hostMenu,18);});
 auto silentUntil=Clock::now()+std::chrono::milliseconds(850);
 while(Clock::now()<silentUntil)pump();
 const auto silent=host.modules(Clock::now());
 if(!silent.vip_active||silent.checkpoint!=0){
  std::fprintf(stderr,"paused escort at start: active=%d checkpoint=%u\n",int(silent.vip_active),unsigned(silent.checkpoint));
  return 1;
 }
 g.x=100;pauseEscort=false;
 until([&]{return guest.modules(Clock::now()).vip_active&&host.modules(Clock::now()).vip_active&&guest.host_permissions(Clock::now()).suspended;});
 assert(guest.trainer_rights(Clock::now())==0);
 auto wait=[&](int ms){auto end=Clock::now()+std::chrono::milliseconds(ms);while(Clock::now()<end)pump();};
 wait(600);assert(host.modules(Clock::now()).checkpoint==0);
 g.x=0;until([&]{return host.modules(Clock::now()).checkpoint==1&&guest.modules(Clock::now()).checkpoint==1;});
 h.x=100;wait(600);assert(!host.modules(Clock::now()).vip_finished);
 g.x=100;g.car=0;wait(600);assert(!host.modules(Clock::now()).vip_finished);
 g.car=1;until([&]{return host.modules(Clock::now()).vip_won&&guest.modules(Clock::now()).vip_won;});
 assert(guest.modules(Clock::now()).finish_ms>0&&guest.modules(Clock::now()).point_kind!=1);
 send(host,ModuleCommand::StopRace);until([&]{return !guest.modules(Clock::now()).race_active;});
 assert(guest.modules(Clock::now()).role==4);
 send(host,ModuleCommand::StartVIP,0,1,{{0,0,0},{100,0,0}});until([&]{return guest.modules(Clock::now()).vip_active;});
 mission=true;until([&]{return guest.story(Clock::now()).active&&!guest.modules(Clock::now()).vip_active;});
 std::puts("native LLM1 v4 role authority, shared gates, escort absence, valid driver only, win, trainer lock and mission isolation passed");
}
