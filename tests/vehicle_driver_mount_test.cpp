// SPDX-License-Identifier: GPL-3.0-only
// Network-independent driver effects and actual Client seat-revocation loopback.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <iostream>
#include <thread>
using namespace llmp_native;
int main(){
 using namespace std::chrono;
 const auto t=Clock::now(); DriverReplicaMount mount;
 assert(mount.action(false,10,20,0,0,false,t)==DriverMountAction::None);
 assert(mount.action(true,10,20,0,30,false,t)==DriverMountAction::None); // occupied
 assert(mount.action(true,10,20,11,0,false,t)==DriverMountAction::None); // unowned car
 assert(mount.action(true,10,20,11,0,true,t)==DriverMountAction::ExitTrackedPassenger);
 assert(mount.action(true,10,20,0,0,false,t+milliseconds(100))==DriverMountAction::None);
 assert(mount.action(true,10,20,0,0,false,t+milliseconds(300))==DriverMountAction::Mount);
 assert(mount.action(true,10,20,0,0,false,t+milliseconds(500))==DriverMountAction::None); // failed warp cadence
 assert(mount.action(true,10,20,0,0,false,t+milliseconds(600))==DriverMountAction::Mount);
 assert(mount.action(true,10,20,10,20,false,t+milliseconds(900))==DriverMountAction::None); // confirmed
 assert(mount.action(true,10,20,10,30,true,t+seconds(1))==DriverMountAction::None); // no eviction even from tracked
 assert(mount.action(true,12,20,0,0,false,t+seconds(1))==DriverMountAction::Mount); // new owned target
 Remote donor{}; donor.id=5; donor.goal={1,2,3,4,2,5,0};donor.seen=t;
 assert(fresh_remote_driver(donor,5,2,t));assert(!fresh_remote_driver(donor,6,2,t));assert(!fresh_remote_driver(donor,5,3,t));
 assert(!fresh_remote_driver(donor,5,2,t+milliseconds(601)));donor.goal.owner=7;assert(!fresh_remote_driver(donor,5,2,t));
 Pose passenger{10,20,3,45,2,5,1},foot=passenger;foot.car=0;foot.owner=0;foot.seat=0;
 assert(passenger_revocation(passenger,foot));assert(!passenger_revocation(foot,passenger));assert(!passenger_revocation(foot,foot));
 Pose forged=foot;forged.x+=1;assert(!passenger_revocation(passenger,forged));
 // Actual connected UDP Client accepting only one-way equal-sequence revocations.
 Socket server=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);assert(server!=invalid);
 struct Close{Socket fd;~Close(){close_socket(fd);}}close{server};
 sockaddr_in address{};address.sin_family=AF_INET;address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);address.sin_port=0;assert(bind(server,reinterpret_cast<sockaddr*>(&address),sizeof(address))==0);
 socklen_t address_size=sizeof(address);assert(getsockname(server,reinterpret_cast<sockaddr*>(&address),&address_size)==0);const auto port=ntohs(address.sin_port);assert(port>1024&&port!=27890&&port!=27891);assert(nonblocking(server));
 Client client;assert(client.open("127.0.0.1",port));const auto own=client.identity();assert(own&&own!=5);sockaddr_in source{};
 auto recv_pose=[&](){Packet incoming{};for(unsigned i=0;i<100;++i){std::array<uint8_t,1200> bytes{};socklen_t nsrc=sizeof(source);const auto n=recvfrom(server,reinterpret_cast<char*>(bytes.data()),bytes.size(),0,reinterpret_cast<sockaddr*>(&source),&nsrc);if(n==static_cast<decltype(n)>(incoming.size())&&!std::memcmp(bytes.data(),"LLN3UP00",8)){std::copy_n(bytes.begin(),incoming.size(),incoming.begin());return incoming;}std::this_thread::sleep_for(milliseconds(2));}assert(false);return incoming;};
 auto send_down=[&](uint64_t who,uint32_t seq,Pose p){auto b=packet(who,seq,p);std::memcpy(b.data(),"LLN3DN00",8);assert(sendto(server,reinterpret_cast<const char*>(b.data()),b.size(),0,reinterpret_cast<sockaddr*>(&source),sizeof(source))==static_cast<ssize_t>(b.size()));};
 auto tick=[&](Clock::time_point now){std::this_thread::sleep_for(milliseconds(3));client.tick(passenger,now,"127.0.0.1",port);};
 client.tick(passenger,t,"127.0.0.1",port);const auto sent=recv_pose();const auto seq=get32(sent,16);assert(id(sent)==own);
 send_down(own,seq,passenger);send_down(9,10,passenger);tick(t+milliseconds(4));assert(client.connected(t+milliseconds(4)));assert(client.acknowledged.seat==1);
 auto peer=[&]()->const Remote&{for(const auto& r:client.peers)if(r.id==9)return r;assert(false);return client.peers[0];};
 const auto original_seen=peer().seen,ack_at=client.acknowledged_at;assert(peer().goal.seat==1);
 send_down(9,10,forged);tick(t+milliseconds(8));assert(peer().goal.seat==1&&peer().seen==original_seen);
 auto wrong_seat=passenger;wrong_seat.seat=2;send_down(9,10,wrong_seat);tick(t+milliseconds(12));assert(peer().goal.seat==1);
 send_down(9,10,foot);send_down(own,seq,foot);tick(t+milliseconds(16));assert(peer().goal.seat==0&&peer().seen==original_seen);
 assert(client.acknowledged.seat==0&&client.acknowledged_at==ack_at&&client.seat_revoked_at==t+milliseconds(16));assert(!client.passenger_denied(passenger,t,t+milliseconds(399)));assert(!client.passenger_denied(passenger,t,t+milliseconds(400))); // legacy seat has no verified vehicle generationassert(!client.passenger_denied(passenger,t+milliseconds(20),t+milliseconds(450)));
 send_down(9,10,passenger);send_down(own,seq,passenger);tick(t+milliseconds(20));assert(peer().goal.seat==0&&client.acknowledged.seat==0&&peer().seen==original_seen);
 send_down(9,11,passenger);tick(t+milliseconds(24));assert(peer().goal.seat==1&&peer().seen==t+milliseconds(24));
 assert(!client.connected(ack_at+seconds(3))); // no same-sequence heartbeat renewal
 std::cout<<"Verified driver retry, stale donor and monotonic seat revocation PASS\n";
}
