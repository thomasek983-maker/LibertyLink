// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_online_menu.h"
#include <cassert>
#include <thread>
#include <cstdio>
using namespace llmp_native;
int main(int argc,char** argv){
 CargoProofPacket proof{};const auto taxi=model_hash("taxi");
 assert(taxi_proof_packet(proof,42,7,9,taxi,5)&&proof[9]==2&&module_get32(proof.data()+32)==5);
 assert(taxi_proof_packet(proof,42,7,9,0,0)&&proof[9]==3);
 assert(!taxi_proof_packet(proof,42,7,9,taxi,0)&&!taxi_proof_packet(proof,42,7,9,model_hash("mule"),1));
 TaxiGeneration gen;gen.observe(10);auto a=gen.generation;gen.observe(10);assert(gen.generation==a);gen.observe(11);assert(gen.generation!=a);a=gen.generation;gen.observe(0);gen.observe(11);assert(gen.generation!=a);gen.reset();assert(!gen.generation&&!gen.handle);
 ModulePacket packet{};assert(module_request(packet,42,1,1,ModuleCommand::StartVerifiedTaxi,0,0,{}));
 assert(!module_request(packet,42,1,1,ModuleCommand::Configure,module_taxi_proof,0,{}));
 OnlineMiniController ui;ModuleState s{};s.host=42;s.epoch=1;s.supported=module_supported;s.enabled=module_jobs;s.job_draft=2;
 auto sendMock=[](ModuleCommand cmd,uint16_t,uint8_t,const std::vector<ModulePoint>&){return cmd==ModuleCommand::StartVerifiedTaxi;};
 assert(ui.act(OnlineMiniAction::StartVerifiedTaxi,s,42,true,true,{},sendMock)==OnlineMiniResult::Unavailable);
 s.supported|=module_taxi_proof;assert(ui.act(OnlineMiniAction::StartVerifiedTaxi,s,42,true,true,{},sendMock)==OnlineMiniResult::RequestSent);
 if(argc==1)return 0;
 assert(argc==2);auto port=unsigned(std::strtoul(argv[1],nullptr,10));assert(port>=1024&&port<=65535&&port!=27890&&port!=27891);
 Client host,guest;Pose h{},g{};h.car=1;g.car=8;bool guest_proof=false;uint32_t taxi_handle=101;
 auto pump=[&](){auto now=Clock::now();host.tick(h,now,"127.0.0.1",port);guest.tick(g,now,"127.0.0.1",port);host.send_story_sample(false,now);if(host.story(now).id==host.identity())guest.send_story_sample(false,now);
  host.send_taxi_driver(0,0,h,now);if(guest_proof)guest.send_taxi_driver(taxi_handle,taxi_handle?taxi:0,g,now);std::this_thread::sleep_for(std::chrono::milliseconds(25));};
 auto until=[&](auto condition){auto end=Clock::now()+std::chrono::seconds(7);while(Clock::now()<end){pump();if(condition())return;}assert(false&&"timed out");};
 auto wait=[&](int ms){auto end=Clock::now()+std::chrono::milliseconds(ms);while(Clock::now()<end)pump();};
 until([&]{return host.modules(Clock::now()).supported==module_supported&&guest.modules(Clock::now()).supported==module_supported;});
 assert(host.story(Clock::now()).id==host.identity());assert(!host.send_module(ModuleCommand::StartVerifiedTaxi,Clock::now()));
 auto send=[&](Client& c,ModuleCommand cmd,uint16_t mask=0){until([&]{return c.send_module(cmd,Clock::now(),mask);});};
 send(host,ModuleCommand::Configure,module_jobs);
 until([&]{return (host.modules(Clock::now()).supported&module_taxi_proof)&&guest.modules(Clock::now()).enabled==module_jobs;});
 assert(!(guest.modules(Clock::now()).supported&module_taxi_proof));
 send(host,ModuleCommand::JobPoint);until([&]{return host.modules(Clock::now()).job_draft==1;});
 h.x=100;wait(400);send(host,ModuleCommand::JobPoint);until([&]{return host.modules(Clock::now()).job_draft==2;});
 send(host,ModuleCommand::StartVerifiedTaxi);until([&]{return guest.modules(Clock::now()).job_kind==3&&guest.modules(Clock::now()).job_state==1;});
 send(guest,ModuleCommand::AcceptJob);wait(600);assert(guest.modules(Clock::now()).job_state==1);
 guest_proof=true;until([&]{return (guest.modules(Clock::now()).supported&module_taxi_proof)!=0;});
 send(guest,ModuleCommand::AcceptJob);until([&]{return guest.modules(Clock::now()).job_state==3;});
 // Identical model, different actual local handle => generation replacement aborts.
 taxi_handle=102;until([&]{return guest.modules(Clock::now()).job_state==6&&guest.modules(Clock::now()).job_points==0;});
 send(host,ModuleCommand::StopRace);until([&]{return !guest.modules(Clock::now()).job_active;});
 send(host,ModuleCommand::StartVerifiedTaxi);until([&]{return guest.modules(Clock::now()).job_state==1;});
 send(guest,ModuleCommand::AcceptJob);until([&]{return guest.modules(Clock::now()).job_state==3;});
 for(int i=1;i<=20;i++){g.x=float(i*5);wait(100);}
 until([&]{return guest.modules(Clock::now()).job_state==4;});
 send(guest,ModuleCommand::CompleteJob);until([&]{return guest.modules(Clock::now()).job_state==5&&guest.modules(Clock::now()).job_points>0;});
 send(host,ModuleCommand::StopRace);until([&]{return !guest.modules(Clock::now()).job_active;});
 send(host,ModuleCommand::StartVerifiedTaxi);until([&]{return guest.modules(Clock::now()).job_state==1;});
 send(guest,ModuleCommand::AcceptJob);until([&]{return guest.modules(Clock::now()).job_state==2;});
 guest_proof=false;until([&]{return guest.modules(Clock::now()).job_state==6&&guest.modules(Clock::now()).job_points==0;});
 std::puts("verified taxi capability, legacy rejection, actual generation replacement, exact checkpoints and expiry passed");
}
