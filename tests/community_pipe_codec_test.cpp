// SPDX-License-Identifier: GPL-3.0-only
#include "../game-client/community_pipe_client.h"
#include <cassert>
#include <limits>
int main() {
    using namespace llct1;
    std::array<std::uint8_t,13> pose{};
    assert(encode_pose({1,2,3},pose));
    constexpr std::array<std::uint8_t,13> expected{0x50,0x3f,0x80,0,0,0x40,0,0,0,0x40,0x40,0,0};
    assert(pose==expected);
    assert(!encode_pose({std::numeric_limits<float>::quiet_NaN(),0,0},pose));
    assert(!encode_pose({100001,0,0},pose));
    std::array<std::uint8_t,36> frame{};frame[0]='S';frame[1]=2;
    for (int i=0;i<2;++i) {
        auto* row=frame.data()+2+17*i; row[0]=std::uint8_t(i+1);
        put_u32(row+1,7); put_u32(row+5,std::bit_cast<std::uint32_t>(1.5f));
        put_u32(row+9,std::bit_cast<std::uint32_t>(-2.f)); put_u32(row+13,std::bit_cast<std::uint32_t>(3.f));
    }
    Snapshot s{};assert(decode_snapshot(frame,s));
    assert(s.count==2&&s.samples[0].sequence==7&&s.samples[1].pose.y==-2.f);
    auto malformed=frame;malformed[19]=1;
    assert(!decode_snapshot(malformed,s));
    malformed=frame;put_u32(malformed.data()+3,0);
    assert(!decode_snapshot(malformed,s));
    assert(!decode_snapshot(std::span(frame).first(19),s));
    assert(s.count==2&&s.samples[0].sequence==7);
    assert(valid_pipe_name(L"llct1-0123456789abcdef0123456789abcdef"));
    assert(!valid_pipe_name(L"\\\\server\\pipe\\llct1"));
}
