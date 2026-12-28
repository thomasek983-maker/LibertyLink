// SPDX-License-Identifier: GPL-3.0-only
#include "../game-client/community_frame_bridge.h"
#include <cassert>
#include <limits>
int main(){
    using namespace llct1;
    PeerKey self{};self.epoch[3]=9;self.generation=3;
    auto frame=[&](uint64_t tick){
        std::array<uint8_t,36> b{};b[0]='w';
        for(size_t i=0;i<16;++i)b[1+i]=self.epoch[i];
        put_u32(b.data()+17,uint32_t(self.generation>>32));
        put_u32(b.data()+21,uint32_t(self.generation));
        put_u32(b.data()+25,uint32_t(tick>>32));put_u32(b.data()+29,uint32_t(tick));
        uint16_t minute=(480+(tick/2)%1440)%1440;b[33]=uint8_t(minute>>8);b[34]=uint8_t(minute);
        b[35]=uint8_t((tick/360)%3);return b;
    };
    SceneView out{};
    auto good=frame(360);assert(decode_scene(good,self,{},out));
    assert(out.tick==360&&out.minute==660&&out.weather==1);
    auto previous=out;
    auto wrong=good;wrong[24]^=1;assert(!decode_scene(wrong,self,previous,out));
    wrong=good;wrong[1]^=1;assert(!decode_scene(wrong,self,previous,out));
    wrong=good;wrong[35]=255;assert(!decode_scene(wrong,self,previous,out));
    wrong=good;wrong[34]^=1;assert(!decode_scene(wrong,self,previous,out));
    assert(!decode_scene(frame(359),self,previous,out));
    assert(!decode_scene(frame(std::numeric_limits<uint64_t>::max()),self,previous,out));
    assert(!decode_scene(std::span<const uint8_t>(good.data(),35),self,previous,out));
    assert(!decode_scene(good,PeerKey{},previous,out));
    assert(decode_scene(good,self,previous,out)&&out==previous);
    assert(decode_scene(frame(361),self,previous,out)&&out.tick==361);
    using namespace std::chrono_literals;
    FrameMailbox mailbox;auto t=FrameMailbox::Clock::now();
    FrameInput safe{true,true,true,true,{1,2,3}};
    assert(mailbox.offer(safe,t));auto capture=mailbox.take(t);assert(capture);
    assert(mailbox.publish_scene(*capture,previous,t+20ms));
    SceneView visible{};assert(mailbox.try_scene(visible,t+20ms)&&visible==previous);
    // Expired heartbeat cannot display or publish scene, even if a stale
    // response comes back after frame callbacks have stopped.
    assert(!mailbox.try_scene(visible,t+251ms));
    assert(!mailbox.publish_scene(*capture,out,t+251ms));
    mailbox.suspend();
    assert(!mailbox.try_scene(visible,t+30ms));
    assert(mailbox.offer(safe,t+31ms));
    assert(!mailbox.publish_scene(*capture,out,t+32ms)); // old epoch
    auto next=mailbox.take(t+31ms);assert(next);
    assert(mailbox.publish_scene(*next,out,t+32ms));
    assert(mailbox.try_scene(visible,t+32ms)&&visible==out);
    assert(!mailbox.publish_scene(*next,previous,t+33ms)); // duplicate capture
}
