// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_host_world.h"
#include <cassert>
#include <thread>
#include <cstdio>
using namespace llmp_native;
int main(int argc,char** argv){assert(argc==2);auto port=unsigned(std::strtoul(argv[1],nullptr,10));assert(port>=1024&&port!=27890&&port!=27891);Client host,guest;Pose hp{100,100,5,0},gp{104,100,5,0};HostWorldPublisher pub;auto cut=[](){EntityPoolCut c;c.failure=PoolFailure::None;c.handles={2};return c;};auto read=[](uint8_t,uint32_t,WorldEntity&){return HostRead::Excluded;};
 auto loop=[&](auto frame,auto pred){auto end=Clock::now()+std::chrono::seconds(6);while(Clock::now()<end){auto now=Clock::now();frame(now);if(pred(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(15));}return false;};
 auto ht=[&](auto now){host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(false,now);};assert(loop(ht,[&](auto now){return host.connected(now)&&host.story(now).id==host.identity()&&host.host_world_status(now).incarnation;}));
 assert(loop([&](auto now){ht(now);guest.tick(gp,now,"127.0.0.1",port);guest.send_story_sample(false,now);pub.publish(host,hp,host_world_all,now,cut,cut,read,[](uint8_t,const EntityPoolCut&){return true;});},[&](auto now){auto c=guest.host_world_coverage(now);return c&&c->region.omitted==2&&c->records.empty();}));
 GuestPopulation g;GuestPopulationProof p{};p.guest=p.playable=p.host_fresh=p.wanted_clear=true;p.own=gp;p.cover=guest.host_world_coverage();assert(p.cover&&p.cover->region.omitted==2);assert(p.cover->records.empty());
 struct World{unsigned erased=0;uint32_t car(Pose,float){return 9;}uint32_t ped(Pose,float){return 0;}bool removable_car(uint32_t,Pose& at){at={105,100,5,0};return true;}bool removable_ped(uint32_t,Pose&){return false;}SceneErase erase_car(uint32_t,Pose){++erased;return SceneErase::Confirmed;}SceneErase erase_ped(uint32_t,Pose){return SceneErase::Skipped;}} w;
 GuestSceneCleaner cleaner;const auto now=Clock::now();const bool complete=g.wanted(p,now)&&g.complete(p);cleaner.tick(complete,gp,now,w);
 assert(!complete&&w.erased==0);std::puts("FIX: exact omitted bound cut cannot thin or delete local entities");
}
