// SPDX-License-Identifier: GPL-3.0-only
// Actual private LAN Client, menu and Go relay. Run only with verify_acl_delayed.py:
// ephemeral loopback relay/proxy, no game, no real profiles, no discovery sends.
#include "../game-adapters/liberty-pro-max/llmp_menu.h"
#include <cassert>
#include <cstdio>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){
 assert(argc==3);
 const auto relay=std::strtoul(argv[1],nullptr,10),proxy=std::strtoul(argv[2],nullptr,10);
 assert(relay>=1024&&relay<=65535&&proxy>=1024&&proxy<=65535&&relay!=proxy);
 assert(relay!=27890&&relay!=27891&&proxy!=27890&&proxy!=27891);
 Client host,guest;Menu menu;menu.init("127.0.0.1",unsigned(proxy),true,DiscoveryScope::LoopbackOnly);
 menu.join_configured(host);Pose h{},g{};
 auto pump=[&](){
  auto now=Clock::now();
  host.tick(h,now,"127.0.0.1",unsigned(proxy));guest.tick(g,now,"127.0.0.1",unsigned(relay));
  host.send_story_sample(false,now);
  if(host.story(now).id==host.identity())guest.send_story_sample(false,now);
  std::this_thread::sleep_for(std::chrono::milliseconds(25));
 };
 auto until=[&](auto condition){auto end=Clock::now()+std::chrono::seconds(6);while(Clock::now()<end){pump();if(condition())return;}assert(false&&"timed out");};
 until([&](){auto now=Clock::now();return host.story(now).id==host.identity()&&host.host_permissions(now).supported==aclAll&&guest.host_permissions(now).supported==aclAll;});
 assert(host.host_permissions(Clock::now()).default_rights==0);
 assert(!guest.send_acl(ACLCommand::SetDefault,Clock::now(),aclAll));
 std::vector<std::string> labels;int key=0;
 auto step=[&](int k){
  key=k;labels.clear();
  menu.frame(host,Clock::now(),[&](int v){return key==v;},[](float,float,float,float,unsigned,unsigned,unsigned,unsigned){},
   [&](float,float,const std::string& value,float,unsigned,unsigned,unsigned){labels.push_back(value);});
 };
 auto has=[&](const char* label){return std::find(labels.begin(),labels.end(),label)!=labels.end();};
 // Programmatic menu open deliberately does NOT trigger the regular F10
 // LAN discovery query (including the fixed loopback discovery port).
 menu.toggle(false);step(0x27);step(0x28);step(0x0d);step(0);
 assert(has("Default: heal + armour"));
 until([&](){step(0x0d);return host.acl_write_status(Clock::now())==ACLWriteStatus::Pending;});
 until([&](){return guest.trainer_rights(Clock::now())==aclHeal;});
 // Go accepted Heal, but the proxy is withholding all newer host replies.
 // It sends the saved baseline at +1.8 s; at timeout it remains fresh.
 until([&](){auto now=Clock::now();auto a=host.host_permissions(now);
  return host.acl_write_status(now)==ACLWriteStatus::Unconfirmed&&a.supported==aclAll&&a.default_rights==0;});
 auto now=Clock::now();assert(host.acl_edit_blocked(now)&&host.acl_retry_available(now));
 assert(!host.send_acl(ACLCommand::SetDefault,now,aclVehicle));
 step(0);assert(has("Unconfirmed; retry exact request or wait"));
 // Enter on the stale first default row does not send an edit.
 step(0x0d);step(0);
 assert(host.acl_write_status(Clock::now())==ACLWriteStatus::Unconfirmed);
 assert(guest.trainer_rights(Clock::now())==aclHeal);
 // Four default rows + two registered roster rows precede the explicit
 // exact-retry action. Exercise the ACTUAL menu action, not just retry_acl().
 for(int i=0;i<6;++i)step(0x28);
 assert(has("Retry exact unconfirmed permission"));
 until([&](){step(0x0d);return host.acl_write_status(Clock::now())==ACLWriteStatus::Pending;});
 until([&](){auto t=Clock::now();return host.acl_write_status(t)==ACLWriteStatus::Confirmed&&host.host_permissions(t).default_rights==aclHeal;});
 assert(!host.acl_edit_blocked(Clock::now()));
 // A no-op is already confirmed and does not send a mutation. Then the
 // fresh v2 Avatar permission can be set without overwriting Heal.
 until([&](){return host.send_acl(ACLCommand::SetDefault,Clock::now(),aclHeal);});
 assert(host.acl_write_status(Clock::now())==ACLWriteStatus::Confirmed);
 until([&](){return host.send_acl(ACLCommand::SetDefault,Clock::now(),aclHeal|aclAvatar);});
 until([&](){auto t=Clock::now();return host.acl_write_status(t)==ACLWriteStatus::Confirmed&&guest.trainer_rights(t)==(aclHeal|aclAvatar);});
 std::puts("PASS real Go relay delayed ACL: stale menu/API locked, exact retry, late revision, v2 Avatar retained");
}
