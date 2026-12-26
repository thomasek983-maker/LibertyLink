// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <iostream>
using namespace llmp_native;
using namespace std::chrono;
int main(){
 const auto now=Clock::now();
 WorldChunkWindow chunks;assert(chunks.accept(9,0,2)&&!parked_appearance_batch_complete(chunks,true));
 assert(chunks.accept(9,1,2)&&parked_appearance_batch_complete(chunks,true)&&!parked_appearance_batch_complete(chunks,false));
 assert(chunks.accept(10,0,2)&&!parked_appearance_batch_complete(chunks,true));
 WorldEntity e{};e.id=100;e.owner=1;e.kind=WorldVehicle;e.op=WorldSpawn;e.model=car_hash(1);e.x=10;e.y=20;e.z=3;e.heading=4;e.seen=now;
 const auto legacy=e;assert(valid_world(e));
 assert(add_parked_appearance(e,{7,133,12.34f})&&valid_world(e));
 auto aged=e;prepare_parked_appearance_upload(aged,true,now+milliseconds(101));ParkedAppearance v{};unsigned age=0;
 assert(decode_parked_appearance(aged,false,v,age)&&age==104&&v.primary==7&&v.secondary==133&&v.dirt_tenths==123);
 auto old=aged;accept_parked_appearance_snapshot(old,false);assert(old.state==0&&old.x==legacy.x&&old.model==legacy.model);
 old=aged;old.state=world_parked_appearance_relay;accept_parked_appearance_snapshot(old,false);assert(old.state==0); // forged stamp from old relay
 old=aged;accept_parked_appearance_snapshot(old,true);assert(old.state==0); // source tag is not a relay stamp
 old=e;prepare_parked_appearance_upload(old,false,now);assert(old.state==0);
 old=e;prepare_parked_appearance_upload(old,true,now+milliseconds(601));assert(old.state==0);
 e.state=world_parked_appearance_relay;e.target|=150u<<8;assert(fresh_parked_appearance(e,true,now,v));assert(!fresh_parked_appearance(e,true,now+milliseconds(1),v));
 e.target=world_parked_dirt_tag|123;auto invalid=e;invalid.target|=151u<<8;accept_parked_appearance_snapshot(invalid,true);assert(invalid.state==0);
 invalid=e;invalid.animation^=0x10000u;accept_parked_appearance_snapshot(invalid,true);assert(invalid.state==0);
 auto moving=e;moving.flags=world_host_moving_vehicle;assert(!valid_world(moving)&&!fresh_parked_appearance(moving,true,now,v));
 std::array<uint8_t,world_record_size> wire{};encode_world_record(wire.data(),e);WorldEntity decoded{};assert(decode_world_record(wire.data(),decoded)&&decoded.animation==e.animation&&decoded.target==e.target);
 AmbientVehicleWitness w;Pose pose{10,20,3,4};w.allocated(pose);assert(w.matches(pose));
 ParkedAppearanceRead actual{1,2,0.f};int paints=0,dirts=0;bool owned=true,fail=false;
 auto apply=[&](WorldEntity sample,bool capability,auto at){
  return w.apply(sample,capability,at,[&]{return owned;},[&]{return actual;},[&](uint32_t p,uint32_t s){++paints;if(!fail){actual.primary=p;actual.secondary=s;}},[&](float d){++dirts;if(!fail)actual.dirt=d;});
 };
 assert(apply(e,false,now)==ParkedAppearanceEffect::Unavailable&&!paints&&!dirts);
 owned=false;assert(apply(e,true,now)==ParkedAppearanceEffect::Unavailable&&!paints);owned=true;
 assert(apply(e,true,now)==ParkedAppearanceEffect::Confirmed&&paints==1&&dirts==1);
 assert(apply(e,true,now+milliseconds(10))==ParkedAppearanceEffect::Skipped&&paints==1&&dirts==1);
 e.animation=world_parked_paint_tag|9<<8|10;e.seen=now+milliseconds(600);fail=true;
 assert(apply(e,true,e.seen)==ParkedAppearanceEffect::Unconfirmed&&paints==2&&dirts==1);
 assert(apply(e,true,e.seen)==ParkedAppearanceEffect::Skipped&&paints==2);
 auto displaced=pose;displaced.x+=10;assert(!w.observe_move(pose,displaced)&&!w.matches(pose));
 assert(apply(e,true,e.seen+milliseconds(1))==ParkedAppearanceEffect::Unavailable);
 std::cout<<"parked optional appearance wire/freshness and one-shot verified visual effect PASS\n";
}
