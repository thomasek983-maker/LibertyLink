// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <thread>
#include <cstdio>
using namespace llmp_native;
int main(int argc,char** argv){
 ModulePacket p{};assert(module_request(p,42,1,1,ModuleCommand::RolePolice,0,0,{}));
 assert(!module_request(p,42,1,1,ModuleCommand::RoleRunner,1,0,{}));
 assert(!module_request(p,42,1,1,ModuleCommand::StartCops,0,1,{}));
 if(argc!=2)return 0;
 Client host,guest;Pose h{},g{};g.x=100;bool mission=false;auto port=unsigned(std::strtoul(argv[1],nullptr,10));
 auto pump=[&](){auto now=Clock::now();host.tick(h,now,"127.0.0.1",port);guest.tick(g,now,"127.0.0.1",port);host.send_story_sample(mission,now);if(host.story(now).id==host.identity())guest.send_story_sample(false,now);std::this_thread::sleep_for(std::chrono::milliseconds(25));};
 auto until=[&](auto condition){auto end=Clock::now()+std::chrono::seconds(5);while(Clock::now()<end){pump();if(condition())return;}assert(false&&"timed out");};
 until([&]{return host.modules(Clock::now()).supported==module_supported&&guest.modules(Clock::now()).supported==module_supported;});
 assert(host.story(Clock::now()).id==host.identity());
 auto send=[&](Client& c,ModuleCommand cmd,uint16_t mask=0){until([&]{return c.send_module(cmd,Clock::now(),mask);});};
 until([&]{return host.send_acl(ACLCommand::SetPlayer,Clock::now(),aclHeal,guest.identity());});until([&]{return guest.trainer_rights(Clock::now())==aclHeal;});
 send(host,ModuleCommand::Configure,module_cops);until([&]{return guest.modules(Clock::now()).enabled==module_cops;});
 send(host,ModuleCommand::RolePolice);send(guest,ModuleCommand::RoleRunner);
 until([&]{return host.modules(Clock::now()).role==1&&guest.modules(Clock::now()).role==2&&host.modules(Clock::now()).count==2;});
 assert(!guest.send_module(ModuleCommand::StartCops,Clock::now()));
 send(host,ModuleCommand::StartCops);until([&]{return guest.modules(Clock::now()).cops_active&&host.modules(Clock::now()).cops_active;});
 until([&]{return host.trainer_rights(Clock::now())==0&&guest.trainer_rights(Clock::now())==0&&guest.host_permissions(Clock::now()).suspended;});
 auto wait=[&](int ms){auto end=Clock::now()+std::chrono::milliseconds(ms);while(Clock::now()<end)pump();};
 g.x=4;wait(700);assert(!host.modules(Clock::now()).cops_finished);
 g.x=100;wait(700);g.x=4;wait(700);assert(!host.modules(Clock::now()).cops_finished);
 until([&]{return host.modules(Clock::now()).cops_finished&&guest.modules(Clock::now()).cops_finished;});
 auto s=host.modules(Clock::now());assert(s.count==2&&s.joined);unsigned caught=0;for(auto r:s.standings){if(r.role==2) caught+=r.captured;}
 assert(caught==1);send(host,ModuleCommand::StopRace);until([&]{return !guest.modules(Clock::now()).race_active;});
 assert(guest.modules(Clock::now()).role==2);send(host,ModuleCommand::StartCops);until([&]{return guest.modules(Clock::now()).cops_active;});
 mission=true;until([&]{return guest.story(Clock::now()).active&&!guest.modules(Clock::now()).cops_active;});
 std::puts("native LLM1 v3 explicit roles, hold reset, capture, stop, restart and mission isolation passed");
}
