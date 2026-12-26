#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <thread>
#include <cstdio>
using namespace llmp_native;
int main(int argc,char** argv){
 ModulePacket p{};
 assert(module_request(p,42,1,1,ModuleCommand::StartRace,0,1,{{0,0,0},{100,0,0}}));
 assert(!module_request(p,42,1,1,ModuleCommand::StartRace,0,1,{{0,0,0},{1,0,0}}));
 assert(!module_request(p,42,1,1,ModuleCommand::Configure,512,0,{}));
 assert(module_request(p,42,1,1,ModuleCommand::StartTrial,0,1,{{0,0,0},{100,0,0}})&&p[8]==module_version&&p[9]==5);
 assert(!module_request(p,42,1,1,ModuleCommand::StartTrial,0,1,{{0,0,0},{1,0,0}}));
 ModulePacket state{};std::memcpy(state.data(),"LLM1DN00",8);state[8]=module_version;state[9]=2;
 put16(state.data()+10,module_supported);put16(state.data()+12,module_trial);put64(state.data()+16,42);module_put32(state.data()+24,1);module_put32(state.data()+28,1);
 state[32]=1;state[35]=1;state[44]=1;state[45]=1;put64(state.data()+64,42);
 ModuleState parsed{};assert(parse_module_state(state.data(),state.size(),parsed)&&parsed.race_active&&parsed.trial_active&&parsed.joined);
 auto bad=state;bad[8]=1;assert(!parse_module_state(bad.data(),bad.size(),parsed));
 bad=state;put16(bad.data()+12,module_race);assert(!parse_module_state(bad.data(),bad.size(),parsed));
 bad=state;bad[45]=2;assert(!parse_module_state(bad.data(),bad.size(),parsed));
 bad=state;bad[32]=0;assert(!parse_module_state(bad.data(),bad.size(),parsed));
 bad=state;put64(bad.data()+64,55);assert(!parse_module_state(bad.data(),bad.size(),parsed));
 bad=state;bad[64+9]=1;assert(!parse_module_state(bad.data(),bad.size(),parsed));
 state[32]=0;state[44]=0;assert(parse_module_state(state.data(),state.size(),parsed)&&parsed.trial_active&&!parsed.joined);
 if(argc!=2) return 0;
 Client host,guest;Pose h{},g{};g.x=0;g.car=1;g.owner=0;
 const unsigned port=std::strtoul(argv[1],nullptr,10);
 auto pump=[&](){auto now=Clock::now();host.tick(h,now,"127.0.0.1",port);guest.tick(g,now,"127.0.0.1",port);host.send_story_sample(false,now);if(host.story(now).id==host.identity())guest.send_story_sample(false,now);std::this_thread::sleep_for(std::chrono::milliseconds(25));};
 auto until=[&](auto condition){auto end=Clock::now()+std::chrono::seconds(4);while(Clock::now()<end){pump();if(condition())return;}assert(false&&"timed out");};
 until([&](){return host.modules(Clock::now()).supported==module_supported&&guest.modules(Clock::now()).supported==module_supported;});
 // Host election follows first accepted story observation. If guest won,
 // this fixture intentionally fails instead of treating it as success.
 assert(host.story(Clock::now()).id==host.identity());
 auto send=[&](Client& c,ModuleCommand cmd,uint16_t mask=0,uint8_t laps=0,std::vector<ModulePoint> pts={}){until([&](){return c.send_module(cmd,Clock::now(),mask,laps,pts);});};
 send(host,ModuleCommand::Configure,module_supported);
 until([&](){return guest.modules(Clock::now()).enabled==module_supported;});
 send(host,ModuleCommand::JoinParty);send(guest,ModuleCommand::JoinParty);
 until([&](){return host.modules(Clock::now()).joined&&guest.modules(Clock::now()).joined&&host.modules(Clock::now()).count==2;});
 send(host,ModuleCommand::StartRace,0,1,{{0,0,0},{100,0,0}});
 until([&](){return guest.modules(Clock::now()).race_active&&guest.modules(Clock::now()).checkpoint==1;});
 g.x=100;
 until([&](){return guest.modules(Clock::now()).finish_ms>0;});
 // Both racers must finish before the shared elapsed time freezes. Keep
 // polling both clients on the exact caller-provided loopback relay port.
 h.car=1;h.owner=0;h.x=0;
 until([&](){return host.modules(Clock::now()).checkpoint==1;});
 h.x=100;
 until([&](){auto s=host.modules(Clock::now());return s.finish_ms>0&&s.count==2&&s.standings[0].finish_ms>0&&s.standings[1].finish_ms>0;});
 const auto result=host.modules(Clock::now()).elapsed_ms;
 const auto check=Clock::now()+std::chrono::seconds(1);
 while(Clock::now()<check){pump();assert(host.modules(Clock::now()).elapsed_ms==result);}
 const auto expiry=Clock::now()+std::chrono::seconds(10);
 while(Clock::now()<expiry&&(guest.modules(Clock::now()).race_active||host.modules(Clock::now()).race_active))pump();
 assert(!host.modules(Clock::now()).race_active&&!guest.modules(Clock::now()).race_active);
 send(host,ModuleCommand::StartRace,0,1,{{0,0,0},{100,0,0}});
 until([&](){return guest.modules(Clock::now()).race_active;});
 send(host,ModuleCommand::StopRace);
 until([&](){return !guest.modules(Clock::now()).race_active;});
 std::puts("native LLM1 relay capability, party, drive, frozen finish, automatic cleanup, restart, stop passed");
}
