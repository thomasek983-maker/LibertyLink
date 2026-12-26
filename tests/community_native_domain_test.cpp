// SPDX-License-Identifier: GPL-3.0-only
#include "../game-client/community_native_domain.h"
#include <cassert>
#include <vector>
using namespace llct1::domain;
static std::vector<std::uint8_t> response(Key key,Op op,Status status,std::initializer_list<std::uint8_t> body) {
    auto n=body.size();auto code=static_cast<unsigned>(status);
    std::vector<std::uint8_t> b{'d',static_cast<std::uint8_t>(op),static_cast<std::uint8_t>(code>>8),static_cast<std::uint8_t>(code),
        static_cast<std::uint8_t>(n>>8),static_cast<std::uint8_t>(n)};
    for(auto v:key.epoch)b.push_back(v);
    for(unsigned i=0;i<8;++i)b.push_back(static_cast<std::uint8_t>(key.generation>>(56-8*i)));
    for(auto v:body)b.push_back(v);
    return b;
}
int main(){
    Key key{};key.epoch[0]=1;key.generation=0x100000000ull;
    Command read{};
    WireCommand wire{};
    assert(encode(read,wire)&&wire.size==4&&wire.bytes[0]=='D'&&wire.bytes[3]==1);
    Command start{Op::Start};assert(set_id("taxi",start.id)&&encode(start,wire));
    Command bad{static_cast<Op>(255)};assert(!encode(bad,wire));
    Command transfer{Op::TransferGarage,4};
    const std::string_view maxTarget="gggggggggggggggggggggggggggggggggggggggggggggggg";
    const std::string_view oldOwner="aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    assert(set_id(maxTarget,transfer.id)&&set_id(oldOwner,transfer.ownership));
    assert(encode(transfer,wire)&&wire.size==92&&wire.bytes[1]==0&&wire.bytes[2]==89&&wire.bytes[3]==12);
    assert(be64(wire.bytes.data()+4)==4);
    assert(std::string_view(reinterpret_cast<const char*>(wire.bytes.data()+12),32)==oldOwner);
    assert(std::string_view(reinterpret_cast<const char*>(wire.bytes.data()+44),48)==maxTarget);
    auto malformedTransfer=transfer;malformedTransfer.ownership={};assert(!encode(malformedTransfer,wire));
    malformedTransfer=transfer;assert(set_id("Bad_ID",malformedTransfer.id)&&!encode(malformedTransfer,wire));
    malformedTransfer=transfer;malformedTransfer.op=Op::ClaimGarage;assert(!encode(malformedTransfer,wire));
    assert(set_id("garage-d",transfer.id));
    bad={Op::ClaimApartment,MaxRevision+1};assert(set_id("door",bad.id)&&!encode(bad,wire));
    bad.revision=0;assert(set_id("Bad_ID",bad.id)&&!encode(bad,wire));
    auto empty=response(key,Op::Properties,Status::Ok,{0,0,0,0,0,0,0,0,0,0,0});
    Reply reply{};
    auto moveReply=[&](std::string_view garage,std::string_view token,std::uint8_t capacity,std::uint8_t count,std::uint8_t revision){
        std::vector<std::uint8_t> body{0,0,0,0,0,0,0,revision,0,1};
        auto id=[&](std::string_view s){body.push_back(static_cast<std::uint8_t>(s.size()));body.insert(body.end(),s.begin(),s.end());};
        id(garage);id(token);body.push_back(capacity);body.push_back(count);
        auto r=response(key,Op::TransferGarage,Status::Ok,{});
        r[4]=static_cast<std::uint8_t>(body.size()>>8);r[5]=static_cast<std::uint8_t>(body.size());r.insert(r.end(),body.begin(),body.end());
        return r;
    };
    const auto newOwner="bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";
    assert(decode(moveReply("garage-d",newOwner,3,2,5),key,transfer,reply));
    assert(!decode(moveReply("garage-x",newOwner,3,2,5),key,transfer,reply));
    assert(!decode(moveReply("garage-d",oldOwner,3,2,5),key,transfer,reply));
    assert(!decode(moveReply("garage-d",newOwner,1,2,5),key,transfer,reply));
    assert(!decode(moveReply("garage-d",newOwner,0,0,5),key,transfer,reply));
    assert(!decode(moveReply("garage-d",newOwner,3,2,4),key,transfer,reply));
    assert(decode(empty,key,read,reply)&&reply.properties.revision==0&&!reply.properties.apartment.present);
    auto old=key;old.generation--;
    assert(!decode(empty,old,read,reply));
    auto forged=empty;forged[1]=2;assert(!decode(forged,key,read,reply));
    forged=empty;forged[0]='T';assert(!decode(forged,key,read,reply));
    forged=empty;forged[4]=255;assert(!decode(forged,key,read,reply));
    forged=empty;forged.back()=17;assert(!decode(forged,key,read,reply));
    forged=empty;forged.pop_back();assert(!decode(forged,key,read,reply));
    auto error=response(key,Op::Properties,Status::Denied,{});
    assert(decode(error,key,read,reply)&&reply.status==Status::Denied);
    auto leak=response(key,Op::Properties,Status::Denied,{1});assert(!decode(leak,key,read,reply));
    auto invalid_status=response(key,Op::Properties,static_cast<Status>(500),{});assert(!decode(invalid_status,key,read,reply));
    MenuState menu(key);Status status{};
    assert(menu.matches(key)&&!menu.matches(old));
    assert(menu.begin(read)&&!menu.begin(read)&&menu.accept(empty,status)&&menu.properties());
    Command change{Op::ClaimApartment,0};assert(set_id("door",change.id)&&!menu.begin(change)); // no catalogue
    assert(menu.begin(read)&&!menu.accept(response(old,Op::Properties,Status::Ok,{0,0,0,0,0,0,0,0,0,0,0}),status));
    assert(!menu.can_use()&&!menu.properties()&&!menu.begin(read));
    MenuState replacement(key);assert(replacement.begin(read)&&replacement.accept(error,status)&&!replacement.properties());
    assert(replacement.begin(read));replacement.close();assert(!replacement.accept(empty,status));
}
