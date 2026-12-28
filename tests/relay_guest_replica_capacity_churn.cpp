// SPDX-License-Identifier: GPL-3.0-only
// Actual C++ host/guest and Go relay. Only the synthetic visual callbacks
// allocate/read handles: no GTA natives/game files. The received LLW2 cut
// exceeds both replica caps; a changing guest focus must not churn identity.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdio>
#include <map>
#include <thread>
using namespace llmp_native;using namespace std::chrono_literals;
int main(int argc,char** argv){if(argc!=2)return 2;const unsigned port=unsigned(std::strtoul(argv[1],nullptr,10));if(port<1024||port==27890||port==27891||port>65535)return 2;
 Client host,guest;Pose hp{65,100,5,0},gp{65,100,5,0};
 auto exchange=[&](auto now){host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(false,now);guest.tick(gp,now,"127.0.0.1",port);guest.send_story_sample(false,now);};
 auto until=[&](auto frame,auto predicate,int ms=6000){const auto end=Clock::now()+std::chrono::milliseconds(ms);while(Clock::now()<end){const auto now=Clock::now();frame(now);if(predicate(now))return true;std::this_thread::sleep_for(16ms);}return false;};
 assert(until([&](auto now){host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(false,now);},[&](auto now){return host.connected(now)&&host.story(now).id==host.identity()&&host.host_world_status(now).incarnation;}));
 assert(until(exchange,[&](auto now){return guest.connected(now)&&guest.story(now).id==host.identity()&&guest.host_world_status(now).incarnation;}));
 std::vector<WorldEntity> records;const auto build=[&](uint8_t kind,unsigned half){for(unsigned i=0;i<2*half;++i){WorldEntity e{};e.id=host.reserve_entity_id();e.owner=host.identity();e.kind=kind;e.op=WorldSpawn;e.flags=kind==WorldPed?world_host_visual_ped:0;e.model=kind==WorldPed?0x22222222u:model_hash("futo");e.x=i<half?10.f+float(i)*.1f:110.f+float(i-half)*.1f;e.y=100;e.z=5;records.push_back(e);}};
 build(WorldPed,30);build(WorldVehicle,24);assert(records.size()==108);
 HostWorldRegion region{};region.x=hp.x;region.y=hp.y;region.z=hp.z;region.radius=110;
 auto frame=[&](auto now){exchange(now);host.send_host_world(host_world_all,records,now,region);};
 assert(until(frame,[&](auto now){const auto m=guest.host_world_members(now);return m&&m->size()==records.size();}));
 AmbientPedVisuals peds;AmbientVehicleVisuals cars;peds.capacity(40);cars.capacity(32);std::map<uint32_t,uint64_t> ph,ch;std::map<uint64_t,unsigned> births;uint32_t h=10000;unsigned pr=0,cr=0;
 const auto visual=[&](auto& v,auto& map,unsigned& releases,float focus,auto now){v.focus({focus,100,5,0});v.members(guest.host_world_members(now));v.tick(true,host.identity(),guest.world_entities,now,[&](const WorldEntity& e){++births[e.id];map[++h]=e.id;return h;},[&](uint32_t x,uint32_t){return map.count(x)!=0;},[](uint32_t,const WorldEntity&){return true;},[&](uint32_t x,uint32_t){assert(map.erase(x)==1);++releases;});};
 auto show=[&](float x,auto now){visual(peds,ph,pr,x,now);visual(cars,ch,cr,x,now);assert(ph.size()<=40&&ch.size()<=32);};
 show(10,Clock::now());assert(ph.size()==40&&ch.size()==32);const auto original_p=peds.live_ids(),original_c=cars.live_ids();
 unsigned n=0;assert(!until([&](auto now){frame(now);show(n++%2?10.f:120.f,now);},[](auto){return false;},1300));
 assert(pr==0&&cr==0&&peds.stats().evicted==0&&cars.stats().evicted==0&&peds.live_ids()==original_p&&cars.live_ids()==original_c&&births.size()==72);
 assert(!until([&](auto now){frame(now);show(120,now);},[](auto){return false;},1100));assert(pr>0&&pr<=4&&cr>0&&cr<=4);
 // The next actual complete cut excludes a currently shown record. Even
 // during a swap cooldown it must immediately release, and a real vacancy
 // can be filled from the remaining cut without waiting for preference dwell.
 const auto removed=peds.live_ids().front();const size_t before=ph.size();records.erase(std::remove_if(records.begin(),records.end(),[&](const auto& e){return e.id==removed;}),records.end());
 assert(until(frame,[&](auto now){const auto m=guest.host_world_members(now);return m&&m->size()==records.size()&&!std::binary_search(m->begin(),m->end(),removed);}));
 show(120,Clock::now());assert(ph.size()==before&&std::none_of(ph.begin(),ph.end(),[&](const auto& r){return r.second==removed;}));
 // Real network rejoin: old render authority is withdrawn and a new session
 // starts with its actual first bound host cut, with no inherited dwell.
 const auto old_guest=guest.identity();guest.disconnect();const auto now=Clock::now();
 peds.tick(false,0,{},now,[](const WorldEntity&){return 0u;},[](uint32_t,uint32_t){return true;},[](uint32_t,const WorldEntity&){return false;},[&](uint32_t x,uint32_t){ph.erase(x);});
 cars.tick(false,0,{},now,[](const WorldEntity&){return 0u;},[](uint32_t,uint32_t){return true;},[](uint32_t,const WorldEntity&){return false;},[&](uint32_t x,uint32_t){ch.erase(x);});assert(ph.empty()&&ch.empty());
 assert(until(frame,[&](auto t){const auto m=guest.host_world_members(t);return guest.identity()!=old_guest&&m&&m->size()==records.size();}));show(120,Clock::now());assert(ph.size()==40&&ch.size()==32&&peds.stats().live==40&&cars.stats().live==32);
 std::puts("Actual UDP LLW2 crowded capacity: zero alternating-focus churn, bounded stable swap, exact cut withdrawal and reconnect PASS");
}
