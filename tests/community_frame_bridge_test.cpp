// SPDX-License-Identifier: GPL-3.0-only
#include "../game-client/community_frame_bridge.h"
#include <cassert>
int main(){
    using namespace llct1;
    using namespace std::chrono_literals;
    FrameMailbox mb;
    auto t=FrameMailbox::Clock::now();
    FrameInput safe{true,true,true,true,{1,2,3}};
    auto unsafe=safe;unsafe.profile_verified=false;
    Snapshot data{};data.count=1;data.samples[0]={1,1,{4,5,6}};
    Snapshot out{};
    assert(!mb.offer(unsafe,t));
    assert(!mb.take(t));
    assert(mb.offer(safe,t));
    auto first=mb.take(t);assert(first&&first->position.x==1);
    // New input replaces stale unsent poses, never a queue of game frames.
    safe.position.x=2;assert(mb.offer(safe,t+1ms));
    safe.position.x=3;assert(mb.offer(safe,t+2ms));
    auto latest=mb.take(t+3ms);assert(latest&&latest->position.x==3);
    assert(mb.publish(*latest,data,t+5ms));
    assert(mb.try_snapshot(out,t+5ms)&&out.count==1&&out.samples[0].pose.x==4);
    assert(!mb.try_snapshot(out,t+800ms));
    mb.suspend();
    assert(!mb.try_snapshot(out,t+6ms));
    assert(!mb.publish(*first,data,t+7ms));
    assert(mb.offer(safe,t+8ms));
    assert(!mb.publish(*latest,data,t+9ms));
    assert(!mb.take(t+500ms));
    assert(mb.offer(safe,t+501ms));
    auto third=mb.take(t+502ms);assert(third);
    assert(!mb.publish(*third,data,t+1700ms));
    unsafe=safe;unsafe.free_roam=false;
    assert(!mb.offer(unsafe,t+1701ms));
    assert(!mb.try_snapshot(out,t+1702ms));
}
