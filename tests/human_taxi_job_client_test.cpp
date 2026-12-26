#include "../game-adapters/liberty-pro-max/llmp_online_menu.h"
#include <cassert>
#include <thread>
#include <cstdio>
using namespace llmp_native;
int main(int argc,char** argv){
 HumanTaxiPacket proof{};
 HumanTaxiWitness w{11,22,5,7,9,1,1,1};assert(human_taxi_packet(proof,11,8,2,w)&&proof[9]==1&&module_get32(proof.data()+52)==9);
 assert(!human_taxi_packet(proof,22,8,2,w));w.role=2;w.taxi_gen=0;assert(human_taxi_packet(proof,22,8,2,w));assert(human_taxi_packet(proof,22,8,2,{}));
 ModuleState s{};s.job_active=true;s.job_kind=4;s.job_state=2;s.job_token=5;s.joined=true;s.count=2;s.standings[0].id=11;s.standings[0].role=7;s.standings[1].id=22;s.standings[1].role=8;
 assert(human_taxi_scope(s,11).role==1&&human_taxi_scope(s,22).role==2&&!human_taxi_scope(s,33).token);
 if(argc==1)return 0;assert(argc==2);auto port=unsigned(std::strtoul(argv[1],nullptr,10));assert(port>=1024&&port<=65535&&port!=27890&&port!=27891);
 Client host,guest;Pose h{},g{};h.car=8;bool seated=false,departed=false;uint32_t taxi_handle=101;const auto taxi=model_hash("taxi");
 auto pump=[&](){auto now=Clock::now();if(seated){g=h;g.owner=host.identity();g.seat=1;}else{g.car=0;g.owner=0;g.seat=0;}
  host.tick(h,now,"127.0.0.1",port);guest.tick(g,now,"127.0.0.1",port);host.send_story_sample(false,now);if(host.story(now).id==host.identity())guest.send_story_sample(false,now);
  host.send_taxi_driver(taxi_handle,taxi,h,now);guest.send_taxi_driver(0,0,g,now);
  if(host.identity()){WorldEntity self{};self.id=self.owner=host.identity();self.kind=WorldPlayer;self.op=WorldSpawn;self.model=model_hash("ig_roman");self.x=h.x;self.y=h.y;self.z=h.z;self.heading=h.h;self.health=100;add_driver_seat_map(self,{8,7,3,0});host.send_world({self},now);}
  auto sendWitness=[&](Client& c){auto m=c.modules(now);auto scope=human_taxi_scope(m,c.identity());HumanTaxiWitness w{};if(scope.token&&(seated||departed)){w=scope;w.phase=seated?1:2;w.seat=1;w.seat_map=7;w.taxi_gen=w.role==1?host.taxi_generation():0;}c.send_human_taxi(true,w,now);};
  sendWitness(host);sendWitness(guest);std::this_thread::sleep_for(std::chrono::milliseconds(25));};
 auto until=[&](auto condition){auto end=Clock::now()+std::chrono::seconds(8);while(Clock::now()<end){pump();if(condition())return;}assert(false&&"timed out");};
 auto wait=[&](int ms){auto end=Clock::now()+std::chrono::milliseconds(ms);while(Clock::now()<end)pump();};
 until([&]{return host.modules(Clock::now()).supported==module_supported&&guest.modules(Clock::now()).supported==module_supported;});
 auto send=[&](Client& c,ModuleCommand cmd,uint16_t mask=0){until([&]{return c.send_module(cmd,Clock::now(),mask);});};
 send(host,ModuleCommand::Configure,module_jobs);until([&]{return (host.modules(Clock::now()).supported&module_human_taxi_proof)&&(guest.modules(Clock::now()).supported&module_human_taxi_proof);});
 send(host,ModuleCommand::JobPoint);until([&]{return host.modules(Clock::now()).job_draft==1;});
 h.x=100;wait(400);send(host,ModuleCommand::JobPoint);until([&]{return host.modules(Clock::now()).job_draft==2;});
 send(host,ModuleCommand::StartHumanTaxi);until([&]{return guest.modules(Clock::now()).job_kind==4&&guest.modules(Clock::now()).job_state==1;});
 h.x=0;wait(400);send(host,ModuleCommand::AcceptJob);until([&]{return guest.modules(Clock::now()).job_state==2;});
 send(guest,ModuleCommand::JoinHumanTaxi);until([&]{return guest.modules(Clock::now()).count==2&&guest.modules(Clock::now()).joined;});
 wait(300);assert(host.modules(Clock::now()).job_state==2);seated=true;until([&]{return host.modules(Clock::now()).job_state==3;});
 for(int i=1;i<=20;i++){h.x=float(i*5);wait(100);}
 assert(host.modules(Clock::now()).job_state==3);seated=false;departed=true;g.x=h.x;
 until([&]{return host.modules(Clock::now()).job_state==4;});
 send(host,ModuleCommand::CompleteJob);until([&]{return host.modules(Clock::now()).job_state==5&&host.modules(Clock::now()).job_points>0;});
 std::puts("dual human taxi seat/exit witnesses and ordered checkpoint completion passed");
}
