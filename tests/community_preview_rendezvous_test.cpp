// SPDX-License-Identifier: GPL-3.0-only
#include "../game-client/community_preview_rendezvous.h"
#include <cassert>
#include <algorithm>
#include <iostream>

using namespace llct1;
int main(){
    std::array<std::uint8_t,preview_descriptor_size> bytes{};
    auto put=[&](std::size_t offset,std::size_t size,std::uint64_t value){
        for(std::size_t i=0;i<size;++i)bytes[offset+i]=std::uint8_t(value>>(i*8));
    };
    constexpr std::string_view pipe="llct1-0123456789abcdef0123456789abcdef";
    std::copy_n("LCP1",4,bytes.begin());put(4,4,0x76543210u);
    put(8,8,0x01dc101112131415ull);put(16,8,310000);
    std::copy(pipe.begin(),pipe.end(),bytes.begin()+24);
    auto ok=decode_preview_descriptor(bytes,10000);
    assert(ok&&ok->pipe==pipe&&ok->launcher_pid==0x76543210u&&ok->launcher_created==0x01dc101112131415ull&&ok->deadline==310000);
    assert(decode_preview_descriptor(bytes,309999));
    assert(!decode_preview_descriptor(bytes,310000));
    assert(!decode_preview_descriptor(bytes,9999)); // deadline farther than five minutes
    for(auto at:{0u,24u,30u,61u,62u,63u}){
        auto bad=bytes;bad[at]='!';assert(!decode_preview_descriptor(bad,10000));
    }
    for(auto at:{4u,8u}){
        auto bad=bytes; std::fill_n(bad.begin()+at,at==4?4:8,0);
        assert(!decode_preview_descriptor(bad,10000));
    }
    assert(!decode_preview_descriptor(std::span(bytes).first(63),10000));
    std::cout<<"Community preview descriptor: exact fields, expired/future/malformed refusal passed\n";
}
