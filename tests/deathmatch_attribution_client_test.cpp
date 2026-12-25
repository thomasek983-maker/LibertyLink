// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <thread>
#include <cstdio>
using namespace llmp_native;
int main(int argc,char** argv){
 ModulePacket p{};
 assert(!module_request(p,42,1,1,ModuleCommand::Configure,512,0,{}));
 assert(!module_request(p,42,1,1,static_cast<ModuleCommand>(23),0,0,{}));
 if(argc!=2)return 0;
 Client host,guest;Pose h{},g{};g.x=100;auto port=unsigned(std::strtoul(argv[1],nullptr,10));
 auto pump=[&](){auto now=Clock::now();host.tick(h,now,"127.0.0.1",port);guest.tick(g,now,"127.0.0.1",port);host.send_story_sample(false,now);if(host.story(now).id==host.identity())guest.send_story_sample(false,now);std::this_thread::sleep_for(std::chrono::milliseconds(25));};
 auto until=[&](auto condition){auto end=Clock::now()+std::chrono::seconds(5);while(Clock::now()<end){pump();if(condition())return;}assert(false&&"timed out");};
 until([&]{return host.modules(Clock::now()).supported==module_supported&&guest.modules(Clock::now()).supported==module_supported;});
 assert(host.story(Clock::now()).id==host.identity());
 assert(!host.send_module(ModuleCommand::Configure,Clock::now(),512));
 auto publish=[&](){
  auto now=Clock::now();WorldEntity attacker{},victim{};attacker.id=attacker.owner=host.identity();victim.id=victim.owner=guest.identity();
  attacker.kind=victim.kind=WorldPlayer;attacker.op=victim.op=WorldSpawn;attacker.model=victim.model=model_hash("m_y_street_01");
  attacker.health=100;attacker.state=8;attacker.target=uint32_t(guest.identity());victim.x=100;victim.health=0;victim.state=128;victim.target=uint32_t(host.identity());
  // Native transport rejects foreign-owned entity records; real self-death
  // is metadata only, not a proof of who caused it.
  host.send_world({attacker,victim},now);guest.send_world({victim},now);
 };
 until([&]{publish();for(auto& e:host.world_entities)if(e.id==guest.identity()&&e.health==0&&(e.state&128))return true;return false;});
 auto s=host.modules(Clock::now());assert(!s.race_active&&!s.enabled&&s.count==0);
 auto send=[&](Client& c,ModuleCommand cmd,uint16_t mask=0){until([&]{return c.send_module(cmd,Clock::now(),mask);});};
 // Exercise a genuinely implemented scoring mode with far apart players:
 // self-reported death and nearby firing metadata cannot become a tag score.
 send(host,ModuleCommand::Configure,module_cops);until([&]{return guest.modules(Clock::now()).enabled==module_cops;});
 send(host,ModuleCommand::RolePolice);send(guest,ModuleCommand::RoleRunner);
 until([&]{return host.modules(Clock::now()).role==1&&guest.modules(Clock::now()).role==2&&host.modules(Clock::now()).count==2;});
 send(host,ModuleCommand::StartCops);until([&]{return host.modules(Clock::now()).cops_active;});
 auto end=Clock::now()+std::chrono::seconds(3);while(Clock::now()<end){pump();publish();}
 s=host.modules(Clock::now());assert(s.cops_active&&!s.cops_finished);for(auto row:s.standings)assert(!row.captured);
 send(host,ModuleCommand::StopRace);until([&]{return !guest.modules(Clock::now()).race_active;});
 std::puts("actual UDP visual death/fire metadata cannot negotiate Deathmatch or fabricate capture score");
}
