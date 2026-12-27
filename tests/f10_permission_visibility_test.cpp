// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_menu.h"
#include <cassert>
#include <iostream>
#include <thread>
using namespace llmp_native;

int main(int argc,char** argv){
 assert(argc==2);
 const unsigned port=std::strtoul(argv[1],nullptr,10);assert(port>=1024&&port<=65535);
 Client host;std::array<Client,3> guests;
 Menu host_menu,guest_menu;
 host_menu.init("127.0.0.1",port,true,DiscoveryScope::LoopbackOnly);
 guest_menu.init("127.0.0.1",port,true,DiscoveryScope::LoopbackOnly);
 host_menu.join_configured(host);guest_menu.join_configured(guests[0]);
 Pose pose{},guest_pose{};bool mission=false,hold_target_receive=false;
 auto pump=[&]{
  const auto now=Clock::now();host.tick(pose,now,"127.0.0.1",port);
  for(auto& guest:guests)if(!hold_target_receive||&guest!=&guests[0])guest.tick(guest_pose,now,"127.0.0.1",port);
  host.send_story_sample(mission,now);
  if(host.story(now).id==host.identity())for(auto& guest:guests)guest.send_story_sample(false,now);
  std::this_thread::sleep_for(std::chrono::milliseconds(25));
 };
 auto until=[&](auto cond){
  const auto deadline=Clock::now()+std::chrono::seconds(5);
  while(Clock::now()<deadline){pump();if(cond())return;}
  assert(false&&"loopback ACL fixture timed out");
 };
 until([&]{auto now=Clock::now();if(host.host_permissions(now).count!=4)return false;for(auto& guest:guests)if(!guest.host_permissions(now).supported)return false;return true;});
 assert(host.story(Clock::now()).id==host.identity());
 const auto target=guests[0].identity();assert(target);
 until([&]{return host.send_acl(ACLCommand::SetDefault,Clock::now(),aclHeal|aclVehicle);});
 until([&]{return guests[0].trainer_rights(Clock::now())==(aclHeal|aclVehicle);});
 until([&]{return host.send_acl(ACLCommand::SetPlayer,Clock::now(),aclHeal,target);});
 until([&]{return host.acl_write_status(Clock::now())==ACLWriteStatus::Confirmed&&guests[0].trainer_rights(Clock::now())==aclHeal;});
 mission=true;
 until([&]{const auto now=Clock::now();return host.host_permissions(now).count==4&&host.host_permissions(now).suspended&&guests[0].host_permissions(now).suspended&&guests[0].trainer_rights(now)==0;});
 auto acl=host.host_permissions(Clock::now());assert(acl.default_rights==(aclHeal|aclVehicle));
 size_t index=0;while(index<acl.count&&acl.rows[index].id!=target)++index;
 assert(index<acl.count&&acl.rows[index].configured==aclHeal&&acl.rows[index].effective==0);
 const bool cs=czech_ui();
 struct TextCommand{float x,scale;std::string value;};
 std::vector<TextCommand> labels;
 auto has=[&](std::string_view value){return std::any_of(labels.begin(),labels.end(),[&](const auto& item){return item.value.find(value)!=std::string::npos;});};
 auto frame=[&](Menu& menu,Client& client,int key=0){
  labels.clear();menu.frame(client,Clock::now(),[&](int k){return k==key;},
    [](float x,float y,float w,float h,unsigned,unsigned,unsigned,unsigned){assert(x>=0&&y>=0&&w>0&&h>0&&x+w<=1.001f&&y+h<=1.001f);},
    [&](float x,float y,const std::string& s,float scale,unsigned,unsigned,unsigned){
     assert(x>=0&&y>=0&&x+F10Layout::estimate(s,scale)<=.916f&&s.size()<128);
     labels.push_back({x,scale,s});assert(labels.size()<=F10Layout::text_budget);
    });
 };
 auto open_permissions=[&](Menu& menu,Client& client){
  menu.toggle();frame(menu,client,0x27);
  assert(has(cs?"trainer pozastaven":"trainer paused"));
  frame(menu,client,0x28);frame(menu,client,0x0d);frame(menu,client);
 };
 open_permissions(host_menu,host);
 assert(has(cs?"Vychozi: zivot a vesta":"Default: heal + armour"));
 const bool host_pause=has(cs?"TRAINER POZASTAVEN":"TRAINER PAUSED");
 const bool default_pause=has(cs?"Nastaveni: Povoleno / pozastaveno":"Grant: Allowed / paused");
 for(size_t i=0;i<4+unsigned((acl.supported&aclAvatar)!=0)+index;++i)frame(host_menu,host,0x28);
 frame(host_menu,host,0x0d);frame(host_menu,host);
 const bool player_pause=has(cs?"TRAINER POZASTAVEN":"TRAINER PAUSED");
 const bool player_state=has(cs?"Nastaveni: Povoleno / Server: Zakazano":"Grant: Allowed / Relay: Blocked");
 if(!host_pause||!default_pause||!player_pause||!player_state){
  std::cerr<<"F10 hides paused trainer grants: host header="<<host_pause<<", default paused="<<default_pause<<", player header="<<player_pause<<", configured/effective detail="<<player_state<<"\n";
  return 2;
 }
 frame(host_menu,host,0x28);frame(host_menu,host); // individual heal row after master
 // A real configuration request may be confirmed while the trainer is
 // paused. Show its updated grant, not a fictitious active effect.
 auto configured=[&]{
  const auto current=host.host_permissions(Clock::now());
  for(size_t i=0;i<current.count;++i)if(current.rows[i].id==target)return current.rows[i].configured;
  return uint16_t(0xffff);
 };
 std::this_thread::sleep_for(std::chrono::milliseconds(130));
 frame(host_menu,host,0x0d);
 assert(has(cs?"Zmena opravneni odeslana":"Permission request sent"));
 until([&]{return configured()==0&&host.acl_write_status(Clock::now())==ACLWriteStatus::Confirmed;});
 frame(host_menu,host);assert(has(cs?"TRAINER POZASTAVEN":"TRAINER PAUSED")&&has(cs?"Nastaveni: Zakazano / Server: Zakazano":"Grant: Blocked / Relay: Blocked"));
 auto guest_grant=[&](uint16_t grant){
  const auto now=Clock::now();const auto a=guests[0].host_permissions(now);
  if(!a.suspended||!a.supported||a.recipient!=target||guests[0].trainer_rights(now)!=0)return false;
  for(size_t i=0;i<a.count;++i)if(a.rows[i].id==target)return a.rows[i].configured==grant&&a.rows[i].effective==0;
  return false;
 };
 until([&]{return guest_grant(0);});
 // Force a real recipient receive delay: host can confirm its write while
 // guest is still correctly displaying the previous confirmed grant.
 hold_target_receive=true;
 std::this_thread::sleep_for(std::chrono::milliseconds(130));
 frame(host_menu,host,0x0d);
 until([&]{return configured()==aclHeal&&host.acl_write_status(Clock::now())==ACLWriteStatus::Confirmed;});
 assert(guest_grant(0));
 frame(host_menu,host);assert(has(cs?"TRAINER POZASTAVEN":"TRAINER PAUSED")&&has(cs?"Nastaveni: Povoleno / Server: Zakazano":"Grant: Allowed / Relay: Blocked"));
 open_permissions(guest_menu,guests[0]);
 assert(has(cs?"TRAINER POZASTAVEN":"TRAINER PAUSED"));
 assert(has(cs?"Nastaveni: Zakazano / Relace: Zakazano":"Grant: Blocked / Session: Blocked"));
 const auto confirmed_revision=host.host_permissions(Clock::now()).revision;
 hold_target_receive=false;
 until([&]{return guest_grant(aclHeal)&&guests[0].host_permissions(Clock::now()).revision==confirmed_revision;});
 frame(guest_menu,guests[0]);
 assert(has(cs?"TRAINER POZASTAVEN":"TRAINER PAUSED"));
 assert(has(cs?"Nastaveni: Povoleno / Relace: Zakazano":"Grant: Allowed / Session: Blocked"));
 // Same grant visibly resumes only once the actual network session gate does.
 mission=false;
 until([&]{return !host.host_permissions(Clock::now()).suspended&&guests[0].trainer_rights(Clock::now())==aclHeal;});
 frame(host_menu,host);
 assert(!has(cs?"TRAINER POZASTAVEN":"TRAINER PAUSED")&&has(cs?"Nastaveni: Povoleno / Server: Povoleno":"Grant: Allowed / Relay: Allowed"));
 frame(guest_menu,guests[0]);
 assert(!has(cs?"TRAINER POZASTAVEN":"TRAINER PAUSED")&&has(cs?"Nastaveni: Povoleno / Relace: Povoleno":"Grant: Allowed / Session: Allowed"));
 // A genuine relay-approved solo trial has the same effective suspension.
 until([&]{return host.send_module(ModuleCommand::Configure,Clock::now(),module_trial);});
 until([&]{return host.modules(Clock::now()).enabled==module_trial;});
 pose={500,500,20,90,1};
 until([&]{const auto a=host.acknowledged;return a.car==1&&a.owner==host.identity()&&!a.seat&&a.x==500;});
 until([&]{return host.send_module(ModuleCommand::StartTrial,Clock::now(),0,1,{{500,500,20},{600,500,20}});});
 until([&]{const auto now=Clock::now();return host.modules(now).trial_active&&host.host_permissions(now).suspended&&guests[0].trainer_rights(now)==0;});
 frame(host_menu,host);
 assert(has(cs?"TRAINER POZASTAVEN":"TRAINER PAUSED")&&has(cs?"Nastaveni: Povoleno / Server: Zakazano":"Grant: Allowed / Relay: Blocked"));
 frame(guest_menu,guests[0]);
 assert(has(cs?"TRAINER POZASTAVEN":"TRAINER PAUSED")&&has(cs?"Nastaveni: Povoleno / Relace: Zakazano":"Grant: Allowed / Session: Blocked"));
 until([&]{return host.send_module(ModuleCommand::StopRace,Clock::now());});
 until([&]{return !host.host_permissions(Clock::now()).suspended&&guests[0].trainer_rights(Clock::now())==aclHeal;});
 frame(guest_menu,guests[0]);assert(!has(cs?"TRAINER POZASTAVEN":"TRAINER PAUSED"));
 // Atomic bulk switches drive the very same F10 action path. Distinct avatar
 // and explicit per-player overrides must survive the default switch.
 until([&]{return host.send_acl(ACLCommand::SetPlayer,Clock::now(),aclHeal|aclAvatar,target);});
 until([&]{return configured()==(aclHeal|aclAvatar)&&host.acl_write_status(Clock::now())==ACLWriteStatus::Confirmed;});
 frame(host_menu,host,0x26);frame(host_menu,host);
 assert(has(cs?"LAN cheaty hrace":"Player LAN cheats")&&has(cs?"CASTECNE":"PARTIAL"));
 std::this_thread::sleep_for(std::chrono::milliseconds(130));
 frame(host_menu,host,0x0d);
 until([&]{return configured()==aclAvatar&&host.acl_write_status(Clock::now())==ACLWriteStatus::Confirmed;});
 frame(host_menu,host);assert(has(cs?"VYPNUTO":"OFF"));
 std::this_thread::sleep_for(std::chrono::milliseconds(130));
 frame(host_menu,host,0x0d);
 until([&]{return configured()==aclAll&&host.acl_write_status(Clock::now())==ACLWriteStatus::Confirmed;});
 frame(host_menu,host);assert(has(cs?"ZAPNUTO":"ON"));
 // Default is independent: set avatar + partial cheats and turn the bulk
 // mask OFF then ON through actual menu, leaving explicit target override.
 until([&]{return host.send_acl(ACLCommand::SetDefault,Clock::now(),aclHeal|aclAvatar);});
 until([&]{return host.host_permissions(Clock::now()).default_rights==(aclHeal|aclAvatar)&&host.acl_write_status(Clock::now())==ACLWriteStatus::Confirmed;});
 frame(host_menu,host,0x08);frame(host_menu,host);
 assert(has(cs?"Vychozi LAN cheaty (dedene)":"Default LAN cheats (inherited)")&&has(cs?"CASTECNE":"PARTIAL"));
 std::this_thread::sleep_for(std::chrono::milliseconds(130));
 frame(host_menu,host,0x0d);
 until([&]{return host.host_permissions(Clock::now()).default_rights==aclAvatar&&host.acl_write_status(Clock::now())==ACLWriteStatus::Confirmed;});
 assert(configured()==aclAll);
 until([&]{return guests[1].trainer_rights(Clock::now())==aclAvatar&&guests[0].trainer_rights(Clock::now())==aclAll;});
 frame(host_menu,host);assert(has(cs?"VYPNUTO":"OFF"));
 std::this_thread::sleep_for(std::chrono::milliseconds(130));
 frame(host_menu,host,0x0d);
 until([&]{return host.host_permissions(Clock::now()).default_rights==aclAll&&host.acl_write_status(Clock::now())==ACLWriteStatus::Confirmed;});
 until([&]{return guests[1].trainer_rights(Clock::now())==aclAll;});
 assert(configured()==aclAll);
 // Guest summary is informational and Enter cannot send a grant request.
 frame(guest_menu,guests[0]);assert(has(cs?"LAN cheaty":"LAN cheats"));
 frame(guest_menu,guests[0],0x0d);
 assert(!guests[0].send_acl(ACLCommand::SetDefault,Clock::now(),0));
 std::cout<<"F10 full-roster configured/effective visibility and atomic cheat switches passed\n";
}
