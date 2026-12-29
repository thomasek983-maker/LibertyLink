// SPDX-License-Identifier: GPL-3.0-only
// Actual HostWorldPublisher, two actual C++ clients, existing Go relay receive loop.
// Fake pool/readbacks only; this does not authorize GTA native operations.
#include "../game-adapters/liberty-pro-max/llmp_host_world.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <thread>
using namespace llmp_native;using namespace std::chrono_literals;
int main(int argc,char** argv){if(argc!=2)return 2;const auto port=unsigned(std::strtoul(argv[1],nullptr,10));if(port<1024||port==27890||port==27891)return 2;
 Client host,guest;HostWorldPublisher pub;Pose hp{100,100,5,0},gp{103,100,5,0};
 const uint32_t ped=0x101,car=0x201,car2=0x301,ped_model=0x12345678,vehicle_model=model_hash("futo");
 bool seated=false,present=true;uint32_t slot=ped;uint32_t layout=0x20000;bool guest_on=false;
 auto peds=[&](){EntityPoolCut q;q.failure=PoolFailure::None;q.pool=0x10000;q.objects=layout;q.flags=0x30000;q.count=16;q.entry=256;if(present)q.handles={slot};return q;};
 auto cars=[&](){EntityPoolCut q;q.failure=PoolFailure::None;q.pool=0x40000;q.objects=0x50000;q.flags=0x60000;q.count=16;q.entry=256;q.handles={car,car2};return q;};
 auto read=[&](uint8_t kind,uint32_t h,WorldEntity& e){e.x=h==car2?107.f:105.f;e.y=100;e.z=5;
  if(kind==WorldPed){e.model=ped_model;e.flags=world_host_visual_ped;return seated?HostRead::Excluded:HostRead::Eligible;}
  e.model=vehicle_model;if(h==car&&seated){e.flags=world_host_moving_vehicle;pub.driver(h,slot,ped_model);pub.passengers(h,std::vector<SeatRead>{});}return HostRead::Eligible;};
 auto frame=[&](auto now){host.tick(hp,now,"127.0.0.1",port);host.send_story_sample(false,now);if(guest_on){guest.tick(gp,now,"127.0.0.1",port);guest.send_story_sample(false,now);guest.poll_host_identity(now);}pub.publish(host,hp,host_world_all,now,peds,cars,read,[](uint8_t,const EntityPoolCut&){return true;});};
 auto until=[&](auto condition){auto end=Clock::now()+8s;while(Clock::now()<end){auto now=Clock::now();frame(now);if(condition(now))return true;std::this_thread::sleep_for(10ms);}return false;};
 setenv("LLMP_TEST_UPSTREAM_WORLD_MIRROR","1",1);setenv("LLMP_SYNC_AMBIENT_PEDS","1",1);setenv("LLMP_SYNC_AMBIENT_VEHICLES","1",1);
 const bool legacy=std::getenv("LL_IDENTITY_EXPECT_LEGACY")!=nullptr;
 assert(until([&](auto t){return host.connected(t)&&host.story(t).id==host.identity()&&host.vehicle_identity_ready(t)&&host.host_world_status(t).incarnation&&(legacy||host.host_identity_supported(t));}));guest_on=true;
 if(legacy){assert(until([&](auto t){auto c=guest.host_world_coverage(t);return guest.connected(t)&&guest.vehicle_identity_ready(t)&&c&&c->records.size()==3;}));assert(!host.host_identity_supported(Clock::now())&&!guest.host_identity_supported(Clock::now())&&!guest.host_identity_projection(Clock::now()));assert(&upstream_ambient_input(guest,Clock::now())==&guest.world_entities&&!upstream_world::state(guest).used());std::puts("Legacy relay unchanged: LLW2 cut complete, optional identity capability absent and no sidecar emitted or accepted PASS");return 0;}
 auto await_rows=[&](bool want_seated,bool want_ped=true){std::vector<HostIdentityRow> found;const bool ok=until([&](auto t){auto rows=guest.host_identity_projection(t);if(!rows)return false; const auto& mirror=upstream_ambient_input(guest,t);if(!upstream_world::state(guest).used())return false;assert(mirror.size()==guest.world_entities.size());bool ped_seen=false;const auto cut=guest.host_world_coverage(t);assert(cut);for(size_t i=0;i<cut->records.size();++i){if(mirror[i].kind==WorldPed)ped_seen=true;else assert(!ped_seen);assert(std::any_of(cut->records.begin(),cut->records.end(),[&](const auto& e){return upstream_world::exact_record(e,mirror[i]);}));}unsigned p=0,c=0;bool seat=false;assert(rows->incarnation&&rows->host==host.identity()&&rows->epoch&&rows->commit);for(auto& r:rows->rows){if(r.kind==WorldPed){++p;seat=r.serial!=0;}else ++c;}if(c!=2||p!=unsigned(want_ped)||(want_ped&&seat!=want_seated))return false;found=rows->rows;return true;});assert(ok);return found;};
 auto first=await_rows(false);auto get=[&](const auto& rows,uint8_t kind,bool seat=false){auto it=std::find_if(rows.begin(),rows.end(),[&](const auto& r){return r.kind==kind&&bool(r.serial)==seat;});assert(it!=rows.end());return *it;};
 const auto person=get(first,WorldPed);std::unordered_set<uint64_t> car_tokens;for(auto& r:first)if(r.kind==WorldVehicle)car_tokens.insert(r.token);assert(car_tokens.size()==2);std::map<uint64_t,uint16_t> car_keys;for(auto token:car_tokens){const auto k=upstream_world::state(guest).mapped_key(token);assert(k);car_keys[token]=*k;}const auto ped_key=upstream_world::state(guest).mapped_key(person.token);assert(ped_key);
 seated=true;auto drive=await_rows(true);auto rider=get(drive,WorldPed,true);assert(rider.token==person.token&&rider.serial&&rider.seat==0&&rider.projection!=person.projection);auto shared_car=std::find_if(drive.begin(),drive.end(),[&](const auto& v){return v.kind==WorldVehicle&&v.projection==rider.projection;});assert(shared_car!=drive.end()&&car_tokens.count(shared_car->token));for(const auto& [token,k]:car_keys)assert(upstream_world::state(guest).mapped_key(token)==k);
 seated=false;auto exit=await_rows(false);auto foot=get(exit,WorldPed);assert(foot.token==person.token&&foot.projection!=person.projection);for(auto& e:exit)if(e.kind==WorldVehicle)assert(car_tokens.count(e.token)&&upstream_world::state(guest).mapped_key(e.token)==car_keys.at(e.token));assert(upstream_world::state(guest).mapped_key(foot.token)==ped_key);
 // Actual same apparent model and unchanged raw slot after pool replacement is
 // NOT the same host generation. A fresh token is mandatory.
 layout+=0x1000;assert(until([&](auto t){auto v=guest.host_identity_projection(t);return v&&std::any_of(v->rows.begin(),v->rows.end(),[&](const auto& row){return row.kind==WorldPed&&row.token!=person.token;});}));
 auto fresh=await_rows(false);const auto replacement=get(fresh,WorldPed);assert(replacement.token!=person.token);
 // Fully observed absence retires projection; raw handle reuse cannot revive it.
 present=false;await_rows(false,false);present=true;auto next=await_rows(false);assert(get(next,WorldPed).token!=replacement.token);
 // Reconnect a guest while host generation remains current; no duplicate token
 // and no cached old receive state. The new connection gets current projection.
 const auto prior_identity=guest.identity();const auto next_token=get(next,WorldPed).token;
 const auto prior_cut=guest.host_identity_projection(Clock::now());assert(prior_cut);guest.keep_alive(false,0,Clock::now());assert(!guest.host_identity_projection(Clock::now()));
 assert(until([&](auto t){auto current=guest.host_identity_projection(t);return current&&current->host==prior_cut->host&&current->epoch==prior_cut->epoch&&int32_t(current->commit-prior_cut->commit)>0;}));
 guest.disconnect();assert(!guest.host_identity_projection(Clock::now()));auto rejoin=await_rows(false);assert(guest.identity()!=prior_identity&&get(rejoin,WorldPed).token==next_token);
 // Host transport disappears: the old authority's projection must not survive
 // election/timeout. Reconnect yields a different host identity, no old alias.
 const auto prior_host=host.identity();host.disconnect();auto disconnected_at=Clock::now();bool retired=false;while(Clock::now()-disconnected_at<6s){auto t=Clock::now();guest.tick(gp,t,"127.0.0.1",port);guest.send_story_sample(false,t);guest.poll_host_identity(t);if(guest.story(t).id!=prior_host&&!guest.host_identity_projection(t)){retired=true;break;}std::this_thread::sleep_for(10ms);}assert(retired&&!guest.host_identity_projection(Clock::now()));
 assert(until([&](auto t){return host.connected(t)&&host.identity()!=prior_host&&guest.story(t).id!=prior_host&&!guest.host_identity_projection(t);}));
 std::puts("Pinned upstream world native entry with actual LLW3 relay / two Client instances: standing-to-seat-to-standing stable identity; car class stable token; exact generation replacement and absence retire token PASS");
}
