// SPDX-License-Identifier: GPL-3.0-only
// Pure receipt-window invariants; no game, socket or native.
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#undef NDEBUG
#include <cassert>
#include <chrono>
#include <iostream>
using namespace llmp_native;using namespace std::chrono_literals;
int main(){
 HeldLeaseReceipts r;const auto t=Clock::time_point{}+10s;Clock::time_point ack{};
 constexpr uint64_t id=1,inc=10;constexpr uint32_t pose=7;
 // Delayed receipt for previous heartbeat while the newest is outstanding.
 r.record(id,inc,pose,1,t);r.record(id,inc,pose,2,t+250ms);
 assert(r.pending(id,inc,pose,t+350ms));
 assert(r.accept(id,inc,pose,1,t+350ms,ack)&&ack==t);
 assert(!r.accept(id,inc,pose,1,t+500ms,ack)&&ack==t);
 assert(!r.accept(id+1,inc,pose,2,t+500ms,ack));
 assert(!r.accept(id,inc+1,pose,2,t+500ms,ack));
 assert(!r.accept(id,inc,pose+1,2,t+500ms,ack));
 assert(r.accept(id,inc,pose,2,t+500ms,ack)&&ack==t+250ms);
 // Reordered older ACK neither moves time backward nor renews receipt-time.
 r.record(id,inc,pose,3,t+500ms);r.record(id,inc,pose,4,t+750ms);
 assert(r.accept(id,inc,pose,4,t+900ms,ack)&&ack==t+750ms);
 assert(!r.accept(id,inc,pose,3,t+950ms,ack)&&ack==t+750ms);
 assert(!r.accept(id,inc,pose,3,t+1s,ack));
 // Strict expiry by request send time; pending can be inspected before last ACK expiry.
 r.record(id,inc,pose,5,t+1s);
 assert(r.pending(id,inc,pose,t+3999ms));
 assert(!r.pending(id,inc,pose,t+4s));
 assert(!r.accept(id,inc,pose,5,t+4s,ack));
 r.record(id,inc,pose,6,t+2s);
 assert(!r.accept(id,inc,pose,6,t+1999ms,ack));
 assert(r.accept(id,inc,pose,6,t+4999ms,ack)&&ack==t+2s);
 // Fresh gameplay pose/session invalidates all pending old receipts.
 r.record(id,inc,pose,7,t+5s);r.clear();
 assert(!r.accept(id,inc,pose,7,t+5100ms,ack));
 assert(!r.pending(id,inc,pose,t+5100ms));
 // Sequence wrap uses exact matching and original stamp, not ordering of uint32.
 r.record(id,inc,pose,0xffffffffu,t+6s);r.record(id,inc,pose,1,t+6250ms);
 assert(r.accept(id,inc,pose,1,t+6500ms,ack)&&ack==t+6250ms);
 assert(!r.accept(id,inc,pose,0xffffffffu,t+6600ms,ack));
 // Bounded slots: overwriting a stale slot never aliases old sequence.
 r.record(id,inc,pose,2,t+7s);r.record(id,inc,pose,18,t+11s);
 assert(!r.accept(id,inc,pose,2,t+11100ms,ack));
 assert(r.accept(id,inc,pose,18,t+11100ms,ack)&&ack==t+11s);
 r.record(id,inc,pose,0,t+12s);assert(!r.accept(id,inc,pose,0,t+12050ms,ack));
 std::cout<<"Lease receipts: delayed/reordered/replayed, source age, expiry, identity/inc/pose invalidation, wrap and bounded slots PASS\n";
}
