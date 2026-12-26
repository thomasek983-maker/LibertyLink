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
 // Same-revision snapshots cannot contradict authority policy; roster-only
 // additions are legitimate and may retain the revision.
 const auto t=Clock::now();HostStoryState authority{42,3,false,t};
 ACLState first{};first.host=first.recipient=42;first.epoch=3;first.revision=7;
 first.supported=aclAll;first.default_rights=first.rights=aclHeal;first.suspended=false;
 first.count=1;first.rows[0]={42,aclHeal,aclHeal,false};
 ACLState accepted{};assert(accept_acl_state(accepted,first,authority,42,t));
 auto contradictory=first;contradictory.default_rights=contradictory.rights=0;
 contradictory.rows[0]={42,0,0,false};
 assert(!accept_acl_state(accepted,contradictory,authority,42,t+std::chrono::milliseconds(1)));
 auto roster=first;roster.count=2;roster.rows[1]={55,aclHeal,aclHeal,false};
 assert(accept_acl_state(accepted,roster,authority,42,t+std::chrono::milliseconds(2)));
 contradictory.revision++;
 assert(accept_acl_state(accepted,contradictory,authority,42,t+std::chrono::milliseconds(3)));
 assert(!accept_acl_state(accepted,first,authority,42,t+std::chrono::milliseconds(4)));
 ACLWrite write;write.begin(authority,first.revision,ACLCommand::SetPlayer,aclVehicle,55,t);
 assert(write.status(authority,42,t)==ACLWriteStatus::Pending);
 write.observe(roster,authority,42,t+std::chrono::milliseconds(1));
 assert(write.status(authority,42,t)==ACLWriteStatus::Pending);
 auto expected=roster;expected.revision++;expected.rows[1]={55,aclVehicle,aclVehicle,true};
 write.observe(expected,authority,42,t+std::chrono::milliseconds(2));
 assert(write.status(authority,42,t+std::chrono::milliseconds(2))==ACLWriteStatus::Confirmed);
 write.begin(authority,first.revision,ACLCommand::ClearPlayer,0,55,t);
 assert(write.status(authority,42,t+std::chrono::seconds(2))==ACLWriteStatus::Unconfirmed);
 write.observe(roster,authority,42,t+std::chrono::seconds(3));
 assert(write.status(authority,42,t+std::chrono::seconds(3))==ACLWriteStatus::Unconfirmed);
 write.begin(authority,first.revision,ACLCommand::SetDefault,aclVehicle,0,t);
 auto migrated=authority;migrated.epoch++;migrated.id=55;
 assert(write.status(migrated,42,t)==ACLWriteStatus::Unconfirmed);
 // Delayed heartbeat at 1.8 s keeps the old confirmed policy fresh even
 // after the 2 s lost-write timeout. The old client permits a second toggle.
 ACLWrite delayed;delayed.begin(authority,first.revision,ACLCommand::SetDefault,aclVehicle,0,t);
 ACLState old=first;
 assert(accept_acl_state(old,first,authority,42,t+std::chrono::milliseconds(1800)));
 delayed.observe(old,authority,42,t+std::chrono::milliseconds(1800));
 const auto after=t+std::chrono::milliseconds(2100);
 assert(after-old.seen<std::chrono::seconds(2));
 assert(delayed.status(authority,42,after)==ACLWriteStatus::Unconfirmed);
 assert(delayed.blocks(authority,42));
 // Even a newer unrelated revision is not confirmation (e.g. race lock).
 auto unrelated=first;unrelated.revision++;
 delayed.observe(unrelated,authority,42,after);
 assert(delayed.blocks(authority,42));
 // A matching old/reordered revision is also insufficient.
 auto matching=first;matching.default_rights=matching.rights=aclVehicle;
 matching.rows[0]={42,aclVehicle,aclVehicle,false};
 delayed.observe(matching,authority,42,after);
 assert(delayed.blocks(authority,42));
 // An actual matching later revision can resolve even after the timeout.
 matching.revision=unrelated.revision+1;
 delayed.observe(matching,authority,42,after);
 assert(delayed.status(authority,42,after)==ACLWriteStatus::Confirmed);
 assert(!delayed.blocks(authority,42));
 // Rejected or lost requests stay locked in their epoch unless a later
 // matching revision confirms them. A verified newer epoch may retire the
 // obsolete request only after fresh matching authority is observed.
 delayed.begin(authority,matching.revision,ACLCommand::SetDefault,aclHeal,0,after);
 delayed.observe(matching,authority,42,after+std::chrono::seconds(3));
 assert(delayed.blocks(authority,42));
 // Missing authority, a story-only edge, a wrong recipient, and an
 // unrelated old revision cannot relinquish an unconfirmed write.
 auto next=authority;next.epoch++;
 auto fresh=matching;fresh.epoch=next.epoch;fresh.revision++;
 assert(delayed.status(next,42,after+std::chrono::seconds(3))==ACLWriteStatus::Unconfirmed);
 delayed.observe(matching,next,42,after+std::chrono::seconds(3));
 assert(delayed.status(next,42,after+std::chrono::seconds(3))==ACLWriteStatus::Unconfirmed);
 auto wrong_recipient=fresh;wrong_recipient.recipient=55;
 delayed.observe(wrong_recipient,next,42,after+std::chrono::seconds(3));
 assert(delayed.status(next,42,after+std::chrono::seconds(3))==ACLWriteStatus::Unconfirmed);
 auto wrong_revision=fresh;wrong_revision.revision=matching.revision;
 delayed.observe(wrong_revision,next,42,after+std::chrono::seconds(3));
 assert(delayed.status(next,42,after+std::chrono::seconds(3))==ACLWriteStatus::Unconfirmed);
 delayed.observe(fresh,next,42,after+std::chrono::seconds(3));
 assert(delayed.status(next,42,after+std::chrono::seconds(3))==ACLWriteStatus::Idle);
 assert(!delayed.blocks(next,42));
 delayed={};assert(!delayed.blocks(authority,42));
 if(argc!=2&&argc!=3)return 0;
 const bool delayed_proxy=argc==3;
 const unsigned port=std::strtoul(argv[1],nullptr,10),host_port=delayed_proxy?std::strtoul(argv[2],nullptr,10):port;
 assert(port>=1024&&port<=65535&&port!=27890&&port!=27891&&host_port>=1024&&host_port<=65535&&host_port!=27890&&host_port!=27891);
 Client host,guest;Menu menu;menu.init("127.0.0.1",host_port,true,DiscoveryScope::LoopbackOnly);menu.join_configured(host);Pose h{},g{};bool mission=false;
 auto pump=[&](){auto now=Clock::now();host.tick(h,now,"127.0.0.1",host_port);guest.tick(g,now,"127.0.0.1",port);host.send_story_sample(mission,now);if(host.story(now).id==host.identity())guest.send_story_sample(false,now);std::this_thread::sleep_for(std::chrono::milliseconds(25));};
 auto until=[&](auto condition){auto end=Clock::now()+std::chrono::seconds(4);while(Clock::now()<end){pump();if(condition())return;}assert(false&&"timed out");};
 until([&](){return host.host_permissions(Clock::now()).supported==aclAll&&guest.host_permissions(Clock::now()).supported==aclAll;});
 assert(host.story(Clock::now()).id==host.identity());
 assert(!guest.send_acl(ACLCommand::SetDefault,Clock::now(),aclAll));
 // Drive actual F10 menu navigation against a real relay, not just direct API.
 std::vector<std::string> labels;int key=0;
 auto step=[&](int k){key=k;labels.clear();menu.frame(host,Clock::now(),[&](int v){return key==v;},[](float,float,float,float,unsigned,unsigned,unsigned,unsigned){},[&](float,float,const std::string& value,float,unsigned,unsigned,unsigned){labels.push_back(value);});};
 // Programmatic menu open deliberately avoids the regular fixed-port F10 discovery query.
 menu.toggle(false);step(0x27);step(0x28);step(0x0d);step(0);
 assert(std::find(labels.begin(),labels.end(),"Default: heal + armour")!=labels.end());
 step(0x28); // individual heal row follows master
 until([&](){step(0x0d);return std::find(labels.begin(),labels.end(),"Permission request sent")!=labels.end();});
 until([&](){return guest.trainer_rights(Clock::now())==aclHeal;});
 if(delayed_proxy){
  // The actual relay accepted Heal, but a proxy withholds every newer ACL
  // response and replays the old heartbeat at 1.8 seconds. Its mask remains
  // fresh past timeout; neither the actual client API nor F10 may overwrite.
  until([&](){auto now=Clock::now();auto a=host.host_permissions(now);
   return host.acl_write_status(now)==ACLWriteStatus::Unconfirmed&&a.supported==aclAll&&a.default_rights==0;});
  assert(!host.send_acl(ACLCommand::SetDefault,Clock::now(),aclVehicle));
  step(0);assert(std::any_of(labels.begin(),labels.end(),[](const auto& text){return text.find("Unconfirmed")!=std::string::npos||text.find("unconfirmed")!=std::string::npos;}));
  assert(host.acl_edit_blocked(Clock::now()));
  step(0x0d);step(0);
  assert(guest.trainer_rights(Clock::now())==aclHeal);
  until([&](){auto now=Clock::now();return host.acl_write_status(now)==ACLWriteStatus::Confirmed&&host.host_permissions(now).default_rights==aclHeal;});
  std::puts("actual relay delayed old ACL heartbeat rejected; late matching revision confirmed");
 }
 // Verify direct grant/revocation after restoring default.
 until([&](){return host.send_acl(ACLCommand::SetDefault,Clock::now(),0);});
 until([&](){return guest.trainer_rights(Clock::now())==0;});

 auto send=[&](Client& c,ACLCommand cmd,uint16_t mask=0,uint64_t target=0){until([&](){return c.send_acl(cmd,Clock::now(),mask,target);});};
 send(host,ACLCommand::SetPlayer,aclHeal|aclVehicle,guest.identity());
 until([&](){return guest.trainer_rights(Clock::now())==(aclHeal|aclVehicle);});
 assert(host.trainer_rights(Clock::now())==0);
 // Withhold host receive processing (e.g. latency/frame stalls) after a write.
 // Before the relay confirmation, the old cached mask must not authorize a
 // second read-modify-write toggle that overwrites the first one.
 send(host,ACLCommand::SetDefault,aclHeal);
 assert(host.acl_write_status(Clock::now())==ACLWriteStatus::Pending);
 std::this_thread::sleep_for(std::chrono::milliseconds(130));
 assert(host.host_permissions(Clock::now()).default_rights==0);
 assert(!host.send_acl(ACLCommand::SetDefault,Clock::now(),aclVehicle));
 until([&](){return host.host_permissions(Clock::now()).default_rights==aclHeal;});
 assert(host.acl_write_status(Clock::now())==ACLWriteStatus::Confirmed);
 send(host,ACLCommand::SetDefault,aclHeal|aclVehicle);
 until([&](){return host.host_permissions(Clock::now()).default_rights==(aclHeal|aclVehicle);});
 send(host,ACLCommand::SetDefault,0);
 until([&](){return host.host_permissions(Clock::now()).default_rights==0;});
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
 const auto oldHost=host.identity();
 send(host,ACLCommand::SetDefault,aclAll);
 until([&](){return host.host_permissions(Clock::now()).default_rights==aclAll;});
 host.disconnect();assert(host.acl_write_status(Clock::now())==ACLWriteStatus::Idle);
 // Allow old identities and host lease to expire. Reconnection is a new
 // authority: default grants and per-player overrides must not carry over.
 std::this_thread::sleep_for(std::chrono::milliseconds(3200));
 until([&](){return host.story(Clock::now()).id==host.identity()&&
     host.host_permissions(Clock::now()).supported==aclAll&&guest.host_permissions(Clock::now()).supported==aclAll;});
 assert(host.identity()!=oldHost&&host.host_permissions(Clock::now()).default_rights==0);
 assert(host.trainer_rights(Clock::now())==0&&guest.trainer_rights(Clock::now())==0);
 std::puts("native LLA1 per-player authority, solo trial suspension/result cleanup, mission suspension and revocation passed");
}
