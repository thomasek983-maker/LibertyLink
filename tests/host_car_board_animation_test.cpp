// SPDX-License-Identifier: GPL-3.0-only
// Source-level regression: existing grant task must survive remote driver pose
// until exact reciprocal seat readback. No engine natives are executed.
#include "../game-adapters/liberty-pro-max/llmp_host_car.h"
#include <cassert>
#include <cstdio>
using namespace llmp_native;using namespace std::chrono_literals;
struct Wire {
 HostCarClaim claim{};uint8_t decision=0;bool live=true;
 bool connected(Clock::time_point)const{return live;}
 bool host_car_return_capable(Clock::time_point)const{return true;}
 uint64_t identity()const{return 9;}
 HostStoryState story(Clock::time_point)const{return {9,3,false,{}};}
 HostWorldObservation host_world_status(Clock::time_point)const{HostWorldObservation s{};s.incarnation=11;return s;}
 std::vector<HostCarClaim> host_car_requests(Clock::time_point){return claim.guest?std::vector{claim}:std::vector<HostCarClaim>{};}
 bool send_host_car_decision(const HostCarClaim&,uint8_t op){decision=op;return true;}
};
int main(){
 const auto t=Clock::now();const auto futo=model_hash("futo");const EntityPoolLayout pool{100,200,300,4,256};
 Wire wire;HostCarGrants host;
 uint32_t ped=23;unsigned board_calls=0,reads=0,mutations=0,clear_or_move=0;
 uint32_t current=0,wheel=0;
 auto step=[&](Clock::time_point now,bool available=true,bool issue=true){
   host.tick(wire,available,now,[&](uint64_t id,bool mode)->std::optional<HostCarGrants::Car>{
    assert(id==10&&mode);return HostCarGrants::Car{77,futo,{100,100,5,0},pool,42};
   },[](const HostCarGrants::Car&){return true;},[&](uint64_t guest,uint32_t h,uint32_t,bool,EntityPoolLayout){
    ++board_calls;if(issue)host.note_boarding_task(guest,h,ped,now);
   });
 };
 auto read=[&](uint32_t h,bool mode,EntityPoolLayout p){++reads;assert(h==77&&mode&&p==pool);return current==h&&wheel==ped;};
 auto local_frame=[&](Clock::time_point now){if(!host.boarding_task_pending(7,ped,now))++clear_or_move;};
 auto adopt=[&](Clock::time_point now){
   if(!host.boarding_adoption_ready(7,ped,now,read))return false;
   auto h=host.adopt(7,futo,[&](uint32_t,bool,EntityPoolLayout){return host.boarding_adoption_ready(7,ped,now,read);});
   if(h)++mutations;return h!=0;
 };
 wire.claim={11,9,7,3,1,10,host_car_pending,t,true};step(t);
 assert(board_calls==1&&host.boarding_task_pending(7,ped,t)&&host.boarding_retirement_pending(ped,t));
 // Guest says driver while host avatar is still entering; no clear/move or freeze.
 local_frame(t+10ms);assert(!clear_or_move);assert(!adopt(t+10ms)&&!mutations&&reads==1);
 // Unknown or mismatching reciprocal observation, including foreign seat conflict.
 current=0xffffffffu;wheel=0xffffffffu;assert(!adopt(t+20ms));
 current=77;wheel=98;assert(!adopt(t+30ms)&&!mutations);
 current=76;wheel=ped;assert(!adopt(t+40ms)&&!mutations);
 // Replay/change ped cannot create/extend boarding evidence.
 host.note_boarding_task(7,77,51,t+50ms);assert(!host.boarding_task_pending(7,51,t+50ms));
 auto old_ped=ped;ped=51;assert(!adopt(t+60ms));ped=old_ped;
 // Exact reciprocal readback allows existing adoption, one effect only.
 current=77;wheel=ped;assert(adopt(t+70ms)&&mutations==1);
 assert(!host.boarding_task_pending(7,ped,t+80ms));assert(!adopt(t+80ms)&&mutations==1);
 assert(host.boarding_retirement_pending(ped,t+100ms));
 // Disconnect removes network grant, but not the local animation retirement guard.
 wire.claim={};wire.live=false;step(t+200ms,false);
 assert(!host.boarding_task_pending(7,ped,t+201ms));assert(!host.boarding_adoption_ready(7,ped,t+201ms,read));
 assert(host.boarding_retirement_pending(ped,t+201ms));
 // Reconnect/new exact grant has a different ped; previous guard does not authorize it.
 wire.live=true;wire.claim={11,9,7,3,2,10,host_car_pending,t+300ms,true};ped=52;step(t+300ms);
 assert(board_calls==2&&host.boarding_task_pending(7,ped,t+300ms));assert(host.boarding_retirement_pending(old_ped,t+400ms));
 current=0;wheel=0;local_frame(t+400ms);assert(!clear_or_move);
 // Keep current grant alive via polls, but never extend animation timeout.
 for(auto i=1300;i<=6300;i+=1000)step(t+std::chrono::milliseconds(i));
 assert(!host.boarding_task_pending(7,ped,t+6300ms));
 assert(!host.boarding_retirement_pending(ped,t+6300ms));
 current=77;wheel=ped;assert(!adopt(t+6300ms)&&mutations==1);
 assert(!host.boarding_adoption_ready(7,ped,t-1ms,read)); // rollback
 // If no native enter task was issued, preserve the pre-existing guarded path.
 host={};wire.claim={11,9,7,3,3,10,host_car_pending,t+7000ms,true};step(t+7000ms,true,false);
 const auto before=reads;assert(host.boarding_adoption_ready(7,ped,t+7001ms,read)&&reads==before);
 std::puts("Host boarded-car animation hold, reciprocal seat conflict, timeout and reconnect PASS");
}
