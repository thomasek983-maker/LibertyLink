#include "../game-adapters/liberty-pro-max/llmp_menu.h"
#include <cassert>
#include <thread>
#include <cstdio>
using namespace llmp_native;
int main(int argc,char** argv){
 ModulePacket p{};
 assert(acl_request(p,42,1,1,ACLCommand::SetPlayer,aclAll,55));
 assert(!acl_request(p,42,1,1,ACLCommand::SetPlayer,aclAll,0));
 assert(!acl_request(p,42,1,1,ACLCommand::SetDefault,8,0));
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
 mission=true;until([&](){return guest.story(Clock::now()).active&&guest.trainer_rights(Clock::now())==0;});
 mission=false;until([&](){return !guest.story(Clock::now()).active&&guest.trainer_rights(Clock::now())==(aclHeal|aclVehicle);});
 send(host,ACLCommand::SetPlayer,0,guest.identity());
 until([&](){return guest.trainer_rights(Clock::now())==0;});
 guest.disconnect();assert(guest.trainer_rights(Clock::now())==0);
 std::puts("native LLA1 per-player authority, mission suspension, revocation and disconnect passed");
}
