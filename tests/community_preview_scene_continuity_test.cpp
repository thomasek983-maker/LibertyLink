// SPDX-License-Identifier: GPL-3.0-only
// Actual preview client + mailbox, fake frames, no network/engine/mutation.
#include "../game-adapters/liberty-pro-max/llmp_community_preview.h"
#include <cassert>
#include <cstdio>
using namespace llmp_community;using namespace std::chrono_literals;
int main(){
 FrameMailbox box;PreviewClient client(box,"",0);
 auto t=Clock::now()-5s;
 const SceneWitness foot{77,0,0,SceneRole::OutsideCar};
 const SceneWitness passenger{77,41,20,SceneRole::OtherDriver};
 const SceneWitness otherDriver{77,41,21,SceneRole::OtherDriver};
 const SceneWitness driver{77,41,77,SceneRole::LocalDriver};
 const SceneWitness otherCar{77,42,21,SceneRole::OtherDriver};
 auto frame=[&](SceneWitness scene){t+=8ms;return client.frame(PreviewClient::Observation{{10,20,5},scene},t);};
 auto steady=[&](SceneWitness scene){for(int i=0;i<122;++i)frame(scene);assert(client.qualification());};
 steady(foot);auto first=client.qualification();assert(first&&client.still_qualified(*first));
 // Delayed greeting must not claim the old scene after the same ped enters
 // a different vehicle or seat; requalification cannot revive stale witness.
 frame(passenger);assert(!client.still_qualified(*first)&&!client.qualification());steady(passenger);
 auto second=client.qualification();assert(second&&second->scene!=first->scene&&second->ped==first->ped);
 assert(box.begin(1));steady(passenger);auto capture=box.take(t);assert(capture&&capture->scene==passenger);
 Snapshot reply{};assert(box.publish(*capture,reply,t));assert(box.peers(t));
 frame(otherDriver);assert(!box.capture_current(*capture,t)&&!box.can_send(*capture,t)&&!box.publish(*capture,reply,t)&&!box.peers(t));
 assert(!client.still_qualified(*second)&&!client.qualification());steady(otherDriver);
 const auto next=box.take(t);assert(next&&next->scene==otherDriver&&next->epoch!=capture->epoch);
 assert(!box.publish(*capture,reply,t));assert(box.publish(*next,reply,t));
 frame(driver);assert(!box.publish(*next,reply,t)&&!box.peers(t));steady(driver);
 const auto driving=box.take(t);assert(driving&&driving->scene==driver);
 frame(otherCar);assert(!box.publish(*driving,reply,t));steady(otherCar);
 auto ro=client.qualification();assert(ro);
 SceneWitness unknown{77,42,0,SceneRole::OtherDriver};
 frame(unknown);assert(!client.still_qualified(*ro)&&!box.peers(t));steady(foot);
 auto q=client.qualification();assert(q);
 client.frame(PreviewClient::Observation{{10,20,5},foot},t-1ms);assert(!client.still_qualified(*q)&&!box.peers(t));
 client.frame(PreviewClient::Observation{{10,20,5},foot},t);assert(!client.qualification()); // no lowered high-water
 steady(foot);auto oldPed=client.qualification();assert(oldPed);frame({78,0,0,SceneRole::OutsideCar});
 assert(!client.still_qualified(*oldPed));steady({78,0,0,SceneRole::OutsideCar});
 assert(client.qualification()->ped!=oldPed->ped);
 client.request_stop();assert(!client.qualification());
 std::puts("Mac preview full scene witness: late admission and delayed seat/driver/car/ped responses refused; requalify 120 frames, timestamp high-water and cancellation PASS");
}
