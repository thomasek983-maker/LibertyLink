// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_host_world.h"
#include <cassert>
#include <cstdio>
#include <thread>
using namespace llmp_native;using namespace std::chrono_literals;
int main(int argc,char** argv){if(argc!=2)return 2;const unsigned port=unsigned(std::strtoul(argv[1],nullptr,10));if(!port||port==27890||port==27891||port>65535)return 2;
#ifdef _WIN32
 _putenv_s("LLMP_SYNC_PED_VITALITY","1");
#else
 setenv("LLMP_SYNC_PED_VITALITY","1",1);
#endif
 Client host,guest;Pose hp{100,100,5,0},gp{104,100,5,0};HostWorldPublisher pub;bool publish=true;uint32_t health=175;bool dead=false;
 auto frame=[&](auto now){host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(false,now);guest.tick(gp,now,"127.0.0.1",port);guest.send_story_sample(false,now);if(!publish||!host.host_world_status(now).vitality)return;
 pub.publish(host,hp,host_world_peds,now,[]{EntityPoolCut c;c.failure=PoolFailure::None;c.handles={0x1001};return c;},[]{return EntityPoolCut{};},[&](uint8_t,uint32_t,WorldEntity& e){e.model=42;e.x=hp.x+2;e.y=hp.y;e.z=hp.z;e.flags=world_host_visual_ped;observe_ped_vitality(e,dead,health,dead);return HostRead::Eligible;},[](uint8_t,const EntityPoolCut&){return true;});};
 auto until=[&](auto pred){const auto end=Clock::now()+5s;while(Clock::now()<end){auto now=Clock::now();frame(now);if(pred(now))return true;std::this_thread::sleep_for(20ms);}return false;};
 auto id=[&](){for(const auto& e:guest.world_entities)if(e.owner==host.identity()&&e.kind==WorldPed&&e.op!=WorldDespawn)return e.id;return uint64_t(0);};
 assert(until([&](auto now){return id()&&guest.host_ped_health(id(),42,now)==175;}));const auto first=id();assert(!guest.host_ped_health(first,43,Clock::now()));
 // Keep pose and story heartbeats fresh, but stop source world cut. No stale vitality
 // may be applied even though relay still reports a live positional observation.
 publish=false;const auto stopped=Clock::now();assert(until([&](auto now){return now-stopped>700ms&&guest.host_world_status(now).observation&&id()==first&&!guest.host_ped_health(first,42,now);}));
 health=125;publish=true;assert(until([&](auto now){return guest.host_ped_health(id(),42,now)==125;}));
 health=0xffffffffu;assert(until([&](auto now){const auto* e=guest.world_entity(id());return e&&e->state==ped_vitality_unknown_relay&&!guest.host_ped_health(id(),42,now);}));
 health=0;dead=true;assert(until([&](auto now){return !id()&&!guest.host_ped_health(first,42,now);}));
 std::puts("Actual C++ guest age-proved current host vitality, stale cut refusal, fresh recovery, unknown and terminal PASS");}
