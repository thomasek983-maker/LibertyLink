// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <map>
using namespace llmp_native;using namespace std::chrono_literals;
#ifdef LEGACY_CONTROL
// For the unmodified parent header: it lacks the source-cut observer entirely.
struct LegacySource {uint64_t self=0,inc=0,host=0;uint32_t epoch=0;std::optional<std::vector<uint64_t>> members;std::vector<uint64_t> current;};
using TestSource=LegacySource;
#else
using TestSource=AmbientPedSource;
#endif
struct Harness {
 Clock::time_point now=Clock::now();AmbientPedVisuals visual;TestSource source{2,3,1,1};
 EntityPoolCut base;std::map<uint32_t,WorldEntity> owned;uint32_t slot=1;bool readable=true,active=true;unsigned creates=0,moves=0,deletes=0,reads=0;
 Harness(){base.failure=PoolFailure::None;base.pool=0x10000;base.objects=0x20000;base.flags=0x30000;base.count=8;base.entry=0x100;base.handles={0x101};visual.capacity(2);}
 WorldEntity record(uint64_t id){WorldEntity e{};e.id=id;e.owner=1;e.kind=WorldPed;e.op=WorldSpawn;e.flags=world_host_visual_ped;e.model=42;e.x=100+float(id%10);e.y=100;e.z=5;e.seen=now;return e;}
 EntityPoolCut cut(){auto c=base;for(auto& [h,e]:owned)c.handles.push_back(h);return c;}
 AmbientPedProof proof(uint32_t h){++reads;auto it=owned.find(h);if(!readable||it==owned.end())return {};auto& e=it->second;return {EntityPoolReader::identity(base),h,e.model,{e.x,e.y,e.z,0},false};}
 void step(std::vector<WorldEntity> world,std::vector<uint64_t> current={},bool allowed=true,bool bound=true,std::chrono::milliseconds dt=50ms){now+=dt;source.current=current;source.members=bound?std::optional{current}:std::nullopt;
 #ifndef LEGACY_CONTROL
 visual.ped_source(source);
 #else
 visual.members(source.members);
 #endif
 visual.tick(allowed,source.host,world,now,[&](const WorldEntity& e){auto before=cut();auto h=(++slot<<8)|1;owned[h]=e;++creates;AmbientPedWitness w;assert(w.allocate(e.id,before,cut(),proof(h),{e.x,e.y,e.z,e.heading},now));return AmbientPedAllocation{h,false,w};},
 [&](uint32_t h,uint32_t,AmbientPedWitness& w){return w.matches(proof(h),now);},
 [&](uint32_t h,const WorldEntity& e,AmbientFootMotion&,AmbientPedWitness& w){++moves;owned[h]=e;return w.moved(e.id,proof(h),{e.x,e.y,e.z,e.heading},now);},
 [&](uint32_t h,uint32_t model,AmbientPedWitness& w,bool suspend){if(!readable)return AmbientPedRetirement::Hold;if(!owned.count(h)||owned[h].model!=model)return AmbientPedRetirement::Gone;if(!w.matches(proof(h),now))return AmbientPedRetirement::Hold;if(suspend)return AmbientPedRetirement::Resume;if(!active||!w.retirement_due(now))return AmbientPedRetirement::Hold;++deletes;owned.erase(h);return AmbientPedRetirement::Gone;});}
};
int main(){
 {Harness h;auto a=h.record(10),b=h.record(11),c=h.record(12);h.step({a,b},{10,11});assert(h.creates==2&&h.moves==2&&h.visual.stats().live==2);
 const auto first=h.owned.begin()->first; const auto moves=h.moves,reads=h.reads;
 // A relay can repeat the cached record with a recent receive timestamp;
 // source-cut expiry must still hold it without counting it as placed.
 for(int i=0;i<20;++i){a.seen=b.seen=c.seen=h.now;h.step({a,b,c},{},true,false);assert(h.creates==2&&h.moves==moves&&h.deletes==0&&h.visual.stats().live==0&&h.visual.verified_records().empty());}
 assert(h.reads>reads+20&&h.visual.uses(first)&&h.visual.stats().quarantined==0);
 #ifndef LEGACY_CONTROL
 assert(!h.visual.ped_record_current(first,42,{a,b,c},h.now));
 #endif
 // Fresh complete record, same witness: resume rather than allocate.
 a.seen=b.seen=h.now;h.step({a,b},{10,11});assert(h.creates==2&&h.moves==moves+2&&h.visual.stats().live==2&&h.visual.uses(first));
 // Actual withdrawal is immediate, not a held observation.
 b.seen=c.seen=h.now;h.step({b,c},{11,12});assert(h.deletes==1&&h.creates==3&&h.visual.stats().live==2);}
 {Harness h;auto a=h.record(10),b=h.record(11);h.step({a},{10});auto id=h.owned.begin()->first;const auto moves=h.moves;
 // No local script frames. Simulate 127 unseen generation replacements
 // ending at identical observable raw handle/model/coordinates.
 for(unsigned i=0;i<127;++i){h.owned.erase(id);h.owned[(id&~255u)|uint32_t(i==126?1:i+2)]=a;id=(id&~255u)|uint32_t(i==126?1:i+2);}assert(h.owned.size()==1);
 a.seen=h.now+600ms;h.step({a},{},true,false,600ms);assert(h.creates==1&&h.moves==moves&&h.deletes==0&&h.visual.stats().quarantined==1);
 a.seen=b.seen=h.now;h.step({a,b},{10,11});assert(h.creates==2&&h.deletes==0&&h.visual.stats().quarantined==1&&h.visual.stats().live==1);
 h.owned.erase(id);a.seen=b.seen=h.now;h.step({a,b},{10,11});assert(h.creates==3&&h.visual.stats().quarantined==0&&h.visual.stats().live==2);}
 {Harness h;auto a=h.record(10);h.step({a},{10});const auto moves=h.moves;h.readable=false;h.step({a},{},true,false);h.readable=true;
 a.seen=h.now;h.step({a},{10});assert(h.creates==1&&h.moves==moves&&h.deletes==0&&h.visual.stats().quarantined==1);}
 {Harness h;auto a=h.record(10);h.step({a},{10});h.active=false;h.step({a},{},false,false);for(int i=0;i<8;i++)h.step({a},{},false,false);h.active=true;
 a.seen=h.now;h.step({a},{10});assert(h.creates==1&&h.moves==2&&h.deletes==0&&h.visual.stats().live==1);
 // Same host, different verified story epoch cannot resume prior scope.
 h.source.epoch++;a.seen=h.now;h.step({a},{10});assert(h.creates==2&&h.deletes==1&&h.moves==3);}
 {Harness h;auto a=h.record(10);h.step({a},{10});h.active=false;h.step({a},{},false,false);h.active=true;a.seen=h.now+600ms;h.step({a},{10},true,true,600ms);assert(h.creates==1&&h.moves==1&&h.deletes==0&&h.visual.stats().quarantined==1);}
 std::puts("Ped source hold: continuous proof only, stale source no mutation/credit, missing frames and unreadable quarantine, wrap, capacity, pause and epoch PASS");}
