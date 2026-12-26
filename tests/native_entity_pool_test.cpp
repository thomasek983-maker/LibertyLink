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
 for(auto f:{PoolFailure::None,PoolFailure::Changed})assert(pool_failure_name(f)[0]);
 std::puts("Engine pool enumeration: completeness, witness, generation, recheck and fail-closed cases PASS");
}
