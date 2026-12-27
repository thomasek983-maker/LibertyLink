// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdio>
#include <thread>
using namespace llmp_native;using namespace std::chrono_literals;
int main(int argc,char** argv){if(argc!=3)return 2;const unsigned hp=unsigned(std::strtoul(argv[1],nullptr,10)),gp=unsigned(std::strtoul(argv[2],nullptr,10));if(!hp||!gp||hp==27890||hp==27891||gp==27890||gp==27891||hp>65535||gp>65535)return 2;
 Client host,guest;Pose own{100,100,5,0};
 auto frame=[&](auto now){host.tick(own,now,"127.0.0.1",hp);host.send_story_sample(false,now);guest.tick(own,now,"127.0.0.1",gp);guest.send_story_sample(false,now);};
 auto until=[&](auto pred){const auto end=Clock::now()+5s;while(Clock::now()<end){auto now=Clock::now();frame(now);if(pred(now))return true;std::this_thread::sleep_for(10ms);}return false;};
 assert(until([&](auto now){return host.vehicle_identity_ready(now)&&guest.vehicle_identity_ready(now)&&host.host_world_status(now).incarnation&&host.story(now).id==host.identity()&&guest.story(now).id==host.identity();}));
 WorldEntity car{};car.id=host.reserve_entity_id();car.owner=host.identity();car.kind=WorldVehicle;car.op=WorldSpawn;car.model=model_hash("futo");car.flags=world_host_moving_vehicle;car.x=100;car.y=100;car.z=5;
 HostWorldRegion region{};region.x=100;region.y=100;region.z=5;region.radius=110;host.host_seats({{car.id,1,0x123456u,0}});assert(host.send_host_world(host_world_all,{car},Clock::now(),region));const auto first=host.host_world_upload_sequence();
 assert(until([&](auto now){auto x=guest.host_seat(car.id,0,now);auto m=guest.host_world_members(now);return guest.host_world_status(now).committed==first&&m&&std::binary_search(m->begin(),m->end(),car.id)&&x&&x->serial==1;}));
 assert(until([&](auto now){return now-guest.host_world_status(now).seen>=0ms&&host.host_world_status(now).committed==first;}));std::this_thread::sleep_for(110ms);frame(Clock::now());
 host.host_seats({{car.id,2,0x123457u,0}});assert(host.send_host_world(host_world_all,{car},Clock::now(),region));const auto second=host.host_world_upload_sequence();assert(second!=first);
 // Proxy preserves status and bound snapshot for second cut but drops its roster.
 assert(until([&](auto now){auto m=guest.host_world_coverage(now);return guest.host_world_status(now).committed==second&&m&&m->commit==second&&m->records.size()==1&&m->records[0].id==car.id;}));
 auto stale=guest.host_seat(car.id,0,Clock::now());
#ifdef BASELINE
 assert(stale&&stale->serial==1);std::puts("BASELINE reproduced: older driver serial1 remains authorized after commit2/bound vehicle while roster2 lost");
#else
 assert(!stale);std::puts("New committed bound cut without its exact roster stays unknown PASS");
#endif
}
