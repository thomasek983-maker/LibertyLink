// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <iostream>
using namespace llmp_native;
int main(){
 auto now=Clock::now();std::vector<WorldEntity> records;
 for(uint64_t i=0;i<15;++i){WorldEntity e{};e.id=100+i;e.owner=1;e.kind=WorldPed;e.op=WorldSpawn;e.flags=1;e.model=1;e.x=float(i);records.push_back(e);}
 auto out=host_world_upload(1,9,7,30,host_world_peds,records);assert(out.size()==2&&out[0].size()==40+14*64&&out[1].size()==40+64);assert(get64(out[0].data()+16)==9&&host_world_u32(out[0].data()+24)==7&&get16(out[0].data()+38)==2&&get16(out[1].data()+36)==1);
 auto bad=records;bad[1].id=bad[0].id;assert(host_world_upload(1,9,7,30,host_world_peds,bad).empty());assert(host_world_upload(1,9,7,30,0,records).empty());assert(host_world_upload(1,9,7,30,0,{}).size()==1);
 auto q=host_world_poll(2,9,11);assert(get64(q.data()+8)==2&&host_world_u32(q.data()+24)==11);
 std::array<uint8_t,host_world_status_size>b{};std::memcpy(b.data(),"LLW2DN00",8);put64(b.data()+8,2);put64(b.data()+16,9);put64(b.data()+24,1);host_world_put32(b.data()+32,7);host_world_put32(b.data()+36,11);host_world_put32(b.data()+40,30);put16(b.data()+44,host_world_peds);put16(b.data()+46,15);b[50]=b[51]=1;
 HostWorldObservation o{};assert(parse_host_world_observation(b.data(),b.size(),o));o.seen=now;HostStoryState h{1,7,false,now};assert(host_world_scope(o,h,2,9,now));assert(!host_world_scope(o,h,2,10,now));assert(!host_world_scope(o,h,2,9,now+std::chrono::milliseconds(601)));h.epoch++;assert(!host_world_scope(o,h,2,9,now));
 b[50]=0;assert(!parse_host_world_observation(b.data(),b.size(),o));b[50]=1;b[51]=0;assert(!parse_host_world_observation(b.data(),b.size(),o));b[51]=1;put16(b.data()+48,1);assert(!parse_host_world_observation(b.data(),b.size(),o));
 std::cout<<"LLW2 exact bounded upload and truthful status scope PASS\n";
}
