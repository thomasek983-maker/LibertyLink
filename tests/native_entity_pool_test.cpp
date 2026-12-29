// SPDX-License-Identifier: GPL-3.0-only
// Pool enumeration and LLW2 cut policy against synthetic engine memory. No game.
#include "../game-adapters/liberty-pro-max/llmp_host_world.h"
#include <cassert>
#include <cstdio>
#include <map>
using namespace llmp_native;
struct Memory {
 std::map<uint32_t,uint8_t> bytes;
 void put32(uint32_t at,uint32_t v){for(int i=0;i<4;++i)bytes[at+i]=uint8_t(v>>(8*i));}
 bool read(uint32_t at,uint8_t* out,uint32_t n)const{for(uint32_t i=0;i<n;++i){auto it=bytes.find(at+i);if(it==bytes.end())return false;out[i]=it->second;}return true;}
};
// var -> pool header; slots: 0x80 bit free, low 7 bits generation.
struct Pool {
 Memory mem;uint32_t var=0x01000000,header=0x02000000,objects=0x03000000,flags=0x04000000,count=16,entry=0x800;
 std::vector<uint8_t> slots=std::vector<uint8_t>(16,0x81);uint32_t used_override=0xffffffffu;
 void sync(){mem.put32(var,header);mem.put32(header,objects);mem.put32(header+4,flags);mem.put32(header+8,count);mem.put32(header+12,entry);mem.put32(header+16,0);
  uint32_t used=0;for(uint32_t i=0;i<count;++i){mem.bytes[flags+i]=slots[i];if(!(slots[i]&0x80))++used;}mem.put32(header+20,used_override!=0xffffffffu?used_override:used);}
 uint32_t live(uint32_t slot,uint8_t gen){slots[slot]=gen;sync();return slot<<8|gen;}
 void free(uint32_t slot){slots[slot]=uint8_t(0x80|(slots[slot]&0x7f));sync();}
};
int main(){
 Pool p;p.sync();
 auto read=[&](uint32_t a,uint8_t* o,uint32_t n){return p.mem.read(a,o,n);};
 auto all=[](uint32_t){return true;};
 EntityPoolReader reader(p.var);
 // Empty is not complete until something outside the pool vouches for it.
 auto c=reader.enumerate(read,all,{});assert(c.failure==PoolFailure::WitnessUnseen&&c.handles.empty());
 const auto me=p.live(3,5),a=p.live(7,1),b=p.live(12,0x7f);
 c=reader.enumerate(read,all,{me});assert(c.complete()&&(c.handles==std::vector<uint32_t>{me,a,b}));
 // The witness carries over for the same allocation; later frames need none.
 c=reader.enumerate(read,all,{});assert(c.complete());assert(reader.unchanged(read,c));
 // A handle the engine itself does not know must stop the cut.
 c=reader.enumerate(read,[&](uint32_t h){return h!=a;},{});assert(c.failure==PoolFailure::Existence&&c.handles.empty());
 // An independent handle missing from the pool means wrong address/layout.
 c=reader.enumerate(read,all,{0x0900|3});assert(c.failure==PoolFailure::WitnessMissing);
 c=reader.enumerate(read,all,{});assert(c.failure==PoolFailure::WitnessUnseen);
 c=reader.enumerate(read,all,{me});assert(c.complete());
 // Counter disagreement, invalid generation, implausible header, unreadable.
 p.used_override=2;p.sync();assert(reader.enumerate(read,all,{me}).failure==PoolFailure::UsedCount);p.used_override=0xffffffffu;p.sync();
 p.slots[9]=0;p.sync();assert(reader.enumerate(read,all,{me}).failure==PoolFailure::Generation);p.slots[9]=0x81;p.sync();
 p.entry=3;p.sync();assert(reader.enumerate(read,all,{me}).failure==PoolFailure::Header);p.entry=0x800;p.sync();
 p.count=5000;p.mem.put32(p.header+8,5000);assert(reader.enumerate(read,all,{me}).failure==PoolFailure::Header);p.count=16;p.sync();
 p.mem.bytes.erase(p.flags+15);assert(reader.enumerate(read,all,{me}).failure==PoolFailure::Memory);p.sync();
 p.mem.put32(p.var,0);assert(reader.enumerate(read,all,{me}).failure==PoolFailure::NoPool);p.sync();
 assert(EntityPoolReader(0).enumerate(read,all,{me}).failure==PoolFailure::Memory);
 // A slot freed or reused between read and recheck.
 c=reader.enumerate(read,all,{me});assert(c.complete());p.free(7);assert(!reader.unchanged(read,c));
 c=reader.enumerate(read,all,{me});assert(c.complete()&&!c.contains(a));p.live(7,2);assert(!reader.unchanged(read,c));
 // A new pool allocation (other header) is a different pool: witness again.
 c=reader.enumerate(read,all,{me});assert(c.complete());p.header=0x05000000;p.sync();
 assert(reader.enumerate(read,all,{}).failure==PoolFailure::WitnessUnseen);assert(reader.enumerate(read,all,{me}).complete());
 // No game native before the witness holds: an unwitnessed or contradicted
 // pool never reaches DOES_*_EXIST with an arbitrary handle.
 {EntityPoolReader fresh(p.var);unsigned natives=0;auto counting=[&](uint32_t){++natives;return true;};
  assert(fresh.enumerate(read,counting,{}).failure==PoolFailure::WitnessUnseen&&natives==0);
  assert(fresh.enumerate(read,counting,{0x0A00|9}).failure==PoolFailure::WitnessMissing&&natives==0);
  p.used_override=1;p.sync();assert(fresh.enumerate(read,counting,{me}).failure==PoolFailure::UsedCount&&natives==0);p.used_override=0xffffffffu;p.sync();
  assert(fresh.enumerate(read,counting,{me}).complete()&&natives>0);}
 // Same pool and flag pointers but another object base, stride or capacity is
 // another layout: the earlier witness does not carry over.
 for(int change=0;change<3;++change){
  EntityPoolReader r(p.var);assert(r.enumerate(read,all,{me}).complete());
  if(change==0)p.objects=0x06000000;else if(change==1)p.entry=0x900;else{p.count=20;p.slots.resize(20,0x81);}
  p.sync();unsigned natives=0;
  assert(r.enumerate(read,[&](uint32_t){++natives;return true;},{}).failure==PoolFailure::WitnessUnseen&&natives==0);
  assert(r.enumerate(read,all,{me}).complete());
  p.objects=0x03000000;p.entry=0x800;p.count=16;p.slots.resize(16);p.sync();
 }
 // An object range that would wrap the 32-bit space is not a pool.
 p.objects=0xfffff000u;p.sync();assert(reader.enumerate(read,all,{me}).failure==PoolFailure::Header);p.objects=0x03000000;p.sync();
 // An empty before-cut is only allocation evidence after a newly returned
 // native handle is proved in the same layout. A pre-existing same handle
 // is never a birth, even if its model and pose happen to match.
 {Pool v;v.sync();auto vread=[&](uint32_t x,uint8_t* out,uint32_t n){return v.mem.read(x,out,n);};
  EntityPoolReader vr(v.var);AmbientVehicleAllocations registry;const auto t=Clock::now();
  const auto empty=vr.allocation_cut(vread);assert(empty.complete()&&empty.handles.empty());
  assert(vr.memory_cut(vread,0).failure==PoolFailure::WitnessMissing);
  const auto original=v.live(2,7);auto current=vr.memory_cut(vread,original);assert(current.complete());
  assert(registry.birth(1,original,123,empty,current,t));
  assert(!registry.birth(2,original,123,current,current,t));
  registry.uncertain_birth(2,original,current,current);assert(registry.blocked(2)&&registry.model(original)==123);
  assert(registry.verify(original,123,current,t+std::chrono::milliseconds(100)));
  // A different network record intentionally readmitted on the same live
  // generation replaces its record identity (never creates another car).
  assert(registry.rebind(original,3,123,current,t+std::chrono::milliseconds(150)));
  assert(!registry.blocked(1)&&registry.blocked(3)&&registry.blocked(2));
  assert(!registry.verify(original,123,current,t+std::chrono::milliseconds(500)));
  assert(!registry.verify(original,123,current,t+std::chrono::milliseconds(501)));
  assert(registry.blocked(3));v.free(2);auto absent=vr.allocation_cut(vread);registry.prune(absent);
  assert(!registry.blocked(2)&&!registry.blocked(3)&&!registry.model(original));
  const auto next=v.live(2,8);auto after=vr.memory_cut(vread,next);assert(registry.birth(4,next,123,absent,after,t+std::chrono::milliseconds(600)));
  v.header=0x06000000;v.sync();const auto replaced=vr.memory_cut(vread,next);assert(!registry.verify(next,123,replaced,t+std::chrono::milliseconds(650)));
  registry.prune(replaced);assert(!registry.blocked(4));
 }
 // Deliberate counterexample: observationally identical pool cuts cannot
 // prove a continuous local driver lifetime across an unobserved interval.
 // This is a hypothetical nonzero seven-bit allocator, NOT GTA timing or ABI.
 {Pool q;q.count=2;q.slots.resize(2);q.sync();
  auto read_q=[&](uint32_t x,uint8_t* out,uint32_t len){return q.mem.read(x,out,len);};
  EntityPoolReader qr(q.var);DriverSeatPublisher publisher;
  uint32_t h=q.live(1,7);assert(h==0x107);const auto original=qr.memory_cut(read_q,h);assert(original.complete());
  auto seat_map=[&](){return publisher.observe_verified([&](){return DriverSeatSource{h,1,3};},[](uint32_t,unsigned){return false;});};
  const auto serial=publisher.enter(h,1);const auto first=seat_map();assert(valid_driver_seat_map(first)&&first.serial==serial);
  unsigned gen=7;unsigned hidden=0;
  for(unsigned i=0;i<127;++i){q.free(1);gen=gen%127+1;h=q.live(1,uint8_t(gen));++hidden;}
  const auto repeated=qr.memory_cut(read_q,h);const auto repeated_serial=publisher.enter(h,1);const auto second=seat_map();
  // The repeated observation proves membership now, not continuity: a
  // detector based only on these fields sees exactly the unchanged history.
  assert(hidden==127&&h==0x107&&repeated.complete()&&qr.unchanged(read_q,original));
  assert(original.handles==repeated.handles&&original.slots==repeated.slots&&EntityPoolReader::identity(original)==EntityPoolReader::identity(repeated));
  assert(repeated_serial==serial&&second.serial==first.serial&&second.kind==first.kind&&second.count==first.count&&second.blocked==first.blocked);
  // Control: visible generation change and observed no-driver gap rotate.
  q.free(1);h=q.live(1,8);assert(!qr.unchanged(read_q,original));
  const auto visible=publisher.enter(h,1);assert(visible!=serial&&seat_map().serial==visible);
  assert(publisher.enter(0,0)==0);const auto reentry=publisher.enter(h,1);assert(reentry!=visible&&seat_map().serial==reentry);
  std::puts("Local donor lifetime boundary: hidden synthetic wrap indistinguishable; observed generation and driver gap controls PASS");
 }
 for(auto f:{PoolFailure::None,PoolFailure::Changed})assert(pool_failure_name(f)[0]);
 std::puts("Engine pool enumeration: completeness, witness, generation, recheck and fail-closed cases PASS");
}
