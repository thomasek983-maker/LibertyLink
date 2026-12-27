// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_host_world.h"
#include <cassert>
#include <cstdio>
using namespace llmp_native;using namespace std::chrono_literals;
int main(){const auto now=Clock::now();HostSeatRoster r{};HostSeatPart p{9,2,7,10,0,1,{{100,1,0x123456u,0}}};assert(accept_host_seat_part(r,p,now)&&r.complete()&&r.seen==now);assert(!accept_host_seat_part(r,p,now+100ms)&&r.seen==now);auto conflict=p;conflict.seats[0].model++;assert(!accept_host_seat_part(r,conflict,now+120ms)&&!r.complete());assert(!accept_host_seat_part(r,p,now+140ms));
 p.commit=11;assert(accept_host_seat_part(r,p,now+150ms));p.commit=10;assert(!accept_host_seat_part(r,p,now+160ms)&&r.commit==11);
 p.commit=12;p.seats.push_back({101,1,0x123456u,0});assert(!accept_host_seat_part(r,p,now+180ms)&&!r.complete());assert(host_seat_upload(2,9,7,12,p.seats).empty());
 EntityPoolCut before;before.failure=PoolFailure::None;before.pool=0x10000;before.objects=0x20000;before.flags=0x30000;before.count=8;before.entry=0x100;before.handles={0x101};auto after=before;after.handles.push_back(0x201);assert(driver_birth_matches(before,after,0x201));assert(!driver_birth_matches(after,after,0x201));assert(!driver_birth_matches(before,after,0xffffffffu));after.pool++;assert(!driver_birth_matches(before,after,0x201));
 std::puts("Roster conflict/duplicate replay and exact new driver generation PASS");}
