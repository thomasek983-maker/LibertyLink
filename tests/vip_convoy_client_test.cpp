// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <thread>
#include <cstdio>
using namespace llmp_native;
int main(int argc,char** argv){
 ModulePacket p{};assert(module_request(p,42,1,1,ModuleCommand::RoleVIP,0,0,{}));
 assert(!module_request(p,42,1,1,ModuleCommand::StartVIP,0,2,{{0,0,0},{100,0,0}}));
 assert(module_request(p,42,1,1,ModuleCommand::StartVIP,0,1,{{0,0,0},{100,0,0}}));
 if(argc!=2)return 0;
 Client host,guest;Pose h{},g{};h.car=1;g.car=1;g.x=100;bool mission=false;auto port=unsigned(std::strtoul(argv[1],nullptr,10));
 auto pump=[&](){auto now=Clock::now();host.tick(h,now,"127.0.0.1",port);guest.tick(g,now,"127.0.0.1",port);host.send_story_sample(mission,now);if(host.story(now).id==host.identity())guest.send_story_sample(false,now);std::this_thread::sleep_for(std::chrono::milliseconds(25));};
 auto until=[&](auto condition){auto end=Clock::now()+std::chrono::seconds(5);while(Clock::now()<end){pump();if(condition())return;}assert(false&&"timed out");};
 until([&]{return host.modules(Clock::now()).supported==module_supported&&guest.modules(Clock::now()).supported==module_supported;});
 assert(host.story(Clock::now()).id==host.identity());
 auto send=[&](Client& c,ModuleCommand cmd,uint16_t mask=0,uint8_t laps=0,std::vector<ModulePoint> pts={}){until([&]{return c.send_module(cmd,Clock::now(),mask,laps,pts);});};
 until([&]{return host.send_acl(ACLCommand::SetPlayer,Clock::now(),aclHeal,guest.identity());});until([&]{return guest.trainer_rights(Clock::now())==aclHeal;});
 send(host,ModuleCommand::Configure,module_vip);until([&]{return guest.modules(Clock::now()).enabled==module_vip;});
 assert(!guest.send_module(ModuleCommand::RoleVIP,Clock::now()));
 send(host,ModuleCommand::RoleVIP);send(guest,ModuleCommand::RoleEscort);
 until([&]{return host.modules(Clock::now()).role==3&&guest.modules(Clock::now()).role==4&&host.modules(Clock::now()).count==2;});
 assert(!guest.send_module(ModuleCommand::StartVIP,Clock::now(),0,1,{{0,0,0},{100,0,0}}));
 send(host,ModuleCommand::StartVIP,0,1,{{0,0,0},{100,0,0}});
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
