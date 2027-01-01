// SPDX-License-Identifier: GPL-3.0-only
#include "qa_entity_seat_evidence.h"
#include <cassert>
#include <iostream>
using namespace llmp_native;using namespace std::chrono_literals;
namespace q=llmp_native::qa;
std::vector<std::string> lines;
void sink(const std::string& line){assert(line.size()<512);lines.push_back(line);}
void throws(const std::string&){throw 1;}
int main(){auto t=Clock::now();q::Scope s{9,8,3,4};Pose claim{1234.5f,-4321.25f,8,0,3,8,2,11};
 q::emit_readback(false,{}, {},{});assert(lines.empty()&&q::trace().remaining[0]==64); // no sink, no quota use
 q::install_sink(throws);q::emit_readback(false,{}, {},{});assert(q::trace().remaining[0]==63); // diagnostic failure cannot escape
 q::install_sink(sink);q::emit_player(s,7,1,q::SeatEvent::ClaimSent,claim);q::emit_player(s,7,2,q::SeatEvent::ClaimSent,claim);assert(lines.size()==1);
 q::emit_player(s,7,2,q::SeatEvent::Held,claim);q::emit_player(s,7,2,q::SeatEvent::Held,claim);assert(lines.size()==2);
 q::emit_player(s,7,3,q::SeatEvent::ClaimSent,claim);q::emit_player(s,7,3,q::SeatEvent::Disconnect,claim);q::emit_player(s,10,1,q::SeatEvent::ClaimSent,claim);assert(lines.size()==5); // reconnect uses new ephemeral peer; dedup reset not budget
 for(unsigned i=0;i<100;++i){q::emit_readback(false,{}, {},{});q::emit_receipt(s,1,i+1,{1},{},t+std::chrono::milliseconds(i*1000));}
 HostSeatRoster r{};r.inc=9;r.host=8;r.epoch=3;r.commit=4;r.chunks=1;r.mask=1;r.parts[0]={{2,1,0x12345678,0,host_seat_person},{2,2,0x12345678,1,host_seat_person},{2,0,0,2,host_seat_unknown},{2,0,0,15,host_seat_complete},{2,3,0x12345678,3,host_seat_person}};
 for(unsigned i=0;i<100;++i){r.commit=4+i;q::emit_roster(r,t+std::chrono::milliseconds(i*5000));q::emit_player(s,10,i+2,(i%2)?q::SeatEvent::OnFootSent:q::SeatEvent::ClaimSent,(i%2)?Pose{}:claim);}
 assert(lines.size()==255); // one of the 256 reserved rows intentionally threw
 assert((q::trace().remaining==std::array<unsigned,4>{0,0,0,0}));assert(std::none_of(lines.begin(),lines.end(),[](auto& l){return l.find("1234.5")!=std::string::npos||l.find("4321.25")!=std::string::npos;}));
 std::cout<<"QA sink omission/exception; dedup; independent quotas and 256 total cap PASS\n";
}
