// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Read-only enumeration of one engine entity pool (CPool<CPed>/CPool<CVehicle>).
//
// A script area query returns one candidate; it can never prove that nothing
// else exists. The engine's own pool can: every live ped/vehicle occupies
// exactly one slot, and a script handle is (slot << 8 | generation byte).
// Nothing here trusts an address or a layout by itself. A cut is complete only
// if the engine's independent facts agree in the same script frame:
//   1. the header is plausible and its used counter equals the live slots,
//   2. handles obtained WITHOUT the pool (local player, own/closest car) are
//      members of it, and one was seen for this exact pool layout,
//   3. only then: the game's own DOES_*_EXIST accepts every enumerated handle,
//   4. header and slot bytes are unchanged after all entities were read.
// Any disagreement yields no cut (never an empty one). No entity memory is
// read, nothing is ever written, and no native is called before 1 and 2 hold.
#include <algorithm>
#include <cstdint>
#include <vector>
namespace llmp_native {
// Addresses are per exact executable; never carry one over to another build.
struct EntityPoolAddresses {uint32_t peds=0,vehicles=0;};
// GTAIV.exe 1.0.8.0 (image base 0x400000), the build pinned for the Mac port.
// Vehicles: used by pinned liberty-pro-max itself (vehicles_misc.cpp,
// rt_lights.cpp). Peds: IV-SDK CPools.h, 1.0.8.0 column (0x14CB03C + base),
// whose vehicle entry equals the pinned port's address.
inline constexpr EntityPoolAddresses entity_pools_1080{0x018CB03Cu,0x01252CD0u};
// GTAIV.exe 1.2.0.59 (image base 0x400000, relocated by the caller).
// Peds: pinned iv-coop player_slots.cpp. Vehicles: GrandCoopIV ivmem.py and
// IV-SDK .NET 12059.ini agree. Both still have to pass every check above.
inline constexpr EntityPoolAddresses entity_pools_12059{0x018B6F1Cu,0x012E22A4u};

enum class PoolFailure:uint8_t {None,Memory,NoPool,Header,UsedCount,Generation,Existence,WitnessMissing,WitnessUnseen,Changed};
inline const char* pool_failure_name(PoolFailure f){
 switch(f){case PoolFailure::None:return "none";case PoolFailure::Memory:return "memory unreadable";case PoolFailure::NoPool:return "pool not created";
 case PoolFailure::Header:return "implausible header";case PoolFailure::UsedCount:return "used counter differs from live slots";
 case PoolFailure::Generation:return "invalid slot generation";case PoolFailure::Existence:return "game rejects an enumerated handle";
 case PoolFailure::WitnessMissing:return "known entity absent from pool";case PoolFailure::WitnessUnseen:return "no independent witness yet";
 case PoolFailure::Changed:return "pool changed during read";}return "unknown";
}
struct EntityPoolCut {
 PoolFailure failure=PoolFailure::NoPool;
 std::vector<uint32_t> handles;
 // Retained only for the unchanged-after-read check.
 uint32_t pool=0,objects=0,flags=0,count=0,entry=0,used=0;std::vector<uint8_t> slots;
 bool complete()const{return failure==PoolFailure::None;}
 bool contains(uint32_t h)const{return std::binary_search(handles.begin(),handles.end(),h);}
};
// Threading: both adapters run this, and every native the cut uses, inside one
// tick of the game's main script thread (the WAIT hook). Script entity creation
// and population streaming/deletion run on that same main thread between
// script ticks, so slots cannot be freed or reused between the slot read and
// the existence natives of one call. The existence natives themselves check
// the slot's generation byte, and are only given in-range handles. The
// unchanged() recheck is a second, independent guard, not the primary one.
struct EntityPoolLayout {
 uint32_t pool=0,objects=0,flags=0,count=0,entry=0;
 friend bool operator==(const EntityPoolLayout&,const EntityPoolLayout&)=default;
};
// A witness (an entity handle obtained without the pool) vouches only for the
// exact allocation and layout it was seen in.
class EntityPoolReader {
 uint32_t variable_=0;EntityPoolLayout witnessed_{};
 static constexpr uint32_t max_slots=1024,min_entry=0x100,max_entry=0x10000,header_size=24;
 template<class Read> static bool word(Read& read,uint32_t at,uint32_t& out){
  uint8_t b[4]{};if(!read(at,b,uint32_t(4)))return false;
  out=uint32_t(b[0])|uint32_t(b[1])<<8|uint32_t(b[2])<<16|uint32_t(b[3])<<24;return true;
 }
 template<class Read> static PoolFailure load(Read& read,uint32_t variable,EntityPoolCut& c){
  if(!variable||!word(read,variable,c.pool))return PoolFailure::Memory;
  if(!c.pool)return PoolFailure::NoPool;
  if(c.pool<0x10000u||(c.pool&3u)||c.pool>0xffffffffu-header_size)return PoolFailure::Header;
  uint32_t* fields[]={&c.objects,&c.flags,&c.count,&c.entry};
  for(uint32_t i=0;i<4;++i)if(!word(read,c.pool+4*i,*fields[i]))return PoolFailure::Memory;
  if(!word(read,c.pool+0x14,c.used))return PoolFailure::Memory;
  if(c.objects<0x10000u||c.flags<0x10000u||!c.count||c.count>max_slots||c.entry<min_entry||c.entry>max_entry||(c.entry&3u)||c.used>c.count||c.flags>0xffffffffu-c.count||
     uint64_t(c.objects)+uint64_t(c.count)*c.entry>0x100000000ull)return PoolFailure::Header;
  c.slots.assign(c.count,0);return read(c.flags,c.slots.data(),c.count)?PoolFailure::None:PoolFailure::Memory;
 }
 static EntityPoolLayout layout(const EntityPoolCut& c){return {c.pool,c.objects,c.flags,c.count,c.entry};}
public:
 // The publisher reserves this same finite upper bound before starting a
 // fresh enumeration/recheck pass; never duplicate the reader's limit.
 static constexpr uint32_t slot_limit(){return max_slots;}
 explicit EntityPoolReader(uint32_t variable=0):variable_(variable){}
 // Read-only membership for a newly allocated guest ped. This does not claim
 // all slots pass native existence: caller validates only the independently
 // returned local witness and target, and rechecks the full cut afterwards.
 // Unwitnessed before-allocation cut, usable only as one half of a birth
 // proof paired with the independently returned, native-validated new handle.
 template<class Read> EntityPoolCut allocation_cut(Read read)const{
  EntityPoolCut c;c.failure=load(read,variable_,c);if(!c.complete())return c;
  const auto fail=[&](PoolFailure f){c.failure=f;c.handles.clear();return c;};
  for(uint32_t slot=0;slot<c.count;++slot){const uint8_t flag=c.slots[slot];if(flag&0x80)continue;if(!flag)return fail(PoolFailure::Generation);c.handles.push_back(slot<<8|flag);}
  if(c.handles.size()!=c.used)return fail(PoolFailure::UsedCount);
  return c;
 }
 template<class Read> EntityPoolCut memory_cut(Read read,uint32_t witness)const{
  auto c=allocation_cut(read);if(c.complete()&&(!witness||witness==0xffffffffu||!c.contains(witness))){c.failure=PoolFailure::WitnessMissing;c.handles.clear();}
  return c;
 }
 static EntityPoolLayout identity(const EntityPoolCut& c){return c.complete()?layout(c):EntityPoolLayout{};}
 // read(address,destination,size)->bool; exists(handle)->bool is the game's
 // native. Witnesses are nonzero handles from other natives. Order: header,
 // slots, used count and witness membership come from memory alone; the
 // existence native is called only after all of them hold.
 template<class Read,class Exists>
 EntityPoolCut enumerate(Read read,Exists exists,const std::vector<uint32_t>& witnesses){
  EntityPoolCut c;c.failure=load(read,variable_,c);if(!c.complete())return c;
  const auto fail=[&](PoolFailure f){c.failure=f;c.handles.clear();return c;};
  for(uint32_t slot=0;slot<c.count;++slot){
   const uint8_t flag=c.slots[slot];if(flag&0x80)continue;
   if(!flag)return fail(PoolFailure::Generation);
   c.handles.push_back(slot<<8|flag); // ascending by construction
  }
  if(c.handles.size()!=c.used)return fail(PoolFailure::UsedCount);
  bool seen=false;
  for(uint32_t h:witnesses)if(h&&h!=0xffffffffu){if(!c.contains(h)){witnessed_={};return fail(PoolFailure::WitnessMissing);}seen=true;}
  if(seen)witnessed_=layout(c);
  if(!(witnessed_==layout(c))||!witnessed_.pool)return fail(PoolFailure::WitnessUnseen);
  for(uint32_t h:c.handles)if(!exists(h))return fail(PoolFailure::Existence);
  return c;
 }
 template<class Read> bool unchanged(Read read,const EntityPoolCut& c)const{
  EntityPoolCut again;return c.complete()&&load(read,variable_,again)==PoolFailure::None&&layout(again)==layout(c)&&again.used==c.used&&again.slots==c.slots;
 }
};
}
