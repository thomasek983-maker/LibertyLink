// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){
 if(argc!=2)return 2;
 // A receipt cannot establish or change the boot identity without a matching
 // sent request, recipient, increasing serial and exact reserved bytes.
 using ReceiptStatus=RelayIncarnation::Status;RelayIncarnation tracker;const auto receipt_now=Clock::now();
 RelayIncarnationReceipt receipt{41,0xffffffffu,123};
 assert(tracker.observe(receipt,41,receipt_now)==ReceiptStatus::Ignored);
 tracker.sent(receipt.sequence,receipt_now);
 assert(tracker.observe(receipt,42,receipt_now)==ReceiptStatus::Ignored);
 std::array<uint8_t,relay_incarnation_size> wire{};std::memcpy(wire.data(),"LLR1DN00",8);
 put64(wire.data()+8,receipt.recipient);module_put32(wire.data()+16,receipt.sequence);put64(wire.data()+20,receipt.incarnation);
 RelayIncarnationReceipt decoded{};assert(parse_relay_incarnation(wire.data(),wire.size(),decoded));
 assert(decoded.recipient==41&&decoded.sequence==0xffffffffu&&decoded.incarnation==123);
 wire[31]=1;assert(!parse_relay_incarnation(wire.data(),wire.size(),decoded));wire[31]=0;
 assert(!parse_relay_incarnation(wire.data(),wire.size()-1,decoded));
 put64(wire.data()+20,0);assert(!parse_relay_incarnation(wire.data(),wire.size(),decoded));
 assert(tracker.observe(receipt,41,receipt_now)==ReceiptStatus::Current);
 auto replay=receipt;replay.incarnation=456;assert(tracker.observe(replay,41,receipt_now)==ReceiptStatus::Ignored);
 tracker.sent(0,receipt_now);assert(tracker.observe(replay,41,receipt_now)==ReceiptStatus::Ignored);
 receipt.sequence=0;assert(tracker.observe(receipt,41,receipt_now)==ReceiptStatus::Current);
 tracker.sent(1,receipt_now);receipt.sequence=1;receipt.incarnation=456;
 assert(tracker.observe(receipt,41,receipt_now)==ReceiptStatus::Changed);
 // Delayed but fresh, previously sent requests may establish a receipt even
 // after a newer request went out. Older accepted or expired ones never can.
 RelayIncarnation delayed;delayed.sent(11,receipt_now);delayed.sent(12,receipt_now+std::chrono::milliseconds(100));
 receipt.sequence=11;receipt.incarnation=123;
 assert(delayed.observe(receipt,41,receipt_now+std::chrono::milliseconds(150))==ReceiptStatus::Current);
 receipt.sequence=12;receipt.incarnation=456;
 assert(delayed.observe(receipt,41,receipt_now+std::chrono::seconds(3))==ReceiptStatus::Ignored);
 assert(delayed.observe(receipt,41,receipt_now+std::chrono::milliseconds(200))==ReceiptStatus::Changed);
 unsigned port=unsigned(std::strtoul(argv[1],nullptr,10));
 Client host,guest;Pose p{},q{15,0,0,0};bool active=false;
 auto ready=[&](Client& c,auto t){return c.connected(t)&&c.host_permissions(t).supported==aclAll;};
 auto host_tick=[&](auto t){host.tick(p,t,"127.0.0.1",port);host.send_story_sample(active,t);};
 auto pump=[&](bool guest_poll=true){auto t=Clock::now();host_tick(t);guest.tick(q,t,"127.0.0.1",port);if(guest_poll)guest.send_story_sample(false,t);std::this_thread::sleep_for(std::chrono::milliseconds(25));};
 auto until=[&](auto tick,auto predicate,std::chrono::seconds timeout=std::chrono::seconds(7)){auto end=Clock::now()+timeout;while(Clock::now()<end){tick();if(predicate(Clock::now()))return true;}return false;};
 assert(until([&]{host_tick(Clock::now());std::this_thread::sleep_for(std::chrono::milliseconds(25));},[&](auto t){return ready(host,t)&&host.story(t).id==host.identity();}));
 assert(until([&]{pump();},[&](auto t){return ready(guest,t)&&guest.story(t).id==host.identity();}));
 auto grant=[&](uint16_t mask){assert(until([&]{pump();},[&](auto t){return host.send_acl(ACLCommand::SetDefault,t,mask);}));
  assert(until([&]{pump();},[&](auto t){return host.trainer_rights(t)==mask&&guest.trainer_rights(t)==mask&&host.acl_write_status(t)==ACLWriteStatus::Confirmed;}));};
 auto restart=[&](){
  const uint64_t old_host=host.identity(),old_guest=guest.identity();
  const auto old_epoch=host.story(Clock::now()).epoch;assert(old_host&&old_guest);
  // The external driver restarts the real Go UDP process on the exact same
  // port, well before the usual three-second pose acknowledgement timeout.
  const auto edge=Clock::now();std::cout<<"RESTART "<<old_epoch<<std::endl;
  std::string go;assert(std::getline(std::cin,go)&&go=="READY");
  assert(Clock::now()-edge<std::chrono::milliseconds(1500));
  assert(host.connected(Clock::now())&&guest.connected(Clock::now()));
  auto tick=[&]{
   // Both fixture sockets are loopback. Once the guest has detected the new
   // incarnation, defer its story poll until the host has reclaimed authority
   // (a real remote LAN guest cannot be elected from a different source IP).
   pump(guest.identity()==old_guest||(host.identity()&&host.story(Clock::now()).id==host.identity()));
   auto now=Clock::now();if(host.identity()!=old_host)assert(host.trainer_rights(now)==0);
   if(guest.identity()!=old_guest)assert(guest.trainer_rights(now)==0);
  };
  assert(until(tick,[&](auto){return host.identity()!=old_host&&guest.identity()!=old_guest;},std::chrono::seconds(2)));
  assert(until(tick,[&](auto t){return ready(host,t)&&ready(guest,t)&&host.story(t).id==host.identity()&&guest.story(t).id==host.identity()&&host.host_permissions(t).default_rights==0&&guest.host_permissions(t).default_rights==0;}));
  assert(host.identity()!=old_host&&guest.identity()!=old_guest);
 };
 // First restart reuses precisely the same story epoch number. ACL revisions
 // nevertheless reset and the old permission mask must not remain authoritative.
 assert(host.story(Clock::now()).epoch==1);grant(aclHeal);restart();
 // Second restart rolls a higher active/inactive mission epoch back to a new
 // relay's initial epoch. It must recover without manually leaving the session.
 active=true;assert(until([&]{pump();},[&](auto t){return host.story(t).active&&guest.story(t).active;}));
 active=false;assert(until([&]{pump();},[&](auto t){return !host.story(t).active&&!guest.story(t).active&&ready(host,t)&&ready(guest,t);}));
 assert(host.story(Clock::now()).epoch>=3);grant(aclVehicle);restart();
 grant(aclUnarmed);grant(0);
 std::cout<<"PASS fast relay restart, default deny, host authority, post-restart grant and revoke"<<std::endl;
}
