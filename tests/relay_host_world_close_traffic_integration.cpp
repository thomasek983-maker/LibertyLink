// SPDX-License-Identifier: GPL-3.0-only
// Actual C++ publisher/guest and Go relay. Distinct verified synthetic native
// handles with same model may be adjacent (motorcycles, traffic, collision).
#include "../game-adapters/liberty-pro-max/llmp_host_world.h"
#include <cassert>
#include <cstdio>
#include <thread>
#include <set>

using namespace llmp_native;
int main(int argc,char** argv){assert(argc==2);auto port=unsigned(std::strtoul(argv[1],nullptr,10));assert(port>=1024&&port!=27890&&port!=27891);Client host,guest;Pose hp{100,100,5,0},gp{104,100,5,0};HostWorldPublisher pub;bool close_pair=false;
 auto peds=[](){EntityPoolCut c;c.failure=PoolFailure::None;c.handles={2<<8|1};return c;};auto cars=[&](){EntityPoolCut c;c.failure=PoolFailure::None;c.handles={3<<8|1};if(close_pair)c.handles.push_back(4<<8|1);return c;};auto read=[&](uint8_t kind,uint32_t h,WorldEntity& e){e.model=kind==WorldPed?0x22222222u:model_hash("faggio");e.flags=kind==WorldPed?world_host_visual_ped:world_host_moving_vehicle;e.x=kind==WorldPed?103.f:(h==(3<<8|1)?105.f:106.25f);e.y=100;e.z=5;return HostRead::Eligible;};
 auto loop=[&](auto frame,auto pred,unsigned ms){auto end=Clock::now()+std::chrono::milliseconds(ms);while(Clock::now()<end){auto now=Clock::now();frame(now);if(pred(now))return true;std::this_thread::sleep_for(std::chrono::milliseconds(15));}return false;};
 auto ht=[&](auto now){host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(false,now);};assert(loop(ht,[&](auto now){return host.connected(now)&&host.story(now).id==host.identity()&&host.host_world_status(now).incarnation;},6000));
 auto frame=[&](auto now){ht(now);guest.tick(gp,now,"127.0.0.1",port);guest.send_story_sample(false,now);pub.publish(host,hp,host_world_all,now,peds,cars,read,[](uint8_t,const EntityPoolCut&){return true;});};
 auto counts=[&](auto now,unsigned p,unsigned c){auto v=guest.host_world_coverage(now);if(!v)return false;unsigned ped=0,car=0;std::set<uint64_t> ids;for(const auto& e:v->records){if(e.kind==WorldPed)++ped;else if(e.kind==WorldVehicle)++car;ids.insert(e.id);}return ped==p&&car==c&&ids.size()==p+c;};
 assert(loop(frame,[&](auto now){return counts(now,1,1);},6000));close_pair=true;auto before=host.host_world_upload_sequence();
 assert(loop(frame,[&](auto now){return counts(now,1,2);},6000));auto v=guest.host_world_coverage();assert(v);std::set<uint64_t> ids;for(const auto& e:v->records)ids.insert(e.id);auto seen=v->commit;
 assert(!loop(frame,[&](auto now){auto c=guest.host_world_coverage(now);if(!c||c->commit==seen)return false;std::set<uint64_t> current;for(const auto& e:c->records)current.insert(e.id);return current!=ids;},1700));assert(loop(frame,[&](auto now){return counts(now,1,2);},1000));assert(host.host_world_upload_sequence()>=before+3);std::puts("FIX: distinct adjacent same-model vehicles + unrelated pedestrian commit and preserve stable IDs across lease");
}
