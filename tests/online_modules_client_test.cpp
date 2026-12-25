#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <thread>
#include <cstdio>
using namespace llmp_native;
int main(int argc,char** argv){
 ModulePacket p{};
 assert(module_request(p,42,1,1,ModuleCommand::StartRace,0,1,{{0,0,0},{100,0,0}}));
 assert(!module_request(p,42,1,1,ModuleCommand::StartRace,0,1,{{0,0,0},{1,0,0}}));
 assert(!module_request(p,42,1,1,ModuleCommand::Configure,128,0,{}));
 if(argc!=2) return 0;
 Client host,guest;Pose h{},g{};g.x=0;g.car=1;g.owner=0;
 const unsigned port=std::strtoul(argv[1],nullptr,10);
 auto pump=[&](){auto now=Clock::now();host.tick(h,now,"127.0.0.1",port);guest.tick(g,now,"127.0.0.1",port);host.send_story_sample(false,now);if(host.story(now).id==host.identity())guest.send_story_sample(false,now);std::this_thread::sleep_for(std::chrono::milliseconds(25));};
 auto until=[&](auto condition){auto end=Clock::now()+std::chrono::seconds(4);while(Clock::now()<end){pump();if(condition())return;}assert(false&&"timed out");};
 until([&](){return host.modules(Clock::now()).supported==7&&guest.modules(Clock::now()).supported==7;});
 // Host election follows first accepted story observation. If guest won,
 // this fixture intentionally fails instead of treating it as success.
 assert(host.story(Clock::now()).id==host.identity());
 auto send=[&](Client& c,ModuleCommand cmd,uint16_t mask=0,uint8_t laps=0,std::vector<ModulePoint> pts={}){until([&](){return c.send_module(cmd,Clock::now(),mask,laps,pts);});};
 send(host,ModuleCommand::Configure,7);
 until([&](){return guest.modules(Clock::now()).enabled==7;});
 send(host,ModuleCommand::JoinParty);send(guest,ModuleCommand::JoinParty);
 until([&](){return host.modules(Clock::now()).joined&&guest.modules(Clock::now()).joined&&host.modules(Clock::now()).count==2;});
 send(host,ModuleCommand::StartRace,0,1,{{0,0,0},{100,0,0}});
 until([&](){return guest.modules(Clock::now()).race_active&&guest.modules(Clock::now()).checkpoint==1;});
 g.x=100;
 until([&](){return guest.modules(Clock::now()).finish_ms>0;});
 send(host,ModuleCommand::StopRace);
 until([&](){return !guest.modules(Clock::now()).race_active;});
 std::puts("native LLM1 relay capability, party, drive, finish, stop passed");
}
