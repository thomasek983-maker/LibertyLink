// SPDX-License-Identifier: GPL-3.0-only
// Actual native entry point helper, synthetic input/readbacks only.
#define LLMP_UPSTREAM_MIRROR_BUILD 1
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdio>
using namespace llmp_native;
struct Guest {
 std::vector<WorldEntity> world_entities;
 std::optional<HostWorldCoverage> coverage;
 std::optional<std::vector<uint64_t>> members;
 std::optional<HostIdentityProjection> projection;
 AmbientPedSource p,c;
 std::vector<HostSeat> seats;
 std::optional<HostIdentityTransferReceipt> receipt;
 auto host_world_coverage(Clock::time_point)const{return coverage;}
 auto host_world_members(Clock::time_point)const{return members;}
 auto host_identity_projection(Clock::time_point)const{return projection;}
 auto host_ped_visual_source(Clock::time_point)const{return p;}
 auto host_vehicle_visual_source(Clock::time_point)const{return c;}
 std::optional<HostSeat> host_seat(uint64_t id,uint8_t seat,Clock::time_point)const{for(auto v:seats)if(v.vehicle==id&&v.seat==seat)return v;return {};}
 auto host_identity_transfer(uint64_t,uint64_t,uint32_t,Clock::time_point)const{return receipt;}
};
int main(){
 using namespace std::chrono_literals;
 auto now=Clock::now();Guest g;
 WorldEntity ped{},car{},extra{};ped.id=0x10001;car.id=0x20001;ped.owner=car.owner=2;ped.kind=WorldPed;car.kind=WorldVehicle;ped.model=0x12345678;car.model=model_hash("futo");ped.flags=world_host_visual_ped;ped.op=car.op=WorldSpawn;ped.x=car.x=100;ped.y=car.y=100;ped.z=car.z=5;ped.seen=car.seen=now;extra=ped;extra.id=0x30001;extra.op=WorldDespawn;
 g.world_entities={ped,car,extra};g.members=std::vector<uint64_t>{ped.id,car.id};g.p={1,3,2,4,g.members,{ped.id}};g.c={1,3,2,4,g.members,{car.id}};g.coverage=HostWorldCoverage{1,host_world_all,{100,100,5,50,host_world_all,0,1,4,3,2,now},{ped,car}};g.projection=HostIdentityProjection{3,2,4,1,{{0x10001,ped.id,ped.model,0,WorldPed,255},{0x20001,car.id,car.model,0,WorldVehicle,255}}};
 unsetenv("LLMP_TEST_UPSTREAM_WORLD_MIRROR");assert(&upstream_ambient_input(g,now)==&g.world_entities);
 setenv("LLMP_TEST_UPSTREAM_WORLD_MIRROR","1",1);auto& b=upstream_world::state(g);auto& result=upstream_ambient_input(g,now);
 assert(b.used()&&b.commit()==1&&result.size()==3&&result[0].id==car.id&&result[1].id==ped.id&&result[2].id==extra.id);assert(upstream_world::exact_record(result[0],car)&&result[0].seen==car.seen&&b.mapped_key(0x10001)!=b.mapped_key(0x20001));puts("entry point default OFF, full ID collisions avoided, vehicle-first, exact bytes and extra record PASS");
 g.coverage->region.omitted=1;assert(&upstream_ambient_input(g,now)==&g.world_entities&&!b.used()&&b.commit()==1);g.coverage->region.omitted=0;
 auto projection=g.projection;g.projection.reset();assert(&upstream_ambient_input(g,now)==&g.world_entities&&!b.used());g.projection=projection;
 g.projection->rows[0].model++;assert(&upstream_ambient_input(g,now)==&g.world_entities&&!b.used());g.projection=projection;
 assert(&upstream_ambient_input(g,now+2s)==&g.world_entities&&!b.used());puts("omission, no sidecar, conflict, stale all use prior vector PASS");
 g.receipt=HostIdentityTransferReceipt{3,2,1,car.id,0,0x20001,4,7,car.model,9,1,1,host_car_taken,now};upstream_confirmed_driver(g,1,3,2,4,car.id,7,8,car.model,now);assert(!b.observed_driver_seat());upstream_confirmed_driver(g,1,3,2,4,car.id,7,9,car.model,now);assert(b.observed_driver_seat()&&b.observed_driver_seat()->second==0);upstream_forget_driver(g);assert(!b.observed_driver_seat());puts("receipt must match exact local instance; comparator only PASS");
 g.coverage->commit=g.coverage->region.commit=g.projection->commit=2;ped.x=101;g.world_entities[0]=ped;g.coverage->records[0]=ped;assert(upstream_ambient_input(g,now)[1].x==101&&b.used()&&b.commit()==2);
 g.coverage->commit=g.coverage->region.commit=g.projection->commit=3;g.members=std::vector<uint64_t>{car.id};g.p.members=g.c.members=g.members;g.p.current.clear();g.coverage->records={car};g.projection->rows={{0x20001,car.id,car.model,0,WorldVehicle,255},{0x10001,car.id,ped.model,21,WorldPed,0}};
 assert(&upstream_ambient_input(g,now)==&g.world_entities&&!b.used());g.seats={{car.id,21,ped.model,0,host_seat_person}};assert(upstream_ambient_input(g,now).size()==3&&b.used()&&b.commit()==3);puts("no inferred NPC seat; exact serial seat proof and complete removal keep raw records PASS");
 g.p.self=g.c.self=7;g.p.epoch=g.c.epoch=g.coverage->region.epoch=g.projection->epoch=5;assert(upstream_ambient_input(g,now).size()==3&&b.used()&&b.mapped()==1);g.p.self=g.c.self=1;g.p.epoch=g.c.epoch=g.coverage->region.epoch=g.projection->epoch=4;assert(&upstream_ambient_input(g,now)==&g.world_entities&&!b.used());puts("reconnect scope resets mapping; retired scope replay refused PASS");
 unsetenv("LLMP_TEST_UPSTREAM_WORLD_MIRROR");assert(&upstream_ambient_input(g,now)==&g.world_entities&&!b.used()&&b.mapped()==0);
}
