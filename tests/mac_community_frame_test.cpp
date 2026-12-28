// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_community_frame.h"
#include <cassert>
#include <iostream>
using namespace llmp_community;
using namespace std::chrono_literals;
// Compile and exercise the exact source included into the pinned trainer
// with synthetic read-only native functions; forbidden writes are not defined.
#include <bit>
#include <initializer_list>
#include <limits>
struct Ctx{};
static Ctx ctx;static Ctx* g_c=&ctx;
static std::array<uint32_t,7> out{};
static bool mission=false,dead=false,paused=false,indoor=false,missing=false;
static bool playing=true,control=true,inCar=false,changeDuringRead=false;
static uint32_t ped=123,car=456,driver=123;
enum:uint32_t {GET_PLAYER_ID=1,CONVERT_INT_TO_PLAYERINDEX,GET_PLAYER_CHAR};
namespace natives { bool Find(Ctx&,uint32_t){return !missing;} }
static uint32_t Out(int i){return uint32_t(i);}
static uint32_t OutVal(int i){return out.at(i);}
static void Wr32(uint32_t i,uint32_t v){out.at(i)=v;}
static float Float(uint32_t x){return std::bit_cast<float>(x);}
static uint32_t N(uint32_t h,std::initializer_list<uint32_t> a){
    switch(h){
    case GET_PLAYER_ID:return 1;
    case CONVERT_INT_TO_PLAYERINDEX:return 1;
    case GET_PLAYER_CHAR:Wr32(*(a.begin()+1),ped);return 0;
    case 0x028227F7u:Wr32(*(a.begin()+1),indoor?1:0);return 0;
    case 0x1B067237u:Wr32(*(a.begin()+1),car);return 0;
    case 0x22457083u:Wr32(*(a.begin()+1),driver);return 0;
    case 0x2B5C06E6u:
        for(int i=1;i<=3;++i)Wr32(*(a.begin()+i),std::bit_cast<uint32_t>(float(i)));
        if(changeDuringRead){driver=999;changeDuringRead=false;}
        return 0;
    default:assert(false);return 0;
    }
}
static bool B(uint32_t h,std::initializer_list<uint32_t>){
    switch(h){
    case 0x2BC64736u:return mission;
    case 0x59EE3A11u:return paused;
    case 0x46531797u:return true;
    case 0x6A6B4F18u:return dead;
    case 0x08274BA4u:return playing;
    case 0x30CD2F1Fu:return control;
    case 0x71184DA3u:return inCar;
    default:assert(false);return false;
    }
}
#include "../game-adapters/liberty-pro-max/llmp_community_frame.inc"

static const SceneWitness outside{123,0,0,SceneRole::OutsideCar};
static const SceneWitness driving{123,456,123,SceneRole::LocalDriver};
static const SceneWitness passenger{123,456,999,SceneRole::OtherDriver};
static Clock::time_point qualify(FrameMailbox& m,Clock::time_point start,SceneWitness scene){
    for(unsigned i=0;i<120;++i)assert(!m.frame({1,2,3},start+i*1ms,scene));
    const auto now=start+120ms;
    assert(m.frame({1,2,3},now,scene));return now;
}
static std::optional<Capture> qualify_native(FrameMailbox& hook){
    // Exact hook uses the actual steady clock. Portable synthetic frames use
    // deterministic timestamps above; here spin up to the fixture deadline.
    const auto until=Clock::now()+2s;
    for(unsigned i=0;i<120;++i)LLMPCommunityFrame();
    if(auto capt=hook.take(Clock::now()))return capt; // one qualifying frame may have preceded this helper
    while(Clock::now()<until){
        LLMPCommunityFrame();
        if(auto capt=hook.take(Clock::now()))return capt;
    }
    return {};
}
int main(){
    FrameMailbox m;
    const auto start=Clock::now();
    assert(!m.frame({1,2,3},start,outside));
    assert(!m.begin(0));assert(m.begin(1));assert(!m.begin(1));
    auto now=qualify(m,start,outside);
    const auto first=m.take(now+1ms);assert(first&&m.can_send(*first,now+1ms));assert(!m.take(now));
    assert(first->scene==outside);
    Snapshot response{};response.count=1;response.rows[0]={1,1,{4,5,6}};
    assert(m.publish(*first,response,now+20ms));
    assert(!m.publish(*first,response,now+21ms)); // no replay/restamp
    assert(m.peers(now+100ms)->rows[0].position.x==4);
    // Response freshness cannot substitute for ongoing game-frame heartbeat.
    assert(!m.peers(now+251ms));
    assert(!m.can_send(*first,now+251ms));
    assert(!m.capture_current(*first,now+251ms));
    assert(!m.publish(*first,response,now+300ms));
    // After a WAIT gap, the old scene requires all 120 new stable frames.
    const auto resumed=qualify(m,now+301ms,outside);
    auto second=m.take(resumed+1ms);assert(second&&second->epoch!=first->epoch);
    assert(!m.publish(*first,response,resumed+2ms));
    assert(m.publish(*second,response,resumed+3ms));
    // Actual ped/vehicle/driver identity observations change continuity.
    const auto driverNow=qualify(m,resumed+4ms,driving);
    auto third=m.take(driverNow+1ms);assert(third&&third->scene==driving&&third->epoch!=second->epoch);
    assert(!m.can_send(*second,driverNow+1ms));
    const auto passengerNow=qualify(m,driverNow+2ms,passenger);
    auto fourth=m.take(passengerNow+1ms);assert(fourth&&fourth->scene==passenger&&fourth->epoch!=third->epoch);
    assert(!m.publish(*third,response,passengerNow+2ms));
    assert(m.publish(*fourth,response,passengerNow+2ms));
    // A coordinator invalidating asynchronously does not reset a frame-thread
    // counter directly. The next frame notices the epoch and requalifies.
    m.invalidate();assert(!m.can_send(*fourth,passengerNow+3ms));
    const auto afterInvalidate=qualify(m,passengerNow+4ms,passenger);
    auto fifth=m.take(afterInvalidate+1ms);assert(fifth);
    assert(!m.frame({1,2,3},afterInvalidate,passenger)); // duplicate timestamp
    assert(!m.can_send(*fifth,afterInvalidate+1ms));
    assert(!m.frame({1,2,3},afterInvalidate-1ms,passenger)); // clock rollback
    assert(!m.peers(afterInvalidate+1ms));
    const auto afterRollback=qualify(m,afterInvalidate+2ms,passenger);
    auto sixth=m.take(afterRollback+1ms);assert(sixth);
    // An in-flight response may take >250 ms if fresh scene callbacks
    // continue. A heartbeat gap, however, retires the old request.
    for(unsigned i=1;i<=6;++i)assert(m.frame({1,2,3},afterRollback+i*100ms,passenger));
    assert(m.capture_current(*sixth,afterRollback+601ms));
    assert(!m.can_send(*sixth,afterRollback+601ms));
    assert(m.publish(*sixth,response,afterRollback+601ms));
    assert(m.peers(afterRollback+602ms));
    assert(!m.peers(afterRollback+851ms));
    m.end();assert(!m.peers(afterRollback+603ms));assert(!m.can_send(*sixth,afterRollback+604ms));
    assert(m.begin(2));assert(!m.begin(3));assert(!m.end(1));
    m.revoke(1);assert(m.admitted());
    assert(!m.frame({std::numeric_limits<float>::quiet_NaN(),0,0},afterRollback+700ms,outside));
    assert(!m.frame({1,2,3},afterRollback+701ms,SceneWitness{}));
    m.revoke(2);assert(!m.admitted());assert(m.end(2));assert(m.begin(3));
    m.revoke(2);assert(m.admitted());assert(m.end(3));
    // Generation identity is pinned before a capture; legacy and new
    // snapshots cannot cross admissions or switch modes within a mailbox.
    PeerKey self{},peer{};self.epoch[0]=1;self.generation=1;
    peer.epoch=self.epoch;peer.generation=(1ull<<40)+2;
    assert(m.begin(4,self));
    now=qualify(m,afterRollback+900ms,outside);
    auto gen=m.take(now+1ms);assert(gen);
    Snapshot generated{};generated.self=self;generated.count=1;
    generated.rows[0]={0,1,{7,2,3},peer};
    assert(m.publish(*gen,generated,now+2ms));
    assert(m.peers(now+3ms)->rows[0].key==peer);
    // Scene evidence is bound to the exact live capture and expires with it.
    assert(!m.publish_scene(*gen,{2,480,0},now+3ms));
    assert(m.publish_scene(*gen,{2,481,0},now+3ms));
    assert(m.dedicated_scene(now+4ms)->tick==2);
    assert(!m.publish_scene(*gen,{4,482,0},now+5ms));
    assert(!m.dedicated_scene(now+251ms));

    assert(!m.publish(*gen,response,now+4ms)); // legacy downgrade
    auto bad=generated;bad.self.generation=3;
    assert(!m.publish(*gen,bad,now+4ms));
    bad=generated;bad.rows[0].key=self;
    assert(!m.publish(*gen,bad,now+4ms));
    bad=generated;bad.rows[0].key.epoch[0]=2;
    assert(!m.publish(*gen,bad,now+4ms));
    assert(m.end(4));assert(!m.dedicated_scene(now+5ms));assert(m.begin(5,self));assert(!m.publish(*gen,generated,now+5ms));assert(m.end(5));

    auto& hook=mailbox();assert(hook.begin(1));
    auto native=qualify_native(hook);assert(native&&native->position.x==1&&native->position.z==3&&native->scene==outside);
    inCar=true;LLMPCommunityFrame();assert(!hook.can_send(*native,Clock::now()));
    native=qualify_native(hook);assert(native&&native->scene==driving);
    // Driver identity changes DURING coordinate read, not a coherent sample.
    changeDuringRead=true;LLMPCommunityFrame();assert(!hook.can_send(*native,Clock::now()));
    native=qualify_native(hook);assert(native&&native->scene==passenger);
    driver=0;LLMPCommunityFrame();assert(!hook.take(Clock::now()));driver=999;
    inCar=false;LLMPCommunityFrame();
    native=qualify_native(hook);assert(native&&native->scene==outside);
    control=false;LLMPCommunityFrame();assert(!hook.can_send(*native,Clock::now()));control=true;
    playing=false;LLMPCommunityFrame();playing=true;
    mission=true;LLMPCommunityFrame();mission=false;
    dead=true;LLMPCommunityFrame();dead=false;
    indoor=true;LLMPCommunityFrame();indoor=false;
    paused=true;LLMPCommunityFrame();paused=false;
    missing=true;LLMPCommunityFrame();missing=false;
    assert(!hook.take(Clock::now()));hook.end();
    std::cout<<"MAC COMMUNITY READ-ONLY SCENE/DRIVER CONTINUITY, LIVE FRAME HEARTBEAT AND PINNED HOOK FIXTURE PASSED\n";
}
