// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_local_driver.h"
#include <cassert>
#include <limits>
#include <thread>
#include <cstdio>
using namespace llmp_native;
struct Reads {
 uint32_t me=1,driver_id=1,car=100,hash=model_hash("admiral");
 Pose position_value{500,500,20,90};
 bool seated=true,exists_value=true,remote=false,vanish_after_read=false;
 unsigned calls=0,pose_reads=0;
 bool in_car(uint32_t p){++calls;return p==me&&seated;}
 uint32_t current_car(uint32_t p){++calls;assert(p==me);return car;}
 bool exists(uint32_t h){++calls;assert(h==car);return exists_value;}
 bool replica(uint32_t h){++calls;assert(h==car);return remote;}
 uint32_t driver(uint32_t h){++calls;assert(h==car);return driver_id;}
 uint32_t model(uint32_t h){++calls;assert(h==car);return hash;}
 Pose position(uint32_t h){++calls;++pose_reads;assert(h==car);if(vanish_after_read)exists_value=false;return position_value;}
};
static void proof_fixture(){
 Reads op;
 assert(!read_local_driver(false,op.me,op).handle&&!op.calls);
 auto capture=read_local_driver(true,op.me,op);
 assert(capture.handle==op.car&&capture.reportable&&driving(capture.pose)&&capture.pose.car==1&&capture.pose.seat==0&&capture.pose.owner==0);
 assert(capture.pose.x==500&&capture.pose.h==90&&op.pose_reads==1);
 op.hash=model_hash("unsupported_vehicle");capture=read_local_driver(true,op.me,op);
 assert(capture.handle==op.car&&capture.reportable&&capture.pose.car==op.hash&&op.pose_reads==2); // every vehicle is reported by its model
 op.hash=model_hash("mule");capture=read_local_driver(true,op.me,op);
 assert(capture.handle==op.car&&capture.model==op.hash&&cargo_model_allowed(capture.model)&&capture.reportable&&op.pose_reads==3);
 op.driver_id=99;capture=read_local_driver(true,op.me,op);assert(!capture.handle&&!capture.model);
 op.driver_id=op.me;op.remote=true;capture=read_local_driver(true,op.me,op);assert(!capture.handle&&!capture.model);
 op.remote=false;op.hash=model_hash("admiral");op.driver_id=99;capture=read_local_driver(true,op.me,op);
 assert(!capture.handle&&!capture.reportable&&op.pose_reads==3); // passenger is never reported as a driver
 op.driver_id=op.me;op.remote=true;capture=read_local_driver(true,op.me,op);
 assert(!capture.handle&&!capture.reportable&&op.pose_reads==3); // remote avatar/parked visual excluded
 op.remote=false;op.seated=false;capture=read_local_driver(true,op.me,op);assert(!capture.handle);
 op.seated=true;op.position_value.x=std::numeric_limits<float>::infinity();capture=read_local_driver(true,op.me,op);
 assert(capture.handle==op.car&&!capture.reportable); // bad position never reaches relay
 op.position_value.x=500;op.vanish_after_read=true;capture=read_local_driver(true,op.me,op);
 assert(!capture.handle&&!capture.reportable); // revalidate after capture
}
int main(int argc,char** argv){
 proof_fixture();
 if(argc!=2){std::puts("read-only driver proof passed");return 0;}
 // Optional real Go relay test; no game engine calls. The same proof that
 // safe-mode Windows uses supplies the outbound LLN3 driver pose, while
 // missing proof falls back to pedestrian coordinates.
 Client host,guest;Reads host_ops,guest_ops;
 guest_ops.me=2;guest_ops.driver_id=2;guest_ops.car=200;
 const unsigned port=std::strtoul(argv[1],nullptr,10);
 auto pose=[](Reads& op){
  const auto driver=read_local_driver(true,op.me,op);return driver.reportable?driver.pose:op.position_value;
 };
 auto pump=[&](){auto now=Clock::now();host.tick(pose(host_ops),now,"127.0.0.1",port);guest.tick(pose(guest_ops),now,"127.0.0.1",port);host.send_story_sample(false,now);if(host.story(now).id==host.identity())guest.send_story_sample(false,now);std::this_thread::sleep_for(std::chrono::milliseconds(25));};
 auto until=[&](auto condition){auto end=Clock::now()+std::chrono::seconds(5);while(Clock::now()<end){pump();if(condition())return;}assert(false&&"timed out");};
 until([&](){return host.modules(Clock::now()).supported==module_supported&&guest.modules(Clock::now()).supported==module_supported;});
 assert(host.story(Clock::now()).id==host.identity());
 auto send=[&](Client& c,ModuleCommand cmd,uint16_t mask=0,uint8_t laps=0,std::vector<ModulePoint> pts={}){until([&](){return c.send_module(cmd,Clock::now(),mask,laps,pts);});};
 send(host,ModuleCommand::Configure,module_supported);until([&](){return guest.modules(Clock::now()).enabled==module_supported;});
 send(host,ModuleCommand::JoinParty);send(guest,ModuleCommand::JoinParty);
 until([&](){return host.modules(Clock::now()).joined&&guest.modules(Clock::now()).joined&&host.modules(Clock::now()).count==2;});
 send(host,ModuleCommand::StartRace,0,1,{{500,500,20},{600,500,20}});
 until([&](){return guest.modules(Clock::now()).race_active&&guest.modules(Clock::now()).checkpoint==1;});
 guest_ops.position_value.x=600;guest_ops.driver_id=99;
 for(int i=0;i<20;++i)pump();
 assert(guest.modules(Clock::now()).race_active&&!guest.modules(Clock::now()).finish_ms); // actual relay rejects passenger pose
 guest_ops.driver_id=guest_ops.me;guest_ops.remote=true;
 for(int i=0;i<20;++i)pump();
 assert(!guest.modules(Clock::now()).finish_ms); // remote vehicle proof excluded
 guest_ops.remote=false;
 until([&](){return guest.modules(Clock::now()).finish_ms>0;});
 send(host,ModuleCommand::StopRace);until([&](){return !guest.modules(Clock::now()).race_active;});
 std::puts("native read-only driver proof -> actual LLM1 relay checkpoint/finish passed");
}
