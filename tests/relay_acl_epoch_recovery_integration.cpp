// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
using namespace std::chrono;
int main(int argc,char** argv){
 if(argc!=3)return 2;
 const unsigned relay_port=unsigned(std::strtoul(argv[1],nullptr,10)),proxy_port=unsigned(std::strtoul(argv[2],nullptr,10));
 Client host,guest;Pose p{};
 auto until=[&](auto frame,auto check){auto end=Clock::now()+seconds(6);while(Clock::now()<end){auto now=Clock::now();frame(now);if(check(now))return true;std::this_thread::sleep_for(milliseconds(25));}return false;};
 bool mission=false;
 auto host_only=[&](auto now){host.tick(p,now,"127.0.0.1",proxy_port);host.send_story_sample(mission,now);};
 assert(until(host_only,[&](auto now){return host.connected(now)&&host.story(now).id==host.identity()&&host.host_permissions(now).supported==aclAll;}));
 const auto identity=host.identity();const auto epoch=host.story(Clock::now()).epoch;
 auto both=[&](auto now){host_only(now);guest.tick(p,now,"127.0.0.1",relay_port);guest.send_story_sample(false,now);};
 assert(until(both,[&](auto now){return guest.host_permissions(now).supported==aclAll&&guest.story(now).id==identity;}));
 // Proxy drops this actual host mutation before the relay can accept it.
 assert(until(both,[&](auto now){return host.send_acl(ACLCommand::SetDefault,now,aclHeal);}));
 assert(until(both,[&](auto now){return host.acl_write_status(now)==ACLWriteStatus::Unconfirmed&&host.host_permissions(now).supported==aclAll;}));
 auto now=Clock::now();
 assert(host.story(now).epoch==epoch&&host.host_permissions(now).default_rights==0&&guest.trainer_rights(now)==0);
 assert(!host.send_acl(ACLCommand::SetDefault,now,aclVehicle)); // same epoch still fails closed
 // The real relay changes story epoch, preserving the same live host.
 // The proxy injects the old command after seeing the newer ACL snapshot.
 mission=true;
 assert(until(both,[&](auto t){auto h=host.story(t);auto a=host.host_permissions(t);return h.id==identity&&h.active&&h.epoch!=epoch&&a.supported==aclAll&&a.epoch==h.epoch&&a.suspended;}));
 now=Clock::now();
 assert(host.acl_write_status(now)==ACLWriteStatus::Idle&&"obsolete unconfirmed ACL write locked editor after fresh newer epoch");
 assert(host.host_permissions(now).default_rights==0&&guest.trainer_rights(now)==0);
 // A valid edit in the new story epoch is configurable but not effective
 // until the mission ends; no previous grant or lost command is promoted.
 assert(until(both,[&](auto t){return host.send_acl(ACLCommand::SetDefault,t,aclVehicle);}));
 assert(until(both,[&](auto t){return host.acl_write_status(t)==ACLWriteStatus::Confirmed&&host.host_permissions(t).default_rights==aclVehicle&&guest.host_permissions(t).default_rights==aclVehicle;}));
 assert(host.trainer_rights(Clock::now())==0&&guest.trainer_rights(Clock::now())==0);
 mission=false;
 assert(until(both,[&](auto t){return host.identity()==identity&&host.story(t).id==identity&&!host.story(t).active&&guest.trainer_rights(t)==aclVehicle;}));
 assert(!guest.send_acl(ACLCommand::SetDefault,Clock::now(),aclAll));
 assert(until(both,[&](auto t){return host.send_acl(ACLCommand::SetDefault,t,0);}));
 assert(until(both,[&](auto t){return host.acl_write_status(t)==ACLWriteStatus::Confirmed&&guest.trainer_rights(t)==0;}));
 std::cout<<"ACL same-epoch timeout stays closed; verified next epoch retires lost edit, rejects its replay and restores grant/revoke\n";
}
