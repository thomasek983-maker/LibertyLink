// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_minigames.h"
#include <cassert>
#include <thread>
#include <cstdio>
using namespace llmp_native;
int main(int argc,char** argv){
 ModulePacket p{};assert(module_request(p,42,1,1,ModuleCommand::RolePolice,0,0,{}));
 assert(!module_request(p,42,1,1,ModuleCommand::RoleRunner,1,0,{}));
 assert(!module_request(p,42,1,1,ModuleCommand::StartCops,0,1,{}));
 if(argc!=2)return 0;
 Client host,guest;Pose h{},g{};g.x=100;bool mission=false,pauseRunner=false;auto port=unsigned(std::strtoul(argv[1],nullptr,10));
 auto pump=[&](){
    auto now=Clock::now();
    host.tick(h,now,"127.0.0.1",port);
    if(!pauseRunner)guest.tick(g,now,"127.0.0.1",port);
    host.send_story_sample(mission,now);
    if(!pauseRunner&&host.story(now).id==host.identity())guest.send_story_sample(false,now);
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
 };
 auto until=[&](auto condition){auto end=Clock::now()+std::chrono::seconds(5);while(Clock::now()<end){pump();if(condition())return;}assert(false&&"timed out");};
 until([&]{return host.modules(Clock::now()).supported==module_supported&&guest.modules(Clock::now()).supported==module_supported;});
 assert(host.story(Clock::now()).id==host.identity());
 // Drive the same F3 menu handler as the game, with drawing suppressed.
 auto choose=[&](Client& c,unsigned row){
    MiniGamesMenu menu;
    menu.toggle();
    bool sent=false;
    auto press=[&](unsigned vk){
       const auto now=Clock::now();
       MiniGameKeyFrame input{};input.hit[vk]=true;
       auto sender=[&](ModuleCommand cmd,uint16_t mask,uint8_t laps,const std::vector<ModulePoint>& points){
          sent=c.send_module(cmd,now,mask,laps,points);
          return sent;
       };
       auto noop=[](auto&&...){};
       menu.frame_online(now,MiniAccess::Ready,c.modules(now),c.identity(),false,false,{},input,false,sender,noop,noop);
    };
    for(unsigned i=0;i<row;++i)press(0x28);
    press(0x0d);
    menu.close_immediate();
    return sent;
 };
 auto selectRow=[&](Client& c,unsigned row){until([&]{return choose(c,row);});};
 until([&]{return host.send_acl(ACLCommand::SetPlayer,Clock::now(),aclHeal,guest.identity());});until([&]{return guest.trainer_rights(Clock::now())==aclHeal;});
 selectRow(host,3);until([&]{return guest.modules(Clock::now()).enabled==module_cops;});
 selectRow(host,4);selectRow(guest,5);
 until([&]{return host.modules(Clock::now()).role==1&&guest.modules(Clock::now()).role==2&&host.modules(Clock::now()).count==2;});
 assert(!choose(guest,7));
 assert(!guest.send_module(ModuleCommand::StartCops,Clock::now()));
 selectRow(host,7);until([&]{return guest.modules(Clock::now()).cops_active&&host.modules(Clock::now()).cops_active;});
 until([&]{return host.trainer_rights(Clock::now())==0&&guest.trainer_rights(Clock::now())==0&&guest.host_permissions(Clock::now()).suspended;});
 auto wait=[&](int ms){auto end=Clock::now()+std::chrono::milliseconds(ms);while(Clock::now()<end)pump();};
 g.x=4;wait(700);assert(!host.modules(Clock::now()).cops_finished);
 g.x=100;wait(700);
 // Stop runner updates shortly before the two-second boundary. The police
 // keep sending genuine loopback poses and polling the authoritative score.
 g.x=4;wait(1750);pauseRunner=true;wait(1100);
 auto paused=host.modules(Clock::now());
 if(!paused.cops_active||paused.cops_finished){
    std::fputs("Police traffic alone completed capture during runner silence\n",stderr);return 1;
 }
 pauseRunner=false;wait(900);
 assert(host.modules(Clock::now()).cops_active&&!host.modules(Clock::now()).cops_finished);
 assert(guest.modules(Clock::now()).cops_active&&!guest.modules(Clock::now()).cops_finished);
 // The resumed pair must still be able to complete a full fresh hold.
 until([&]{return host.modules(Clock::now()).cops_finished&&guest.modules(Clock::now()).cops_finished;});
 auto s=host.modules(Clock::now());assert(s.count==2&&s.joined);unsigned caught=0;for(auto r:s.standings){if(r.role==2) caught+=r.captured;}
 assert(caught==1);selectRow(host,14);until([&]{return !guest.modules(Clock::now()).race_active;});
 assert(guest.modules(Clock::now()).role==2);selectRow(host,7);until([&]{return guest.modules(Clock::now()).cops_active;});
 mission=true;until([&]{return guest.story(Clock::now()).active&&!guest.modules(Clock::now()).cops_active;});
 std::puts("F3 Cops & Robbers roles, one-sided outage, hold reset, capture, stop, restart and mission isolation passed");
}
