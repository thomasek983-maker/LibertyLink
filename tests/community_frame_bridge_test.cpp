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
    FrameMailbox stalled;
    safe.position={1,2,3};
    assert(stalled.offer(safe,t));auto stale=stalled.take(t);assert(stale);
    assert(!stalled.can_send(*stale,t+251ms));
    assert(!stalled.publish(*stale,data,t+500ms)); // no new native frames
    assert(!stalled.try_snapshot(out,t+501ms));
    FrameMailbox fresh;
    assert(fresh.offer(safe,t));auto request=fresh.take(t);assert(request);
    assert(fresh.offer(safe,t+200ms));
    assert(fresh.publish(*request,data,t+220ms));
    FrameMailbox::Moment captured{};
    assert(fresh.try_snapshot(out,t+221ms,&captured)&&captured==t);
    assert(!fresh.publish(*request,data,t+222ms)); // one response per capture
    // A recent response cannot extend the age of the original request.
    assert(fresh.offer(safe,t+740ms));
    assert(!fresh.try_snapshot(out,t+751ms));
    fresh.suspend();assert(!fresh.can_send(*request,t+752ms));
}
