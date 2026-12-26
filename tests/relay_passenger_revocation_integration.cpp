// SPDX-License-Identifier: GPL-3.0-only
// Actual prior/new compatible isolated Go LLN3 relay, never a game server.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){
 if(argc!=2)return 2;const auto port=static_cast<unsigned>(std::strtoul(argv[1],nullptr,10));assert(port>=1024&&port<=65535&&port!=27890&&port!=27891);
 Client owner,passenger,observer;Pose driver{10,10,5,0,2},foot{10,10,5,0},witness{12,10,5,0};
 auto until=[&](auto tick,auto check){const auto deadline=Clock::now()+std::chrono::seconds(5);while(Clock::now()<deadline){const auto now=Clock::now();tick(now);if(check(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(25));}return false;};
 auto tick=[&](auto now,Pose a,Pose b,bool send_passenger){owner.tick(a,now,"127.0.0.1",port);if(send_passenger)passenger.tick(b,now,"127.0.0.1",port);observer.tick(witness,now,"127.0.0.1",port);};
 assert(until([&](auto now){tick(now,driver,foot,true);},[&](auto now){return owner.connected(now)&&passenger.connected(now)&&observer.connected(now);}));
 Pose seat=driver;seat.owner=owner.identity();seat.seat=1;
 auto peer=[&]()->Remote{for(const auto& r:observer.peers)if(r.id==passenger.identity())return r;return {};};
 assert(until([&](auto now){tick(now,driver,seat,true);},[&](auto){return peer().goal.seat==1&&peer().goal.owner==owner.identity();}));
 // The passenger then sends absolutely no more LLN3 packets. Drain the last
 // accepted sequence while the same driver remains live.
 auto settle=Clock::now()+std::chrono::milliseconds(200);while(Clock::now()<settle){tick(Clock::now(),driver,foot,false);std::this_thread::sleep_for(std::chrono::milliseconds(25));}
 const auto before=peer();assert(before.id&&before.goal.seat==1);
 // The driver's genuine exit clears the cached passenger record at the relay.
 // Observer's own position heartbeats retrieve that revocation at the same seq.
 assert(until([&](auto now){tick(now,foot,foot,false);},[&](auto){const auto after=peer();return after.id==before.id&&after.goal.seat==0&&after.goal.car==0;}));
 const auto after=peer();assert(after.seq==before.seq&&after.seen==before.seen&&after.goal.x==before.goal.x&&after.goal.h==before.goal.h);
 std::cout<<"Actual Go relay cached passenger revocation applied at same sequence without refreshing pose PASS\n";
}
