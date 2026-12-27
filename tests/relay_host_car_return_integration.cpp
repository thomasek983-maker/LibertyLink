// SPDX-License-Identifier: GPL-3.0-only
// Actual two C++ Clients / actual Go relay. Uses synthetic native allocation
// evidence only; never launches GTA, discovers LAN, or accesses real saves.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <thread>
using namespace llmp_native;using namespace std::chrono_literals;
int main(int argc,char** argv){
 if(argc!=2)return 2;char* end=nullptr;const auto port=std::strtoul(argv[1],&end,10);if(!end||*end||port<1024||port>65535||port==27890||port==27891)return 2;
 // The caller supplies the opt-in only to this isolated process. No game or
 // global/system environment is modified. Vitality remains disabled.
 assert(host_car_return_opted_in()&&!host_ped_vitality_enabled());
 Client host,guest;host.negotiate_extensions=false;
 Pose hp{100,100,5,0},gp{103,100,5,0};const uint32_t model=model_hash("futo"),kind=car_id(model),instance=0x1234;
 bool tick_guest=true;
 auto frame=[&](auto now){host.tick(hp,now,"127.0.0.1",unsigned(port));host.send_story_sample(false,now);if(tick_guest){guest.tick(gp,now,"127.0.0.1",unsigned(port));guest.send_story_sample(false,now);}};
 auto until=[&](auto condition,int ms=5000){const auto stop=Clock::now()+std::chrono::milliseconds(ms);while(Clock::now()<stop){const auto now=Clock::now();frame(now);if(condition(now))return true;std::this_thread::sleep_for(10ms);}return false;};
 // Host enters first; an old non-negotiating peer must not grant LLV3 even
 // though the guest offers it. No implicit downgrade to the LLV1 mode.
 tick_guest=false;assert(until([&](auto t){return host.connected(t)&&host.story(t).id==host.identity()&&host.host_world_status(t).incarnation;}));
 tick_guest=true;assert(until([&](auto t){return guest.connected(t)&&guest.vehicle_identity_ready(t)&&guest.story(t).id==host.identity()&&guest.host_world_status(t).incarnation;}));
 const auto old_id=(host.identity()&0xffffffff00000000ull)|100u,new_id=old_id+1,decoy_id=old_id+2;
 auto entity=[&](uint64_t id){WorldEntity e{};e.id=id;e.owner=host.identity();e.kind=WorldVehicle;e.op=WorldSpawn;e.model=model;e.x=106;e.y=100;e.z=5;e.heading=90;return e;};
 auto original=entity(old_id),returned=entity(new_id),decoy=entity(decoy_id);
 auto publish=[&](const std::vector<WorldEntity>& cars,auto t){HostWorldRegion region{};region.x=hp.x;region.y=hp.y;region.z=hp.z;region.radius=80;return host.send_host_world(host_world_vehicles,cars,t,region);};
 assert(until([&](auto t){publish({original},t);return guest.world_entity(old_id)!=nullptr;}));
 const auto sequence=guest.next_host_car_seq();
 assert(!host.host_car_return_capable(Clock::now())&&!guest.host_car_return_capable(Clock::now()));
 assert(!guest.send_host_car(old_id,sequence,host_car_ask,Clock::now(),true));
 // Upgrade only the host's disposable Client, wait for both scoped LLV3/LLV2
 // capabilities and a current host world carrying the original parked ID.
 host.negotiate_extensions=true;
 assert(until([&](auto t){publish({original},t);return host.host_car_return_capable(t)&&guest.host_car_return_capable(t)&&host.host_world_status(t).observation&&guest.host_world_status(t).observation;}));
 auto claim_for=[&](auto t,uint8_t state)->std::optional<HostCarClaim>{for(const auto& c:host.host_car_requests(t))if(c.return_capable&&c.guest==guest.identity()&&c.seq==sequence&&c.entity==old_id&&c.state==state)return c;return std::nullopt;};
 // Synthetic authoritative host observes only this known current parked car.
 // Explicit guest request, verified host grant; same request cannot turn into LLV1.
 assert(until([&](auto t){publish({original},t);guest.send_host_car(old_id,sequence,host_car_ask,t,true);if(auto c=claim_for(t,host_car_pending))host.send_host_car_decision(*c,host_car_granted);return guest.host_car_answer(old_id,sequence,t,true)==host_car_granted;}));
 assert(!guest.send_host_car(old_id,sequence,host_car_ask,Clock::now(),false));
 // Real LLN3UP01: guest drives its own named instance; host witnesses exact
 // remote driver's identity/model/instance before sending TAKEN.
 gp.car=kind;gp.owner=guest.identity();gp.vehicle=instance;gp.seat=0;unsigned witnessed=0;
 assert(until([&](auto t){publish({original},t);guest.send_host_car(old_id,sequence,host_car_ask,t,true);const auto c=claim_for(t,host_car_granted);if(c)for(const auto& r:host.peers)if(r.id==guest.identity()&&r.named_vehicle_seen&&r.goal.vehicle==instance&&fresh_remote_driver(r,r.id,kind,t)){++witnessed;host.send_host_car_decision(*c,host_car_taken);break;}return guest.host_car_answer(old_id,sequence,t,true)==host_car_taken;}));assert(witnessed);
 // While occupied the host retires the original cut ID. A synthetic guest
 // allocation remains locally identified by the original network ID.
 AmbientVehicleAllocations allocated;EntityPoolCut empty{},occupied{};empty.failure=occupied.failure=PoolFailure::None;empty.pool=occupied.pool=0x10000;empty.objects=occupied.objects=0x20000;empty.flags=occupied.flags=0x30000;empty.count=occupied.count=100;empty.entry=occupied.entry=256;const uint32_t handle=0x101;occupied.handles={handle};occupied.used=1;
 // Track allocation only while synthetic frames provide exact local readback.
 auto birth_time=Clock::now();assert(allocated.birth(old_id,handle,model,empty,occupied,birth_time));
 assert(until([&](auto t){assert(allocated.matches_id(handle,old_id,model,occupied,t));publish({},t);const auto status=host.host_world_status(t);return status.observation&&status.cars==0;}));
 // Give-up while still driving cannot manufacture a return. A NEW actual
 // named on-foot pose must be accepted by the relay after TAKEN.
 guest.send_host_car(old_id,sequence,host_car_give_up,Clock::now(),true);
 assert(!until([&](auto t){assert(allocated.matches_id(handle,old_id,model,occupied,t));publish({},t);assert(guest.host_car_answer(old_id,sequence,t,true)==host_car_taken);return false;},150));
 gp.car=0;gp.owner=0;gp.seat=0;gp.vehicle=0;
 assert(until([&](auto t){assert(allocated.matches_id(handle,old_id,model,occupied,t));publish({},t);guest.send_host_car(old_id,sequence,host_car_give_up,t,true);return claim_for(t,host_car_returning).has_value();}));
 // Publish exactly once then wait for the real age-stamped relay ACK naming
 // that upload. Also publish same-model decoy to prove position/model alone
 // cannot select a return mapping. No guessed commit is accepted.
 uint32_t published=0;assert(until([&](auto t){assert(allocated.matches_id(handle,old_id,model,occupied,t));if(!published&&publish({returned,decoy},t))published=host.host_world_upload_sequence();const auto o=host.host_world_status(t);return published&&o.age_verified&&o.committed==published&&o.cars==2;}));
 const auto now=Clock::now();const auto o=host.host_world_status(now);const auto h=host.story(now);HostCarReturnBinding binding{o.incarnation,h.id,guest.identity(),old_id,new_id,h.epoch,sequence,published,model,instance,0,host_car_bound,{}};
 auto wrong=binding;wrong.cut++;assert(!host.send_host_car_return(wrong,now));wrong=binding;wrong.new_id=decoy_id+1;assert(!host.send_host_car_return(wrong,now));
 assert(host.send_host_car_return(binding,now));
 // Wait for current exact binding AND readback of its matching current cut.
 std::optional<HostCarReturnBinding> accepted;std::optional<WorldEntity> record;
 assert(until([&](auto t){assert(allocated.matches_id(handle,old_id,model,occupied,t));accepted=guest.host_car_return_binding(old_id,sequence,t);if(accepted)record=guest.host_car_return_record(*accepted,t);return record.has_value();},500));
 assert(accepted&&same_car_return(binding,*accepted)&&record->id==new_id&&record->model==model&&accepted->cut==published);
 // Same cut/identity can be repeated; changing to an equally valid same-model
 // decoy must never replace it. The native operation is still guarded by the
 // original allocation and locally counted once, not performed by UDP.
 const auto got_at=accepted->seen;assert(host.send_host_car_return(binding,Clock::now()));wrong=binding;wrong.new_id=decoy_id;const auto conflict_sent=Clock::now();assert(host.send_host_car_return(wrong,conflict_sent));
 // Establish a causal same-socket barrier: the real relay must accept a
 // subsequently sent host pose, then the guest must still hold the original
 // immutable mapping. A rejected MAP has no independent ACK. On disposable
 // loopback this proves the live relay was processing our socket, rather than
 // passing only on the already-cached state immediately after send().
 bool subsequent_pose_acked=false;
 assert(!until([&](auto t){assert(allocated.matches_id(handle,old_id,model,occupied,t));subsequent_pose_acked=subsequent_pose_acked||host.acknowledged_at>conflict_sent;auto c=guest.host_car_return_binding(old_id,sequence,t);assert(c&&c->new_id==new_id&&c->seen==got_at&&guest.host_car_return_record(*c,t).has_value());return false;},150));
 assert(subsequent_pose_acked);
 const auto apply_at=Clock::now();assert(allocated.matches_id(handle,old_id,model,occupied,apply_at)&&!allocated.matches_id(handle,decoy_id,model,occupied,apply_at));unsigned applied=0;
 assert(allocated.rebind(handle,new_id,model,occupied,apply_at));++applied;
 assert(guest.acknowledge_host_car_return(*accepted,true,apply_at));
 assert(!guest.host_car_return_binding(old_id,sequence,apply_at));
 // Local acknowledgment cache never permits another native application.
 guest.acknowledge_host_car_return(*accepted,true,Clock::now());assert(!guest.acknowledge_host_car_return(*accepted,false,Clock::now()));assert(applied==1&&allocated.matches_id(handle,new_id,model,occupied,Clock::now()));
 assert(until([&](auto t){return guest.host_car_answer(old_id,sequence,t,true)==host_car_applied;},1500));
 const auto former=guest.identity();guest.disconnect();assert(!guest.host_car_return_binding(old_id,sequence,Clock::now()));assert(until([&](auto t){return guest.connected(t)&&guest.identity()!=former;}));
 assert(!guest.host_car_return_binding(old_id,sequence,Clock::now())&&!guest.acknowledge_host_car_return(*accepted,true,Clock::now())&&applied==1);
 std::puts("Actual Go relay / two C++ Clients: scoped LLV3 opt-in, named driver, real foot, exact acknowledged cut, same allocation and terminal ACK/reconnect PASS");
}
