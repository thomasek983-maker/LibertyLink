// SPDX-License-Identifier: GPL-3.0-only
// Actual C++ clients and Go relay; native allocation/readback is synthetic.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <thread>
using namespace llmp_native;using namespace std::chrono_literals;
int main(int argc,char** argv){assert(argc==2);auto port=unsigned(std::stoul(argv[1]));
#ifdef _WIN32
 _putenv_s("LLMP_SYNC_AMBIENT_PEDS","1");
#else
 setenv("LLMP_SYNC_AMBIENT_PEDS","1",1);
#endif
 Client host,guest;Pose hp{10,10,5,0},gp{15,15,5,0};
 auto exchange=[&](auto now){host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(false,now);guest.tick(gp,now,"127.0.0.1",port);guest.send_story_sample(false,now);};
 auto until=[&](auto tick,auto pred,auto limit){const auto end=Clock::now()+limit;while(Clock::now()<end){auto now=Clock::now();tick(now);if(pred(now))return true;std::this_thread::sleep_for(15ms);}return false;};
 assert(until([&](auto now){host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(false,now);},[&](auto now){return host.connected(now)&&host.story(now).id==host.identity()&&host.host_world_status(now).incarnation;},5s));
 assert(until(exchange,[&](auto now){return guest.connected(now)&&guest.story(now).id==host.identity()&&guest.host_world_status(now).incarnation;},5s));
 WorldEntity e{};e.id=host.reserve_entity_id();e.owner=host.identity();e.kind=WorldPed;e.op=WorldSpawn;e.flags=world_host_visual_ped;e.model=42;e.x=20;e.y=20;e.z=5;
 HostWorldRegion region{};region.x=hp.x;region.y=hp.y;region.z=hp.z;region.radius=80;
 auto publish=[&](auto now){exchange(now);host.send_host_world(host_world_peds,{e},now,region);};
 assert(until(publish,[&](auto now){auto s=guest.host_ped_visual_source(now);return s.current==std::vector<uint64_t>{e.id};},5s));
 AmbientPedVisuals visual;visual.capacity(1);EntityPoolCut before;before.failure=PoolFailure::None;before.pool=0x10000;before.objects=0x20000;before.flags=0x30000;before.count=8;before.entry=0x100;before.handles={0x101};auto after=before;after.handles.push_back(0x201);
 bool present=false;unsigned births=0,moves=0,deletes=0,reads=0;uint32_t h=0x201;
 auto proof=[&](){++reads;return present?AmbientPedProof{EntityPoolReader::identity(before),h,e.model,{e.x,e.y,e.z,0},false}:AmbientPedProof{};};
 auto render=[&](auto now){auto source=guest.host_ped_visual_source(now);const bool fresh=source.current==std::vector<uint64_t>{e.id};visual.ped_source(source);
  visual.tick(true,host.identity(),guest.world_entities,now,[&](const WorldEntity& r){present=true;++births;AmbientPedWitness w;assert(w.allocate(r.id,before,after,proof(),{r.x,r.y,r.z,r.heading},now));return AmbientPedAllocation{h,false,w};},
   [&](uint32_t,uint32_t,AmbientPedWitness& w){return w.matches(proof(),now);},[&](uint32_t,const WorldEntity& r,AmbientFootMotion&,AmbientPedWitness& w){++moves;return w.moved(r.id,proof(),{r.x,r.y,r.z,r.heading},now);},
   [&](uint32_t,uint32_t,AmbientPedWitness& w,bool suspend){if(!present)return AmbientPedRetirement::Gone;if(!w.matches(proof(),now))return AmbientPedRetirement::Hold;if(suspend)return AmbientPedRetirement::Resume;if(!w.retirement_due(now))return AmbientPedRetirement::Hold;present=false;++deletes;return AmbientPedRetirement::Gone;});
  if(!fresh)assert(visual.verified_records().empty());return fresh;};
 assert(render(Clock::now())&&births==1&&moves==1&&visual.stats().live==1);
 // Stop ONLY world publishing while the actual relay session and local script
 // callbacks remain alive. Old relay snapshots may still have fresh receive
 // timestamps, but the original cut age no longer authorizes movement.
 unsigned held=0;bool old_receive_stamp=false;auto began=Clock::now();
 while(Clock::now()-began<850ms){auto now=Clock::now();exchange(now);const auto old=moves;
  if(!render(now)){++held;assert(moves==old&&births==1&&deletes==0&&visual.uses(h));for(const auto& r:guest.world_entities)if(r.id==e.id&&remote_pose_fresh(r.seen,now))old_receive_stamp=true;}
  std::this_thread::sleep_for(15ms);
 }
 assert(held>=5&&old_receive_stamp&&visual.stats().quarantined==0);
 const auto prior=moves;
 assert(until([&](auto now){publish(now);render(now);},[&](auto){return moves>prior&&visual.stats().live==1;},2s));
 assert(births==1&&deletes==0&&visual.uses(h));
 std::printf("Actual relay: held=%u fresh-receive-stale-cut=%d readbacks=%u one birth resumed without stale mutation PASS\n",held,old_receive_stamp,reads);
}
