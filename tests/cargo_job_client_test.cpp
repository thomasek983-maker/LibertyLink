// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <thread>
#include <cstdio>
using namespace llmp_native;
int main(int argc,char** argv){
 CargoProofPacket proof{};
 assert(cargo_model_allowed(model_hash("mule"))&&cargo_model_allowed(model_hash("yankee"))&&cargo_model_allowed(model_hash("boxville")));
 assert(!cargo_model_allowed(model_hash("benson"))&&!cargo_model_allowed(model_hash("taxi")));
 assert(cargo_proof_packet(proof,42,1,1,model_hash("mule"),1)&&proof[9]==1);
 assert(!cargo_proof_packet(proof,42,1,1,model_hash("benson"),1));
 assert(!cargo_proof_packet(proof,42,1,1,model_hash("mule"),0));
 assert(cargo_proof_packet(proof,42,1,1,0,0)&&proof[9]==0);
 if(argc!=2)return 0;
 Client host,guest;Pose h{},g{};h.car=1;g.car=8;bool mission=false,proof_enabled=true;
 uint32_t guest_handle=0,guest_model=0;
 auto port=unsigned(std::strtoul(argv[1],nullptr,10));
 auto pump=[&](){auto now=Clock::now();host.tick(h,now,"127.0.0.1",port);guest.tick(g,now,"127.0.0.1",port);host.send_story_sample(mission,now);if(host.story(now).id==host.identity())guest.send_story_sample(false,now);if(proof_enabled)guest.send_cargo_driver(guest_handle,guest_model,now);std::this_thread::sleep_for(std::chrono::milliseconds(25));};
 auto until=[&](auto condition){auto end=Clock::now()+std::chrono::seconds(5);while(Clock::now()<end){pump();if(condition())return;}assert(false&&"timed out");};
 auto wait=[&](int ms){auto end=Clock::now()+std::chrono::milliseconds(ms);while(Clock::now()<end)pump();};
 until([&]{return host.modules(Clock::now()).supported==module_supported&&guest.modules(Clock::now()).supported==module_supported;});
 assert(host.story(Clock::now()).id==host.identity());
 auto send=[&](Client& c,ModuleCommand cmd,uint16_t mask=0){until([&]{return c.send_module(cmd,Clock::now(),mask);});};
 until([&]{return host.send_acl(ACLCommand::SetPlayer,Clock::now(),aclHeal,guest.identity());});until([&]{return guest.trainer_rights(Clock::now())==aclHeal;});
 send(host,ModuleCommand::Configure,module_jobs|module_cargo);until([&]{return guest.modules(Clock::now()).enabled==(module_jobs|module_cargo);});
 send(host,ModuleCommand::JobPoint);until([&]{return host.modules(Clock::now()).job_draft==1;});
 h.x=100;wait(400);send(host,ModuleCommand::JobPoint);until([&]{return host.modules(Clock::now()).job_draft==2;});
 assert(!guest.send_module(ModuleCommand::StartCargo,Clock::now()));
 send(host,ModuleCommand::StartCargo);until([&]{return guest.modules(Clock::now()).job_state==1&&host.modules(Clock::now()).job_kind==2&&guest.host_permissions(Clock::now()).suspended;});
 assert(guest.trainer_rights(Clock::now())==0);
 send(guest,ModuleCommand::AcceptJob);wait(400);assert(guest.modules(Clock::now()).job_state==1); // taxi is wrong class
 g.car=0;guest_handle=55;guest_model=model_hash("benson");wait(400);send(guest,ModuleCommand::AcceptJob);wait(400);assert(guest.modules(Clock::now()).job_state==1);
 guest_model=model_hash("mule");wait(400);send(guest,ModuleCommand::AcceptJob);
 until([&]{return guest.modules(Clock::now()).job_state==3&&guest.modules(Clock::now()).joined&&guest.modules(Clock::now()).point_kind==1;});
 assert(guest.modules(Clock::now()).point.x==100&&host.modules(Clock::now()).point_kind==0);
 send(guest,ModuleCommand::CompleteJob);wait(400);assert(guest.modules(Clock::now()).job_state==3);
 for(int i=1;i<=20;i++){g.x=float(i*5);wait(100);}
 until([&]{return guest.modules(Clock::now()).job_state==4;});
 send(guest,ModuleCommand::CompleteJob);until([&]{return guest.modules(Clock::now()).job_state==5&&host.modules(Clock::now()).job_state==5;});
 unsigned points=guest.modules(Clock::now()).job_points;assert(points&&host.modules(Clock::now()).job_points==points);
 send(guest,ModuleCommand::CompleteJob);wait(400);assert(guest.modules(Clock::now()).job_points==points);
 send(host,ModuleCommand::StopRace);until([&]{return !guest.modules(Clock::now()).job_active;});
 // New verified handle with same model is a generation change, never a continuation.
 send(host,ModuleCommand::StartCargo);until([&]{return guest.modules(Clock::now()).job_state==1;});
 send(guest,ModuleCommand::AcceptJob);until([&]{return guest.modules(Clock::now()).job_state==2;});
 guest_handle=56;until([&]{return guest.modules(Clock::now()).job_state==6&&guest.modules(Clock::now()).job_points==0;});
 send(host,ModuleCommand::StopRace);until([&]{return !guest.modules(Clock::now()).job_active;});
 send(host,ModuleCommand::StartCargo);until([&]{return guest.modules(Clock::now()).job_state==1;});
 send(guest,ModuleCommand::AcceptJob);until([&]{return guest.modules(Clock::now()).job_state==2;});
 proof_enabled=false;until([&]{return guest.modules(Clock::now()).job_state==6&&guest.modules(Clock::now()).job_points==0;});
 send(host,ModuleCommand::StopRace);until([&]{return !guest.modules(Clock::now()).job_active;});
 proof_enabled=true;guest_model=model_hash("boxville");wait(300);
 send(host,ModuleCommand::StartCargo);until([&]{return guest.modules(Clock::now()).job_state==1;});
 send(guest,ModuleCommand::AcceptJob);until([&]{return guest.modules(Clock::now()).job_state==2;});
 mission=true;until([&]{return guest.story(Clock::now()).active&&!guest.modules(Clock::now()).job_active;});
 std::puts("native LLJ1 / LLM1 v7 actual cargo class claim, exact accepted LLN3 route, wrong class rejection, points once, generation/stale proof abort and mission cleanup passed");
}
