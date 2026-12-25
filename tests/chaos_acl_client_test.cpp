// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <thread>
#include <cstdio>
using namespace llmp_native;
int main(int argc,char** argv){
 if(argc!=3)return 2;
 const unsigned host_port=unsigned(std::strtoul(argv[1],nullptr,10)),guest_port=unsigned(std::strtoul(argv[2],nullptr,10));
 assert(host_port&&guest_port&&host_port<=65535&&guest_port<=65535&&host_port!=guest_port);
 Client host,guest;Pose h{},g{};h.car=1;bool guest_ready=false,host_live=true;const char* phase="initial host";
 auto pump=[&](){auto now=Clock::now();if(host_live){host.tick(h,now,"127.0.0.1",host_port);host.send_story_sample(false,now);}if(guest_ready){guest.tick(g,now,"127.0.0.1",guest_port);if(host_live)guest.send_story_sample(false,now);}std::this_thread::sleep_for(std::chrono::milliseconds(25));};
 auto until=[&](auto condition){auto end=Clock::now()+std::chrono::seconds(7);while(Clock::now()<end){pump();if(condition())return;}std::fprintf(stderr,"bounded retry timed out in phase: %s\n",phase);assert(false&&"bounded retry timed out");};
 until([&]{return host.story(Clock::now()).id&&host.story(Clock::now()).id==host.identity()&&host.modules(Clock::now()).supported==module_supported;});
 const auto old_host=host.identity();guest_ready=true;phase="guest negotiation";until([&]{return guest.story(Clock::now()).id==old_host&&guest.host_permissions(Clock::now()).supported==aclAll;});
 assert(guest.trainer_rights(Clock::now())==0);
 auto grant=[&](uint16_t rights){phase=rights==0?"revoke":rights==aclHeal?"grant heal":"grant vehicle";until([&]{if(guest.trainer_rights(Clock::now())==rights)return true;host.send_acl(ACLCommand::SetPlayer,Clock::now(),rights,guest.identity());return false;});};
 grant(aclHeal);grant(0);
 auto stable=Clock::now()+std::chrono::milliseconds(700);while(Clock::now()<stable){pump();assert(guest.trainer_rights(Clock::now())==0);}
 grant(aclVehicle);
 phase="configure trial";until([&]{if(host.modules(Clock::now()).enabled==module_trial)return true;host.send_module(ModuleCommand::Configure,Clock::now(),module_trial);return false;});
 phase="start trial";until([&]{if(host.modules(Clock::now()).trial_active)return true;host.send_module(ModuleCommand::StartTrial,Clock::now(),0,1,{{0,0,0},{100,0,0}});return false;});
 phase="guest trial suspension";until([&]{return guest.modules(Clock::now()).trial_active&&guest.host_permissions(Clock::now()).suspended&&guest.trainer_rights(Clock::now())==0;});
 phase="stop trial";until([&]{if(!host.modules(Clock::now()).trial_active)return true;host.send_module(ModuleCommand::StopRace,Clock::now());return false;});
 phase="guest grant restored";until([&]{return !guest.modules(Clock::now()).race_active&&guest.trainer_rights(Clock::now())==aclVehicle;});
 grant(0);grant(aclHeal);
 // Stopped host no longer sends. Guest remains a connected observer, but
 // its cached old authority cannot survive the relay host/ACL TTL.
 host_live=false;phase="host expiry";until([&]{return guest.story(Clock::now()).id!=old_host&&guest.trainer_rights(Clock::now())==0;});
 std::puts("bounded native retries, revocation, active-event suspension, restored grant, host expiry all passed");
}
