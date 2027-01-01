#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the actual Mac world-vehicle admission expression, never the game.
The old frame has no outer gate and this fixture fails with a native-attempt
count; it does not simulate or claim reproduction of the engine SIGBUS.
"""
from pathlib import Path
import os, subprocess, tempfile

root=Path(os.environ.get('LLMP_FIXTURE_ROOT', Path(__file__).resolve().parents[1]))
text=(root/'game-adapters/liberty-pro-max/llmp_native_frame.inc').read_text()
anchor='    constexpr bool mac_guest_world_vehicle_allocator_verified='
if anchor in text:
    gate=text[text.index(anchor):text.index('    if(parked_guest_requested)',text.index(anchor))]
    assert 'if(parked_guest_allowed)\n    if(car_natives)parked_visuals.tick' in text
    assert 'proof.guest=ambient_ped_guest&&parked_guest_allowed;' in text
    assert 'const bool may_take=parked_guest_allowed&&(host_scene_complete||(guest_car_entry_gap&&car_return_ready()));' in text
    invoke='if(parked_guest_allowed&&car_natives)++attempts;'
else:
    # Extract the exact shipped pre-fix tick admission argument.
    start=text.index('if(car_natives)parked_visuals.tick(')+len('if(car_natives)parked_visuals.tick(')
    expression=text[start:text.index(',parked_story.id,',start)]
    gate='const bool parked_guest_allowed='+expression+';'
    invoke='if(parked_guest_allowed&&car_natives)++attempts;'
cpp=r'''
#include "llmp_native_net.h"
#include <cassert>
#include <cstdio>
using namespace llmp_native;
using namespace std::chrono_literals;
enum class MiniAccess{Ready,Unavailable};
static MiniAccess fake_access=MiniAccess::Ready;
MiniAccess LLMPMiniAccess(bool){return fake_access;}
struct FakeScene{bool local=false;bool local_scene()const{return local;}} scene;
FakeScene& fake_scene_camera_observation(){return scene;}
#define scene_camera_observation fake_scene_camera_observation
struct FakeClient{uint64_t id=43;bool ack=true,pending=false;HostStoryState host{};
 std::optional<HostWorldCoverage> cover;
 uint64_t identity()const{return id;}bool connected(Clock::time_point)const{return ack;}
 bool story_transition_pending()const{return pending;}HostStoryState story(Clock::time_point)const{return host;}
 std::optional<HostWorldCoverage> host_world_coverage(Clock::time_point)const{return cover;}} client;
struct{std::string loading;} g;
int main(){const auto now=Clock::now();HostStoryState parked_story{7,9,false,now};
 client.host=parked_story;HostWorldCoverage c{};c.commit=4;c.region.host=7;c.region.epoch=9;client.cover=c;
 bool connected=true,parked_allowed=true,car_natives=true,guest_cleanup_ready=true,participation_ready=true;
 unsigned guest_interior=0,attempts=0;
 auto frame=[&](){
''' +gate+'\n'+invoke+r'''
 };
 // Completely normal frame, and the old bug's acknowledged fresh world even
 // after the engine enters loading or reconnects (a stale per-frame sample).
 frame();g.loading="loading";frame();g.loading.clear();guest_cleanup_ready=false;frame();guest_cleanup_ready=true;
 guest_interior=1;frame();guest_interior=0;client.pending=true;frame();client.pending=false;
 client.ack=false;frame();client.ack=true;client.host.epoch=10;frame();client.host=parked_story;
 client.cover.reset();frame();client.cover=c;fake_access=MiniAccess::Unavailable;frame();fake_access=MiniAccess::Ready;
 scene.local=true;frame();scene.local=false;client.host.active=true;frame();client.host=parked_story;
 client.host.seen=now-800ms;frame();client.host=parked_story;frame();
 std::printf("ambient native allocation-attempt callbacks: %u (expected zero)\n",attempts);
 assert(ambient_vehicle_host_allowed(true,7,parked_story));
 assert(ambient_vehicle_guest_allowed(true,43,parked_story)); // shared/ped policy unchanged
 return attempts?1:0;}
'''
with tempfile.TemporaryDirectory(prefix='mac-crash-gate-') as name:
 d=Path(name);s=d/'test.cpp';exe=d/'test';s.write_text(cpp)
 subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-I',str(root/'game-adapters/liberty-pro-max'),str(s),'-o',str(exe)],check=True)
 raise SystemExit(subprocess.run([str(exe)]).returncode)
