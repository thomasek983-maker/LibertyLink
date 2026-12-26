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
struct Ctx{};
static Ctx ctx;static Ctx* g_c=&ctx;
static std::array<uint32_t,7> out{};
static bool mission=false,dead=false,paused=false,indoor=false,missing=false;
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
    case GET_PLAYER_CHAR:Wr32(*(a.begin()+1),123);return 0;
    case 0x028227F7u:Wr32(*(a.begin()+1),indoor?1:0);return 0;
    case 0x2B5C06E6u:
        for(int i=1;i<=3;++i)Wr32(*(a.begin()+i),std::bit_cast<uint32_t>(float(i)));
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
    default:assert(false);return false;
    }
}
#include "../game-adapters/liberty-pro-max/llmp_community_frame.inc"

int main(){
    FrameMailbox m;
    const auto now=Clock::now();
    assert(!m.frame({1,2,3},now));
    assert(!m.begin(0));assert(m.begin(1));assert(!m.begin(1));
    for(unsigned i=0;i<120;++i)assert(!m.frame({1,2,3},now));
    assert(m.frame({1,2,3},now));
    const auto first=m.take(now+1ms);assert(first&&m.can_send(*first,now+1ms));assert(!m.take(now));
    Snapshot response{};response.count=1;response.rows[0]={1,1,{4,5,6}};
    assert(m.publish(*first,response,now+20ms));
    assert(m.peers(now+100ms)->rows[0].position.x==4);
    assert(!m.peers(now+600ms));
    assert(!m.can_send(*first,now+251ms));
    response.count=2;response.rows[1]=response.rows[0];
    assert(!m.publish(*first,response,now+100ms));response.count=1;
    m.suspend();assert(!m.can_send(*first,now+10ms));
    assert(!m.publish(*first,response,now+100ms));assert(!m.peers(now+100ms));
    for(unsigned i=0;i<120;++i)assert(!m.frame({1,2,3},now+120ms));
    assert(m.frame({1,2,3},now+120ms));
    auto second=m.take(now+121ms);assert(second);
    assert(!m.publish(*first,response,now+130ms));assert(m.publish(*second,response,now+130ms));
    m.end();assert(!m.peers(now+140ms));assert(!m.can_send(*second,now+140ms));
    assert(m.begin(2));assert(!m.begin(3));assert(!m.end(1));
    m.revoke(1);assert(m.admitted()); // stale stop cannot affect the current generation
    assert(!m.publish(*second,response,now+150ms));assert(!m.frame({1,2,3},now+150ms));
    assert(!m.frame({0.0f/0.0f,0,0},now+160ms));
    m.revoke(2);assert(!m.admitted());assert(!m.frame({1,2,3},now+170ms));
    assert(!m.peers(now+170ms));assert(m.end(2));assert(m.begin(3));
    m.revoke(2);assert(m.admitted());assert(m.end(3));
    // Generation identity is pinned before a capture; legacy and new
    // snapshots cannot cross admissions or switch modes within a mailbox.
    PeerKey self{},peer{};self.epoch[0]=1;self.generation=1;
    peer.epoch=self.epoch;peer.generation=(1ull<<40)+2;
    assert(m.begin(4,self));
    for(unsigned i=0;i<120;++i)assert(!m.frame({1,2,3},now+180ms));
    assert(m.frame({1,2,3},now+181ms));
    auto gen=m.take(now+182ms);assert(gen);
    Snapshot generated{};generated.self=self;generated.count=1;
    generated.rows[0]={0,1,{7,2,3},peer};
    assert(m.publish(*gen,generated,now+183ms));
    assert(m.peers(now+184ms)->rows[0].key==peer);
    assert(!m.publish(*gen,response,now+185ms)); // legacy downgrade
    auto bad=generated;bad.self.generation=3;
    assert(!m.publish(*gen,bad,now+185ms)); // another admission
    bad=generated;bad.rows[0].key=self;
    assert(!m.publish(*gen,bad,now+185ms));
    bad=generated;bad.rows[0].key.epoch[0]=2;
    assert(!m.publish(*gen,bad,now+185ms));
    assert(m.end(4));
    assert(m.begin(5,self));assert(!m.publish(*gen,generated,now+186ms));assert(m.end(5));
    auto& hook=mailbox();assert(hook.begin(1));
    for(unsigned i=0;i<120;++i)LLMPCommunityFrame();
    assert(!hook.take(Clock::now()));LLMPCommunityFrame();
    auto native=hook.take(Clock::now());assert(native&&native->position.x==1&&native->position.z==3);
    mission=true;LLMPCommunityFrame();assert(!hook.can_send(*native,Clock::now()));
    mission=false;dead=true;LLMPCommunityFrame();dead=false;
    indoor=true;LLMPCommunityFrame();indoor=false;
    paused=true;LLMPCommunityFrame();paused=false;
    missing=true;LLMPCommunityFrame();missing=false;
    assert(!hook.take(Clock::now()));hook.end();
    std::cout<<"MAC COMMUNITY READ-ONLY FRAME MAILBOX AND PINNED HOOK FIXTURE PASSED\n";
}
