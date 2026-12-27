// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
using namespace llmp_native;
int main() {
 const auto now=Clock::now();
 for (const uint32_t kind:{5u,0x9b909c94u,0x9b919c95u}) {
  WorldEntity a{};a.kind=WorldPlayer;a.op=WorldSpawn;a.id=a.owner=42;a.seen=now;
  add_driver_seat_map(a,{kind,41,3,2});
  const Pose namedA{10,10,10,0,kind,42,0,41};
  auto m=driver_seat_map(&a,namedA,now);
  assert(m.kind==kind&&driver_replica_serial(namedA,m)==41);
  assert(!driver_replica_generation_changed(namedA,m,41)&&driver_replica_matches(namedA,41));
  const Pose namedB{11,10,10,0,kind,42,0,42};
  m=driver_seat_map(&a,namedB,now);
  assert(!m.kind);
  assert(driver_replica_generation_changed(namedB,m,41));
  assert(driver_replica_generation_changed(namedB,m,0));
  assert(!driver_replica_generation_changed(namedB,m,42));
  assert(!driver_replica_matches(namedB,41)&&!driver_replica_matches(namedB,0));
  assert(!driver_seat_available(m,0,true));
  assert(driver_replica_serial(namedB,m)==42);
  add_driver_seat_map(a,{kind,42,3,2});
  m=driver_seat_map(&a,namedB,now);
  assert(driver_replica_matches(namedB,42)&&driver_seat_available(m,0,true)&&!driver_seat_available(m,1,true));
  const Pose legacy{10,10,10,0,kind,42,0,0};
  assert(driver_replica_matches(legacy,0));
  m=driver_seat_map(&a,legacy,now);
  assert(!driver_replica_generation_changed(legacy,m,0)); // preserve legacy adoption
  if(kind>0xffff) assert(!m.kind);
 }
 std::puts("LLV2 generation before metadata, old replica rejected, current exact seat, legacy fallback PASS");
}
