// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_host_world.h"
#include <cassert>
#include <cstdio>
#include <thread>
using namespace llmp_native;
int main(int argc,char** argv){if(argc!=2)return 2;const unsigned port=unsigned(std::strtoul(argv[1],nullptr,10));if(!port||port==27890||port==27891||port>65535)return 2;
#ifdef _WIN32
 _putenv_s("LLMP_SYNC_PED_VITALITY","1");
#else
 setenv("LLMP_SYNC_PED_VITALITY","1",1);
#endif
 Client host,guest;Pose hp{100,100,5,0},gp{104,100,5,0};HostWorldPublisher pub;bool dead=false,visible=true;uint32_t health=175,handle=0x1001;
 auto frame=[&](auto now){host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(false,now);guest.tick(gp,now,"127.0.0.1",port);guest.send_story_sample(false,now);
 if(!host.host_world_status(now).vitality)return;
 pub.publish(host,hp,host_world_peds,now,[&](){EntityPoolCut c;c.failure=PoolFailure::None;if(visible)c.handles.push_back(handle);return c;},[]{return EntityPoolCut{};},[&](uint8_t,uint32_t,WorldEntity& e){e.model=42;e.x=hp.x+2;e.y=hp.y;e.z=hp.z;e.flags=world_host_visual_ped;observe_ped_vitality(e,dead,health,dead);return HostRead::Eligible;},[](uint8_t,const EntityPoolCut&){return true;});};
 auto until=[&](auto pred){const auto end=Clock::now()+std::chrono::seconds(5);while(Clock::now()<end){auto now=Clock::now();frame(now);if(pred(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(20));}return false;};
 auto get=[&](uint16_t state,uint8_t op){for(const auto& e:guest.world_entities)if(e.owner==host.identity()&&e.kind==WorldPed&&e.state==state&&e.op==op)return e;return WorldEntity{};};
 assert(until([&](auto now){return guest.host_world_status(now).vitality&&get(ped_vitality_alive_relay,WorldSpawn).health==175;}));const auto first=get(ped_vitality_alive_relay,WorldSpawn).id;assert(first);
 health=0xffffffffu;assert(until([&](auto){auto e=get(ped_vitality_unknown_relay,WorldSpawn);return e.id==first&&!e.health;}));
 dead=true;health=0;assert(until([&](auto){return get(ped_vitality_dead_relay,WorldDespawn).id==first;}));assert(!get(ped_vitality_alive_relay,WorldSpawn).id);
 // Repeated terminal and contradictory same native generation never revive it.
 dead=false;health=200;const auto start=Clock::now();assert(until([&](auto now){return now-start>std::chrono::milliseconds(800)&&!get(ped_vitality_alive_relay,WorldSpawn).id;}));
 visible=false;const auto gap=Clock::now();assert(until([&](auto now){return now-gap>std::chrono::milliseconds(400);}));handle++;visible=true;
 assert(until([&](auto){auto e=get(ped_vitality_alive_relay,WorldSpawn);return e.id&&e.id!=first&&e.health==200;}));
 std::puts("Actual C++ client/publisher -> Go relay -> guest vitality, terminal withdrawal, generation recovery PASS");}
