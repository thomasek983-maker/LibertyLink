// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <thread>
#include <cstdio>
using namespace llmp_native;
int main(int argc,char** argv){
 ModulePacket p{};assert(module_request(p,42,1,1,ModuleCommand::JobPoint,0,0,{}));
 assert(!module_request(p,42,1,1,ModuleCommand::JobPoint,0,1,{{0,0,0},{100,0,0}}));
 assert(!module_request(p,42,1,1,ModuleCommand::StartJob,0,1,{{0,0,0},{100,0,0}}));
 if(argc!=2)return 0;
 Client host,guest;Pose h{},g{};h.car=1;g.car=1;bool mission=false;auto port=unsigned(std::strtoul(argv[1],nullptr,10));
 auto pump=[&](){auto now=Clock::now();host.tick(h,now,"127.0.0.1",port);guest.tick(g,now,"127.0.0.1",port);host.send_story_sample(mission,now);if(host.story(now).id==host.identity())guest.send_story_sample(false,now);std::this_thread::sleep_for(std::chrono::milliseconds(25));};
 auto until=[&](auto condition){auto end=Clock::now()+std::chrono::seconds(5);while(Clock::now()<end){pump();if(condition())return;}assert(false&&"timed out");};
 auto wait=[&](int ms){auto end=Clock::now()+std::chrono::milliseconds(ms);while(Clock::now()<end)pump();};
 until([&]{return host.modules(Clock::now()).supported==module_supported&&guest.modules(Clock::now()).supported==module_supported;});
 assert(host.story(Clock::now()).id==host.identity());
 auto send=[&](Client& c,ModuleCommand cmd,uint16_t mask=0){until([&]{return c.send_module(cmd,Clock::now(),mask);});};
 until([&]{return host.send_acl(ACLCommand::SetPlayer,Clock::now(),aclHeal,guest.identity());});until([&]{return guest.trainer_rights(Clock::now())==aclHeal;});
 send(host,ModuleCommand::Configure,module_jobs);until([&]{return guest.modules(Clock::now()).enabled==module_jobs;});
 assert(!guest.send_module(ModuleCommand::JobPoint,Clock::now()));
 send(host,ModuleCommand::JobPoint);until([&]{return host.modules(Clock::now()).job_draft==1;});
 h.x=100;wait(400);send(host,ModuleCommand::JobPoint);until([&]{return host.modules(Clock::now()).job_draft==2;});
 assert(!guest.send_module(ModuleCommand::StartJob,Clock::now()));
 send(host,ModuleCommand::StartJob);until([&]{return guest.modules(Clock::now()).job_state==1&&host.modules(Clock::now()).job_state==1&&guest.host_permissions(Clock::now()).suspended;});
 assert(guest.trainer_rights(Clock::now())==0);
 send(guest,ModuleCommand::AcceptJob);wait(600);assert(guest.modules(Clock::now()).job_state==1); // non-taxi denied
 g.car=8;wait(400);send(guest,ModuleCommand::AcceptJob);
 until([&]{return guest.modules(Clock::now()).job_state==3&&guest.modules(Clock::now()).joined&&guest.modules(Clock::now()).point_kind==1;}); // starts inside pickup
 assert(!host.modules(Clock::now()).joined&&host.modules(Clock::now()).point_kind==0&&guest.modules(Clock::now()).point.x==100);
 send(guest,ModuleCommand::CompleteJob);wait(600);assert(guest.modules(Clock::now()).job_state==3);
 for(int i=1;i<=20;i++){g.x=float(i*5);wait(100);}
 until([&]{return guest.modules(Clock::now()).job_state==4;});
 send(guest,ModuleCommand::CompleteJob);until([&]{return guest.modules(Clock::now()).job_state==5&&host.modules(Clock::now()).job_state==5;});
 unsigned points=guest.modules(Clock::now()).job_points;assert(points&&host.modules(Clock::now()).job_points==points&&guest.modules(Clock::now()).point_kind==0);
 send(guest,ModuleCommand::CompleteJob);wait(600);assert(guest.modules(Clock::now()).job_points==points);
 send(host,ModuleCommand::StopRace);until([&]{return !guest.modules(Clock::now()).job_active;});
 // Host captured draft reused within same free-roam epoch.
 send(host,ModuleCommand::StartJob);until([&]{return guest.modules(Clock::now()).job_state==1;});
 send(guest,ModuleCommand::AcceptJob);until([&]{return guest.modules(Clock::now()).job_state==2;});g.car=0;
 until([&]{return guest.modules(Clock::now()).job_state==6&&guest.modules(Clock::now()).job_points==0&&guest.modules(Clock::now()).point_kind==0;});
 send(host,ModuleCommand::StopRace);until([&]{return !guest.modules(Clock::now()).job_active;});
 send(host,ModuleCommand::StartJob);until([&]{return guest.modules(Clock::now()).job_active;});
 mission=true;until([&]{return guest.story(Clock::now()).active&&!guest.modules(Clock::now()).job_active;});
 std::puts("native LLM1 v6 server-captured route, taxi class, ordered checkpoints, explicit completion, points once, vehicle loss and mission cleanup passed");
}
