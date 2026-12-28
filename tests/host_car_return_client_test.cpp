// SPDX-License-Identifier: GPL-3.0-only
// Actual Client API with a disposable loopback-only fake relay. No GTA/real LAN.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdio>
#include <thread>
using namespace llmp_native;using namespace std::chrono_literals;
#ifdef _WIN32
using AddrLen=int;
#else
using AddrLen=socklen_t;
#endif
struct FakeRelay{
 Socket fd=invalid;sockaddr_in peer{};unsigned port=0;uint64_t own=0,host=0x100000000ull,inc=33;uint32_t epoch=1,nonce=0,snapshot=0,cut=9;uint8_t flags=1;bool reply_caps=true,send_cut=true,reply_inc=true;unsigned aged_polls=0,vitality_polls=0,ack_count=0,v3rq=0,legacyrq=0;uint32_t ambient_ack_snapshot=0,ambient_ack_commit=0;uint16_t ambient_ack_applied=0xffff;uint8_t deferred_state=0;uint32_t deferred_return_cut=0,claim=7;uint64_t old_id=0x100000001ull,new_id=0x100000002ull;uint32_t model=model_hash("futo");
 FakeRelay(){
#ifdef _WIN32
 WSADATA w{};assert(WSAStartup(MAKEWORD(2,2),&w)==0);
#endif
 fd=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);assert(fd!=invalid&&nonblocking(fd));sockaddr_in a{};a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);assert(::bind(fd,reinterpret_cast<sockaddr*>(&a),sizeof a)==0);AddrLen len=sizeof a;assert(getsockname(fd,reinterpret_cast<sockaddr*>(&a),&len)==0);port=ntohs(a.sin_port);assert(port>1024&&port!=27890&&port!=27891);}
 ~FakeRelay(){close_socket(fd);
#ifdef _WIN32
 WSACleanup();
#endif
 }
 template<class B>void emit(const B& b){assert(sendto(fd,reinterpret_cast<const char*>(b.data()),int(b.size()),0,reinterpret_cast<sockaddr*>(&peer),sizeof peer)==int(b.size()));}
 void story(){std::array<uint8_t,24>b{};std::memcpy(b.data(),"LLS1DN00",8);put64(b.data()+8,host);host_world_put32(b.data()+16,epoch);emit(b);}
 void cap(uint32_t n,uint8_t f){std::array<uint8_t,48>b{};std::memcpy(b.data(),"LLV3CAP0",8);put64(b.data()+8,own);put64(b.data()+16,inc);put64(b.data()+24,host);host_world_put32(b.data()+32,epoch);host_world_put32(b.data()+36,n);b[40]=f;emit(b);}
 void state(uint8_t st,bool v3=true){std::array<uint8_t,64>b{};std::memcpy(b.data(),v3?"LLV3ST00":"LLV1ST00",8);put64(b.data()+8,own);put64(b.data()+16,inc);put64(b.data()+24,host);put64(b.data()+32,own);host_world_put32(b.data()+40,epoch);host_world_put32(b.data()+44,claim);put64(b.data()+48,old_id);b[56]=st;emit(b);}
 void ret(uint32_t c,uint16_t age=10,uint8_t state=7,uint64_t id=0){std::array<uint8_t,80>b{};std::memcpy(b.data(),"LLV3RET0",8);put64(b.data()+8,own);put64(b.data()+16,inc);put64(b.data()+24,host);put64(b.data()+32,own);put64(b.data()+40,old_id);put64(b.data()+48,id?id:new_id);host_world_put32(b.data()+56,epoch);host_world_put32(b.data()+60,claim);host_world_put32(b.data()+64,c);host_world_put32(b.data()+68,model);host_world_put32(b.data()+72,123);put16(b.data()+76,age);b[78]=state;emit(b);}
 void cut_snapshot(){WorldEntity e{};e.id=new_id;e.owner=host;e.kind=WorldVehicle;e.model=model;e.op=WorldSpawn;e.x=10;e.y=20;e.z=5;assert(valid_world(e));++snapshot;std::array<uint8_t,world_header_size+world_record_size>b{};std::memcpy(b.data(),"LLW1SNAP",8);put64(b.data()+8,own);host_world_put32(b.data()+16,snapshot);put16(b.data()+20,1);put16(b.data()+24,1);encode_world_record(b.data()+world_header_size,e);emit(b);
 std::array<uint8_t,host_world_binding_size+8>bind{};std::memcpy(bind.data(),"LLW2SN00",8);put64(bind.data()+8,own);put64(bind.data()+16,inc);put64(bind.data()+24,host);host_world_put32(bind.data()+32,epoch);host_world_put32(bind.data()+36,snapshot);host_world_put32(bind.data()+40,cut);put16(bind.data()+44,1);put64(bind.data()+48,new_id);emit(bind);}
 void world(uint32_t request,bool aged){std::vector<uint8_t>b(aged?54:52);std::memcpy(b.data(),aged?"LLW2DN02":"LLW2DN00",8);put64(b.data()+8,own);put64(b.data()+16,inc);put64(b.data()+24,host);host_world_put32(b.data()+32,epoch);host_world_put32(b.data()+36,request);host_world_put32(b.data()+40,cut);put16(b.data()+44,host_world_all);put16(b.data()+48,1);b[50]=b[51]=1;if(aged)put16(b.data()+52,5);emit(b);if(aged&&send_cut)cut_snapshot();}
 void drain(){std::this_thread::sleep_for(1ms);for(int i=0;i<256;++i){std::array<uint8_t,1200>b{};AddrLen len=sizeof peer;auto n=recvfrom(fd,reinterpret_cast<char*>(b.data()),int(b.size()),0,reinterpret_cast<sockaddr*>(&peer),&len);if(n<0)break;assert(ntohl(peer.sin_addr.s_addr)==INADDR_LOOPBACK);const auto is=[&](const char* m){return !std::memcmp(b.data(),m,8);};
 if(is("LLN3UP00")||is("LLN3UP01")){own=get64(b.data()+8);std::vector<uint8_t>p(b.begin(),b.begin()+n);std::memcpy(p.data(),is("LLN3UP01")?"LLN3DN01":"LLN3DN00",8);emit(p);story();}
 else if(is("LLS1UP01")){std::array<uint8_t,32>r{};std::memcpy(r.data(),"LLR1DN00",8);put64(r.data()+8,own);host_world_put32(r.data()+16,host_world_u32(b.data()+17));put64(r.data()+20,inc);if(reply_inc)emit(r);}
 else if(is("LLV2QRY0")){std::array<uint8_t,24>r{};std::memcpy(r.data(),"LLV2CAP0",8);put64(r.data()+8,own);put64(r.data()+16,inc);emit(r);}
 else if(is("LLV3QRY0")){nonce=host_world_u32(b.data()+24);assert(b[28]==1);if(reply_caps){cap(nonce+1,3);cap(nonce,flags);}}
 else if(is("LLW2QRY0"))world(host_world_u32(b.data()+24),false);else if(is("LLW2QRY1"))++vitality_polls;else if(is("LLW2QRY2")){++aged_polls;world(host_world_u32(b.data()+24),true);}
 else if(is("LLW2AK00")){ambient_ack_snapshot=host_world_u32(b.data()+40);ambient_ack_commit=host_world_u32(b.data()+44);ambient_ack_applied=get16(b.data()+48);}
 else if(is("LLV3RQ00"))++v3rq;else if(is("LLV1RQ00"))++legacyrq;else if(is("LLV3ACK0")){assert(n==72&&get64(b.data()+8)==own&&get64(b.data()+32)==old_id&&get64(b.data()+40)==new_id&&b[68]==host_car_applied);++ack_count;}
 }
  // Deterministic one-receive-round delivery delay: drain runs after Client::tick.
  // This models a datagram arriving just after the client's recv loop returns.
  if(deferred_return_cut){const auto deferred=deferred_return_cut;deferred_return_cut=0;ret(deferred);}
  if(deferred_state){const auto deferred=deferred_state;deferred_state=0;state(deferred);}
 }
};
int main(){assert(host_car_return_opted_in()&&!host_ped_vitality_enabled());FakeRelay relay;Client c;auto now=Clock::now();auto step=[&](int count=1){for(int i=0;i<count;++i){now+=50ms;c.tick({},now,"127.0.0.1",relay.port);c.send_story_sample(false,now);relay.drain();}};
 step(35);assert(!c.host_car_return_capable(now)&&relay.nonce&&relay.aged_polls==0&&!c.send_host_car(relay.old_id,relay.claim,host_car_ask,now,true));relay.flags=3;step(25);assert(c.host_car_return_capable(now)&&relay.aged_polls>0&&relay.vitality_polls==0&&!c.host_ped_health(relay.new_id,relay.model,now));
 assert(c.send_host_car(relay.old_id,relay.claim,host_car_ask,now,true));assert(!c.send_host_car(relay.old_id,relay.claim,host_car_ask,now,false));relay.drain();assert(relay.v3rq==1&&relay.legacyrq==0);relay.state(host_car_returning);relay.ret(relay.cut);std::optional<HostCarReturnBinding> b;for(int i=0;i<6;++i){step();b=c.host_car_return_binding(relay.old_id,relay.claim,now);if(b&&c.host_car_return_record(*b,now))break;}assert(b&&c.host_car_return_record(*b,now));
 // A conflicting partial newer round blocks the old return cut even when
 // a later complete raw LLW1 round has identical bytes. Only a matching
 // current-scope relay binding for a complete newer round clears it.
 relay.send_cut=false;
 auto snap=[&](uint32_t seq,uint16_t chunk,uint16_t chunks,float x){WorldEntity e{};e.id=relay.new_id;e.owner=relay.host;e.kind=WorldVehicle;e.model=relay.model;e.op=WorldSpawn;e.x=x;e.y=20;e.z=5;std::array<uint8_t,world_header_size+world_record_size> p{};std::memcpy(p.data(),"LLW1SNAP",8);put64(p.data()+8,relay.own);host_world_put32(p.data()+16,seq);put16(p.data()+20,1);put16(p.data()+22,chunk);put16(p.data()+24,chunks);encode_world_record(p.data()+world_header_size,e);relay.emit(p);};
 auto binding=[&](uint32_t seq,uint32_t epoch,uint32_t commit){std::array<uint8_t,host_world_binding_size+8> p{};std::memcpy(p.data(),"LLW2SN00",8);put64(p.data()+8,relay.own);put64(p.data()+16,relay.inc);put64(p.data()+24,relay.host);host_world_put32(p.data()+32,epoch);host_world_put32(p.data()+36,seq);host_world_put32(p.data()+40,commit);put16(p.data()+44,1);put64(p.data()+48,relay.new_id);relay.emit(p);};
 const auto prior_snapshot=relay.snapshot;
 snap(++relay.snapshot,0,2,99.f);step();assert(!c.host_car_return_record(*b,now));
 snap(++relay.snapshot,0,1,10.f);step();
 binding(relay.snapshot,relay.epoch+1,relay.cut);step(); // wrong epoch is not proof
 binding(prior_snapshot,relay.epoch,relay.cut);step(); // reissued old binding not proof
 assert(c.world_entity(relay.new_id));assert(c.send_host_world_receipt({*c.world_entity(relay.new_id)},now));relay.drain();
 std::printf("conflict then raw + wrong/stale binding: old_cut=%u old_snapshot=%u latest_raw=%u return_record=%d current=%zu receipt_applied=%u\n",relay.cut,prior_snapshot,relay.snapshot,bool(c.host_car_return_record(*b,now)),c.host_vehicle_visual_source(now).current.size(),relay.ambient_ack_applied);fflush(stdout);
 assert(relay.ambient_ack_commit==relay.cut&&relay.ambient_ack_snapshot==prior_snapshot&&relay.ambient_ack_applied==0);
 assert(!c.host_car_return_record(*b,now)&&c.host_vehicle_visual_source(now).current.empty());
 ++relay.cut;binding(relay.snapshot,relay.epoch,relay.cut);relay.ret(relay.cut);
 for(int i=0;i<8;++i){step();b=c.host_car_return_binding(relay.old_id,relay.claim,now);if(b&&b->cut==relay.cut&&c.host_car_return_record(*b,now))break;}
 assert(b&&b->cut==relay.cut&&c.host_car_return_record(*b,now)&&c.host_vehicle_visual_source(now).current.size()==1);
 relay.send_cut=true;std::puts("Only matching current-scope bound complete snapshot restores ambient authority PASS");
 relay.state(host_car_granted);relay.ret(relay.cut,0,host_car_bound,relay.new_id+1);step();assert(c.host_car_answer(relay.old_id,relay.claim,now,true)==host_car_returning);auto same=c.host_car_return_binding(relay.old_id,relay.claim,now);assert(same&&same->new_id==b->new_id&&same->seen==b->seen);
 // Binding advances before relay proof: never substitute the older received cut.
 const auto old_cut=relay.cut,future_cut=old_cut+1;
 relay.deferred_return_cut=future_cut;
 std::optional<HostCarReturnBinding> ahead;
 for(int i=0;i<4;++i){
  step();const auto delivered=c.host_car_return_binding(relay.old_id,relay.claim,now);
  assert(relay.cut==old_cut); // never advance sender's authoritative cut to make the proof pass
  if(delivered&&delivered->cut==future_cut){
   assert(c.host_world_status(now).committed==old_cut);
   assert(!c.host_car_return_record(*delivered,now));ahead=delivered;break;
  }
  assert(!delivered||delivered->cut==old_cut); // not an unrelated or skipped revision
 }
 assert(ahead&&ahead->cut==future_cut&&!c.host_car_return_record(*ahead,now));
 ++relay.cut;relay.state(host_car_bound);
 b.reset();for(int i=0;i<7;++i){step();b=c.host_car_return_binding(relay.old_id,relay.claim,now);if(b&&b->cut==relay.cut&&c.host_car_return_record(*b,now))break;}
 assert(b&&b->cut==relay.cut&&c.host_world_status(now).committed==relay.cut&&c.host_car_return_record(*b,now));
 assert(c.acknowledge_host_car_return(*b,true,now));relay.drain();assert(relay.ack_count==1&&!c.host_car_return_binding(relay.old_id,relay.claim,now));relay.ret(relay.cut);step(5);assert(relay.ack_count>=2&&!c.host_car_return_binding(relay.old_id,relay.claim,now));
 // A terminal state may arrive just after the receive loop. Do not equate
 // sending with acceptance, and only inject the old TAKEN after actually
 // observing Failed at the real Client API. This tests terminal monotonicity.
 relay.deferred_state=host_car_failed;
 for(int i=0;i<4;++i){step();assert(!c.host_car_return_binding(relay.old_id,relay.claim,now));if(c.host_car_answer(relay.old_id,relay.claim,now,true)==host_car_failed)break;}
 assert(c.host_car_answer(relay.old_id,relay.claim,now,true)==host_car_failed);
 relay.deferred_state=host_car_taken;relay.deferred_return_cut=relay.cut;
 for(int i=0;i<3;++i){step();assert(c.host_car_answer(relay.old_id,relay.claim,now,true)==host_car_failed&&!c.host_car_return_binding(relay.old_id,relay.claim,now));}
 // The relay cannot distinguish a replayed QRY0 from the former host epoch
 // since the query carries no epoch. Preserve the client nonce watermark;
 // reject former nonce even if a stale CAP is labelled with the new scope.
 const auto prior_nonce=relay.nonce;relay.reply_caps=false;++relay.epoch;step(5);
 assert(c.story(now).epoch==relay.epoch&&int32_t(relay.nonce-prior_nonce)>0&&!c.host_car_return_capable(now));
 relay.cap(prior_nonce,3);for(int i=0;i<2;++i){step();assert(!c.host_car_return_capable(now));}
 const auto current_nonce=relay.nonce;relay.cap(current_nonce,3);
 for(int i=0;i<4&&!c.host_car_return_capable(now);++i)step();
 assert(relay.nonce==current_nonce&&c.host_car_return_capable(now));
 assert(!c.host_car_return_binding(relay.old_id,relay.claim,now));
 c.disconnect();assert(!c.host_car_return_capable(now)&&!c.host_car_return_binding(relay.old_id,relay.claim,now));
 // Unknown scope at early join: raw traffic can precede incarnation proof.
 // Do not clear the conflict with an equal-sequence binding in a newly
 // recognized scope, but permit a strictly newer complete matching cut.
 {FakeRelay r;Client guest;r.reply_inc=false;r.send_cut=false;r.flags=3;
  auto t=Clock::now();auto frame=[&](int count=1){for(int i=0;i<count;++i){t+=50ms;guest.tick({},t,"127.0.0.1",r.port);guest.send_story_sample(false,t);r.drain();}};
  auto raw=[&](uint32_t seq,uint16_t chunk,uint16_t chunks,bool record,float x){WorldEntity e{};e.id=r.new_id;e.owner=r.host;e.kind=WorldVehicle;e.model=r.model;e.op=WorldSpawn;e.x=x;e.y=20;e.z=5;std::vector<uint8_t> p(world_header_size+(record?world_record_size:0));std::memcpy(p.data(),"LLW1SNAP",8);put64(p.data()+8,r.own);host_world_put32(p.data()+16,seq);put16(p.data()+20,record?1:0);put16(p.data()+22,chunk);put16(p.data()+24,chunks);if(record)encode_world_record(p.data()+world_header_size,e);r.emit(p);};
  auto bindraw=[&](uint32_t seq){std::array<uint8_t,host_world_binding_size+8> p{};std::memcpy(p.data(),"LLW2SN00",8);put64(p.data()+8,r.own);put64(p.data()+16,r.inc);put64(p.data()+24,r.host);host_world_put32(p.data()+32,r.epoch);host_world_put32(p.data()+36,seq);host_world_put32(p.data()+40,r.cut);put16(p.data()+44,1);put64(p.data()+48,r.new_id);r.emit(p);};
  frame(10);assert(guest.connected(t)&&guest.story(t).id==r.host&&!guest.host_world_status(t).incarnation);
  raw(++r.snapshot,0,1,true,10.f);frame();assert(guest.world_entity(r.new_id));
  raw(++r.snapshot,0,2,true,99.f);frame();raw(r.snapshot,1,2,false,0);frame();assert(guest.world_entity(r.new_id)->x==99.f);
  r.reply_inc=true;for(int j=0;j<90&&!guest.host_world_status(t).age_verified;++j)frame();assert(guest.host_world_status(t).age_verified);
  bindraw(r.snapshot);frame();assert(guest.host_vehicle_visual_source(t).current.empty());
  raw(++r.snapshot,0,1,true,99.f);frame();bindraw(r.snapshot);frame();assert(guest.host_vehicle_visual_source(t).current.size()==1);
  guest.disconnect();std::puts("Unknown early scope: equal-sequence bound cut rejected; strictly newer bound cut restores authority PASS");}
 std::puts("Actual Client loopback: old host, exact caps, aged-only poll, current cut, mode lock, terminal, ACK loss/retry and reset PASS");}
