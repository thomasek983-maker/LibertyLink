// SPDX-License-Identifier: GPL-3.0-only
// Feed real Client::tick over one disposable loopback UDP socket. The fake
// relay deliberately loses/reorders fragments; no game engine/native calls.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdio>
using namespace llmp_native;
using namespace std::chrono_literals;
int main(){
 const int relay=socket(AF_INET,SOCK_DGRAM,0);assert(relay>=0);
 sockaddr_in a{};a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
 assert(bind(relay,reinterpret_cast<sockaddr*>(&a),sizeof(a))==0);
 socklen_t len=sizeof(a);assert(getsockname(relay,reinterpret_cast<sockaddr*>(&a),&len)==0);
 const unsigned port=ntohs(a.sin_port);assert(port!=27890&&port!=27891);
 timeval timeout{1,0};assert(setsockopt(relay,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout))==0);
 Client guest;Pose pose{100,100,5,0};auto now=Clock::now();
 auto frame=[&](auto advance=20ms){now+=advance;guest.tick(pose,now,"127.0.0.1",port);};
 frame(0ms);
 sockaddr_in endpoint{};len=sizeof(endpoint);Packet initial{};
 assert(recvfrom(relay,initial.data(),initial.size(),0,reinterpret_cast<sockaddr*>(&endpoint),&len)==ssize_t(initial.size()));
 assert(!std::memcmp(initial.data(),"LLN3UP00",8));const auto own=guest.identity();assert(own);
 auto send=[&](const auto& b){assert(sendto(relay,b.data(),b.size(),0,reinterpret_cast<sockaddr*>(&endpoint),sizeof(endpoint))==ssize_t(b.size()));};
 std::memcpy(initial.data(),"LLN3DN00",8);send(initial);frame(10ms);assert(guest.connected(now));
 const uint64_t host=own==7?8:7,car_id=10001,ped_id=10002,other_id=10003;
 auto state=[&](uint32_t epoch){std::array<uint8_t,24>b{};std::memcpy(b.data(),"LLS1DN00",8);put64(b.data()+8,host);host_world_put32(b.data()+16,epoch);send(b);frame(1ms);assert(guest.story(now).epoch==epoch);};
 state(1);
 WorldEntity car{};car.id=car_id;car.owner=host;car.kind=WorldVehicle;car.op=WorldSpawn;car.model=model_hash("futo");car.x=110;car.y=100;car.z=5;
 WorldEntity ped=car;ped.id=ped_id;ped.kind=WorldPed;ped.flags=world_host_visual_ped;ped.model=0x22222222u;ped.x=111;
 WorldEntity body=ped;body.id=body.owner=host;body.kind=WorldPlayer;body.flags=0;body.health=100;
 auto snap=[&](uint32_t seq,uint16_t chunk,uint16_t chunks,std::initializer_list<WorldEntity> records){
  std::vector<uint8_t> b(world_header_size+records.size()*world_record_size);std::memcpy(b.data(),"LLW1SNAP",8);put64(b.data()+8,own);host_world_put32(b.data()+16,seq);put16(b.data()+20,uint16_t(records.size()));put16(b.data()+22,chunk);put16(b.data()+24,chunks);put16(b.data()+26,world_parked_appearance_cap);
  size_t i=0;for(auto& r:records)encode_world_record(b.data()+world_header_size+(i++)*world_record_size,r);send(b);frame(20ms);
 };
 // Reordered initial pieces: no ambient addition until the full batch,
 // while body records still arrive immediately.
 snap(1,1,2,{ped,body});assert(guest.world_entity(host));assert(!guest.world_entity(ped_id));assert(!guest.world_entity(car_id));
 snap(1,0,2,{car});assert(guest.world_entity(car_id)->x==110);assert(guest.world_entity(ped_id)->x==111);
 const auto old_ped_seen=guest.world_entity(ped_id)->seen,old_car_seen=guest.world_entity(car_id)->seen;
 assert(old_ped_seen<old_car_seen); // staged receive stamps were preserved
 // Partial new batch cannot move a car or delete a ped. The player body
 // remains independent, and retransmission does not renew either old stamp.
 car.x=130;ped.op=WorldDespawn;body.x=122;
 snap(2,0,2,{car,ped,body});assert(guest.world_entity(car_id)->x==110);assert(guest.world_entity(ped_id)->op==WorldSpawn);assert(guest.world_entity(host)->x==122);
 snap(2,0,2,{car,ped,body});assert(guest.world_entity(car_id)->seen==old_car_seen);assert(guest.world_entity(ped_id)->seen==old_ped_seen);
 // New sequence supersedes the incomplete one; old final fragment ignored.
 auto extra=car;extra.id=other_id;extra.x=150;
 snap(3,1,2,{extra});snap(2,1,2,{extra});assert(!guest.world_entity(other_id));assert(guest.world_entity(car_id)->x==110);
 snap(3,0,2,{car,ped});assert(guest.world_entity(car_id)->x==130);assert(guest.world_entity(ped_id)->op==WorldDespawn);assert(guest.world_entity(other_id)->x==150);
 // An entire contradictory cut with duplicate IDs must not leak ambient pose.
 const auto fresh_car_seen=guest.world_entity(car_id)->seen;car.x=170;auto contradiction=car;contradiction.x=180;
 snap(4,0,2,{car});snap(4,1,2,{contradiction});assert(guest.world_entity(car_id)->x==130);assert(guest.world_entity(car_id)->seen==fresh_car_seen);
 // Split across a host epoch transition: old batch cannot acquire new scope.
 snap(5,0,2,{car});state(2);snap(5,1,2,{extra});assert(guest.world_entity(car_id)->x==130);
 // Overlong assembly cannot renew old replica age with a final late piece.
 snap(6,0,2,{car});frame(700ms);snap(6,1,2,{extra});assert(guest.world_entity(car_id)->x==130);assert(guest.world_entity(car_id)->seen==fresh_car_seen);
 // A genuinely complete new batch recovers; a retired ID is never revived.
 ped.op=WorldSpawn;ped.x=222;snap(7,0,1,{car,ped,extra});assert(guest.world_entity(car_id)->x==170);assert(guest.world_entity(ped_id)->op==WorldDespawn);
 const auto recovered_seen=guest.world_entity(car_id)->seen;
 // Empty complete LLW1 round has no data to refresh. Its binding, not absent
 // raw records, proves any interest/host-cut withdrawal.
 snap(8,0,1,{});assert(guest.world_entity(car_id)->seen==recovered_seen);
 // An existing flagged ambient pedestrian cannot bypass staging by
 // switching to an unflagged legacy record during a fragmented round.
 WorldEntity changing=ped;changing.id=20001;changing.op=WorldSpawn;changing.flags=world_host_visual_ped;changing.x=120;
 snap(9,0,1,{changing});assert(guest.world_entity(changing.id)&&guest.world_entity(changing.id)->flags==world_host_visual_ped);
 changing.flags=0;changing.x=190;snap(10,0,2,{changing});assert(guest.world_entity(changing.id)->flags==world_host_visual_ped&&guest.world_entity(changing.id)->x==120);
 snap(10,1,2,{});assert(guest.world_entity(changing.id)->flags==0&&guest.world_entity(changing.id)->x==190);
 guest.disconnect();assert(!guest.world_entity(car_id));assert(!guest.world_entity(ped_id));close(relay);
 std::puts("Client UDP ambient snapshot atomic: reorder, loss, body independence, duplicate ID, scope/expiry, recovery PASS");
}
