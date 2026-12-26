#include "../game-adapters/liberty-pro-max/llmp_menu.h"
#include <cassert>
#include <thread>
#include <cstdio>
using namespace llmp_native;
int main(int argc,char** argv){
 KickPacket k{3,42,55,1,7};auto b=kick_packet(k);KickPacket got{};assert(parse_kick_notice(b.data(),b.size(),got)&&got.target==55&&got.epoch==7);b[36]=1;assert(!parse_kick_notice(b.data(),b.size(),got));
 if(argc!=2)return 0;unsigned port=unsigned(std::strtoul(argv[1],nullptr,10));Client host,guest;Menu menu,guest_menu;menu.init("127.0.0.1",port,true,DiscoveryScope::LoopbackOnly);menu.join_configured(host);guest_menu.init("127.0.0.1",port,true,DiscoveryScope::LoopbackOnly);guest_menu.join_configured(guest);Pose h{},g{};
 auto frame=[&](int key=0){auto now=Clock::now();host.tick(h,now,"127.0.0.1",port);guest.tick(g,now,"127.0.0.1",port);host.send_story_sample(false,now);if(host.story(now).id==host.identity())guest.send_story_sample(false,now);menu.frame(host,now,[&](int v){return v==key;},[](float,float,float,float,unsigned,unsigned,unsigned,unsigned){},[](float,float,const std::string&,float,unsigned,unsigned,unsigned){});std::this_thread::sleep_for(std::chrono::milliseconds(25));};
 auto until=[&](auto condition){auto end=Clock::now()+std::chrono::seconds(5);while(Clock::now()<end){frame();if(condition())return;}assert(false&&"timed out");};
 until([&]{return host.host_permissions(Clock::now()).supported&&guest.host_permissions(Clock::now()).supported;});auto old=guest.identity();auto epoch=host.story(Clock::now()).epoch;
 assert(!guest.send_kick(host.identity(),epoch,Clock::now()));assert(!host.send_kick(old,epoch+1,Clock::now()));assert(!host.send_kick(host.identity(),epoch,Clock::now()));
 until([&]{return host.send_acl(ACLCommand::SetPlayer,Clock::now(),aclHeal,old);});until([&]{return guest.trainer_rights(Clock::now())==aclHeal;});
 // F10 -> Host settings -> correct player -> remove -> default Cancel.
 frame(0x79);frame(0x27);frame(0x28);frame(0x0d);auto acl=host.host_permissions(Clock::now());size_t i=0;for(;i<acl.count;i++)if(acl.rows[i].id==old)break;assert(i<acl.count);for(size_t n=0;n<5+i;n++)frame(0x28);frame(0x0d);for(int n=0;n<6;n++)frame(0x28);frame(0x0d);frame(0x0d);assert(!guest.was_kicked());
 // Re-enter confirmation using cursor currently at zero, then choose deliberate Confirm.
 for(int n=0;n<6;n++)frame(0x28);frame(0x0d);frame(0x28);frame(0x0d);
 until([&]{return guest.was_kicked()&&host.kick_confirmed(old,Clock::now());});assert(!guest.connected(Clock::now())&&guest.identity()==0&&guest.trainer_rights(Clock::now())==0);
 for(int n=0;n<20;n++)frame();assert(guest.was_kicked()&&guest.identity()==0);
 // A user may be pressing Enter in the game when the kick opens F10.
 // That same-frame edge must not silently select Quick connect.
 auto guest_enter=[&]{guest_menu.frame(guest,Clock::now(),[](int key){return key==0x0d;},[](float,float,float,float,unsigned,unsigned,unsigned,unsigned){},[](float,float,const std::string&,float,unsigned,unsigned,unsigned){});};
 guest_enter();assert(guest_menu.open()&&!guest_menu.active()&&guest.identity()==0);
 guest_enter();assert(!guest_menu.open()&&guest_menu.active());
 until([&]{return guest.host_permissions(Clock::now()).supported!=0;});assert(guest.identity()!=old&&guest.trainer_rights(Clock::now())==0);
 std::puts("LLK1 current LAN session: host confirmation, receipt/kicked latch, no automatic reconnect, ACL cleanup, deliberate fresh join passed");
}
