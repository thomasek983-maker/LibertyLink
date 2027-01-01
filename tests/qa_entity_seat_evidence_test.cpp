// SPDX-License-Identifier: GPL-3.0-only
#include "qa_entity_seat_evidence.h"
#include <cassert>
#include <iostream>
using namespace llmp_native;using namespace llmp_qa;
int main(){
 Scope s{11,22,33,44};
 auto e=summarize(s,{7,1,3,2,4,5,6},{7,2});assert(e&&e->offered==7&&e->verified==2&&e->missing_count==5&&(e->missing==std::array<uint64_t,4>{1,3,4,5}));
 auto reorder=summarize(s,{2,7,6,5,4,3,1},{2,7});assert(reorder&&e->offered_hash==reorder->offered_hash&&e->verified_hash==reorder->verified_hash);
 assert(!summarize({}, {1},{}));assert(!summarize(s,{1,1},{}));assert(!summarize(s,{0},{}));assert(!summarize(s,{1},{1,1}));assert(!summarize(s,{1},{2}));assert(!summarize(s,std::vector<uint64_t>(host_world_max+1,1),{}));
 assert(summarize(s,{},{}));assert(line(Stage::Readback,{}).find("unavailable")!=std::string::npos);assert(line(Stage::ReceiptSent,e).find("receipt-sent")!=std::string::npos);assert(receipt_line(5,6,e).find("snapshot=5 ack_seq=6")!=std::string::npos);assert(receipt_line(0,6,e).find("unavailable")!=std::string::npos);
 WorldEntity ped{},car{};ped.id=1;ped.owner=s.host;ped.kind=WorldPed;ped.model=777;ped.flags=1;ped.x=12;car=ped;car.id=2;car.kind=WorldVehicle;
 HostWorldCoverage c{};c.commit=s.commit;c.flags=host_world_all;c.region.flags=host_world_all;c.region.inc=s.incarnation;c.region.host=s.host;c.region.epoch=s.epoch;c.region.commit=s.commit;c.records={ped,car};
 auto measure=[&](std::vector<WorldEntity> ps,std::vector<WorldEntity> cs){SharedWorldStatus a;guest_world_readback(a,true,c,ps,cs);auto qa=readback(true,c,ps,cs);assert(qa&&a.offered==qa->offered&&a.shown==qa->verified);return *qa;};
 assert(measure({ped},{car}).verified==2);assert(measure({ped},{}).verified==1);assert(measure({},{car}).verified==1);
 for(unsigned i=0;i<5;++i){auto wrong=ped;switch(i){case 0:++wrong.owner;break;case 1:++wrong.flags;break;case 2:++wrong.model;break;case 3:++wrong.x;break;case 4:wrong.kind=WorldVehicle;break;}assert(measure({wrong},{car}).verified==1);}
 assert(!readback(false,c,{ped},{car}));assert(!readback(true,{}, {},{}));c.region.commit++;assert(!readback(true,c,{ped},{car}));c.region.commit--;c.region.epoch=0;assert(!readback(true,c,{ped},{car}));c.region.epoch=s.epoch;c.records.push_back(ped);assert(!readback(true,c,{ped},{car}));c.records.pop_back();
 auto scope2=s;scope2.commit++;assert(scope_line(s)!=scope_line(scope2));
 assert(host_seat_line(s,{}).find("observation=unknown")!=std::string::npos);assert(host_seat_line(s,HostSeat{2,8,0x12345678,2,host_seat_person}).find("serial=8")!=std::string::npos);assert(host_seat_line(s,HostSeat{2,0,0,2,host_seat_unknown}).find("state=2")!=std::string::npos);assert(host_seat_line(s,HostSeat{2,0,0,2,host_seat_person}).find("observation=unknown")!=std::string::npos);
 Pose p{1234.5f,-4321.25f,987.5f,57.5f,3,99,2,8};auto claim=player_seat_line(s,55,77,SeatEvent::ClaimSent,p);auto t=Clock::now();using namespace std::chrono_literals;auto echo=player_echo_line(s,s,t,t+20ms,55,77,SeatEvent::EchoAccepted,p);auto revoked=player_echo_line(s,s,t,t+30ms,55,77,SeatEvent::EchoRevoked,p);auto reset=player_echo_line(s,s,t,t+40ms,56,1,SeatEvent::OnFootEcho,{});assert(claim!=echo&&echo!=revoked&&reset.find("peer=56")!=std::string::npos&&reset.find("instance=0 seat=0")!=std::string::npos);for(const auto* needle:{"1234","4321","987","57.5"})assert(claim.find(needle)==std::string::npos);assert(claim.find("native-seat=unverified")!=std::string::npos);
 assert(classify_echo(s,s,t,t+600ms).state==EchoClass::Current);assert(classify_echo(s,s,t,t+601ms).state==EchoClass::Historical);
 assert(classify_echo(s,scope2,t,t+20ms).state==EchoClass::Current);auto no_cut=s;no_cut.commit=0;assert(classify_echo(no_cut,scope2,t,t+20ms).state==EchoClass::Current);
 auto changed=s;changed.epoch++;assert(classify_echo(s,changed,t,t+20ms).scope_changed);changed=s;changed.incarnation++;assert(classify_echo(s,changed,t,t+20ms).state==EchoClass::Historical);changed=s;changed.host++;assert(classify_echo(s,changed,t,t+20ms).state==EchoClass::Historical);
 assert(classify_echo({},s,t,t+20ms).state==EchoClass::Unknown);assert(classify_echo(s,s,{},t).state==EchoClass::Unknown);assert(classify_echo(s,s,t+1ms,t).state==EchoClass::Unknown);
 assert(player_seat_line(s,55,77,SeatEvent::EchoAccepted,p).find("event=unknown-echo")!=std::string::npos);assert(player_echo_line(s,changed,t,t+950ms,55,77,SeatEvent::OnFootEcho,{}).find("event=historical-echo kind=on-foot-echo evidence=historical stale=1 scope-changed=1")!=std::string::npos);
 const Scope huge{~0ull,~0ull,~0u,~0u};auto huge2=huge;huge2.host--;auto longline=player_echo_line(huge,huge2,t,t+950ms,~0ull,~0u,SeatEvent::EchoRevoked,Pose{0,0,0,0,~0u,~0ull,~0u,~0u});assert(longline.size()<512&&longline.find("relay-reset=unverified")!=std::string::npos);
 auto big=summarize({~0ull,~0ull,~0u,~0u},{~0ull,~0ull-1,~0ull-2,~0ull-3,~0ull-4},{});assert(big&&line(Stage::Readback,big).size()<512);
 Budget b;for(unsigned i=0;i<256;++i)assert(b.take());assert(!b.take());
 std::cout<<"QA readback/receipt separation, reorder and missing IDs, invalid/duplicate/stale scope, seat tuple privacy and cap PASS\n";
}
