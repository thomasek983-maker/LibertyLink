#include "../game-adapters/liberty-pro-max/llmp_menu.h"
#include <cassert>
#include <thread>
#include <cstdio>
using namespace llmp_native;
int main(int argc,char** argv){
 ModulePacket p{};
 assert(acl_request(p,42,1,1,ACLCommand::SetPlayer,aclAll,55));
 assert(!acl_request(p,42,1,1,ACLCommand::SetPlayer,aclAll,0));
 assert(!acl_request(p,42,1,1,ACLCommand::SetDefault,16,0));
 if(argc!=2)return 0;
 Client host,guest;Menu menu;menu.init("127.0.0.1",27890,true);menu.join_configured(host);Pose h{},g{};
 const unsigned port=std::strtoul(argv[1],nullptr,10);bool mission=false;
 auto pump=[&](){auto now=Clock::now();host.tick(h,now,"127.0.0.1",port);guest.tick(g,now,"127.0.0.1",port);host.send_story_sample(mission,now);if(host.story(now).id==host.identity())guest.send_story_sample(false,now);std::this_thread::sleep_for(std::chrono::milliseconds(25));};
 auto until=[&](auto condition){auto end=Clock::now()+std::chrono::seconds(4);while(Clock::now()<end){pump();if(condition())return;}assert(false&&"timed out");};
 until([&](){return host.host_permissions(Clock::now()).supported==aclAll&&guest.host_permissions(Clock::now()).supported==aclAll;});
 assert(host.story(Clock::now()).id==host.identity());
 assert(!guest.send_acl(ACLCommand::SetDefault,Clock::now(),aclAll));
 // Drive actual F10 menu navigation against a real relay, not just direct API.
 std::vector<std::string> labels;int key=0;
 auto step=[&](int k){key=k;labels.clear();menu.frame(host,Clock::now(),[&](int v){return key==v;},[](float,float,float,float,unsigned,unsigned,unsigned,unsigned){},[&](float,float,const std::string& value,float,unsigned,unsigned,unsigned){labels.push_back(value);});};
 step(0x79);for(int i=0;i<8;i++)step(0x28);step(0x0d);step(0);
 assert(std::find(labels.begin(),labels.end(),"Default: heal + armour")!=labels.end());
 until([&](){step(0x0d);return std::find(labels.begin(),labels.end(),"Permission request sent")!=labels.end();});
 until([&](){return guest.trainer_rights(Clock::now())==aclHeal;});
 // Verify direct grant/revocation after restoring default.
 until([&](){return host.send_acl(ACLCommand::SetDefault,Clock::now(),0);});
 until([&](){return guest.trainer_rights(Clock::now())==0;});

 auto send=[&](Client& c,ACLCommand cmd,uint16_t mask=0,uint64_t target=0){until([&](){return c.send_acl(cmd,Clock::now(),mask,target);});};
 send(host,ACLCommand::SetPlayer,aclHeal|aclVehicle,guest.identity());
 until([&](){return guest.trainer_rights(Clock::now())==(aclHeal|aclVehicle);});
 assert(host.trainer_rights(Clock::now())==0);
 // Version 2 solo Time Trial shares the server active-event lock with races.
 // Other enrolled/connected players are spectators, not trial participants.
 until([&](){return host.modules(Clock::now()).supported==module_supported&&guest.modules(Clock::now()).supported==module_supported;});
 auto send_mod=[&](ModuleCommand cmd,uint16_t mask=0,uint8_t laps=0,std::vector<ModulePoint> pts={}){until([&](){return host.send_module(cmd,Clock::now(),mask,laps,pts);});};
 send_mod(ModuleCommand::Configure,module_trial);
 until([&](){return guest.modules(Clock::now()).enabled==module_trial;});
 h={500,500,20,90,1};g=h;
 // The server explicitly requires the latest accepted driver pose. Wait for
 // its ACK instead of racing the 50-ms pose send throttle against StartTrial.
 until([&](){auto a=host.acknowledged;return a.car==1&&a.owner==host.identity()&&!a.seat&&a.x==500&&a.y==500;});
 send_mod(ModuleCommand::StartTrial,0,1,{{500,500,20},{600,500,20}});
 until([&](){auto x=host.modules(Clock::now());auto y=guest.modules(Clock::now());return x.trial_active&&x.joined&&x.checkpoint==1&&y.trial_active&&!y.joined&&y.count==1&&guest.trainer_rights(Clock::now())==0&&guest.host_permissions(Clock::now()).suspended;});
 assert(!guest.send_module(ModuleCommand::StartTrial,Clock::now(),0,1,{{500,500,20},{600,500,20}}));
 g.x=600;for(int i=0;i<20;++i)pump();
 assert(guest.modules(Clock::now()).trial_active&&!guest.modules(Clock::now()).finish_ms);
 h.x=600;until([&](){auto x=host.modules(Clock::now());return x.trial_active&&x.finish_ms>0&&x.point_kind!=1;});
 assert(guest.trainer_rights(Clock::now())==0);
 auto hold=Clock::now()+std::chrono::seconds(12);
 while(Clock::now()<hold){pump();if(!guest.modules(Clock::now()).race_active&&guest.trainer_rights(Clock::now())==(aclHeal|aclVehicle))break;}
 assert(!guest.modules(Clock::now()).race_active&&guest.trainer_rights(Clock::now())==(aclHeal|aclVehicle));
 mission=true;until([&](){return guest.story(Clock::now()).active&&guest.trainer_rights(Clock::now())==0;});
 mission=false;until([&](){return !guest.story(Clock::now()).active&&guest.trainer_rights(Clock::now())==(aclHeal|aclVehicle);});
 send(host,ACLCommand::SetPlayer,0,guest.identity());
 until([&](){return guest.trainer_rights(Clock::now())==0;});
 guest.disconnect();assert(guest.trainer_rights(Clock::now())==0);
 std::puts("native LLA1 per-player authority, solo trial suspension/result cleanup, mission suspension and revocation passed");
}
