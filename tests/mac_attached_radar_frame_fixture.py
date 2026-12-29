#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Actual selected Mac attached-radar native operations with inert callbacks.
No GTA, no network. Compile the exact production callback body and ledger.
"""
from pathlib import Path
import subprocess,tempfile,os
root=Path(__file__).resolve().parents[1]
s=(root/'game-adapters/liberty-pro-max/llmp_native_frame.inc').read_text()
a=s.index('uint32_t LLMPPeerRadarDisplay(')
display=s[a:s.index('uint32_t LLMPPeerRadarCreate(',a)]
a=s.index('bool LLMPAttachedRadarReady(bool coordinate)')
ops=s[a:s.index('bool LLMPPeerRadarTracks(',a)]
assert 'if(LLMPAttachedRadarPilot()){if(!peer_hud)LLMPAttachedRadar().request_clear();}\n    else if(peer_marker_natives)LLMPPeerRadar().tick' in s
assert 'if(LLMPAttachedRadarPilot()&&LLMPAttachedRadarReady())' in s
assert 'retire_attached(a);a.ped_retire.active=true' in s
assert 'retire_attached(a);a.ped_retire.active=a.ped_retire.issued=true' in s
assert 'constexpr bool mac_guest_world_vehicle_allocator_verified=false' in s
cpp=r'''
#include "llmp_native_net.h"
#include <cassert>
#include <map>
#include <cstdio>
using namespace llmp_native;
using namespace std::chrono_literals;
struct Ctx{};Ctx ctx;Ctx* g_c=&ctx;
struct Blip{uint32_t ped=0,type=4,display=0,colour=0;Pose point{};uint64_t generation=0;bool owned=false;};
static std::map<uint32_t,Blip> marks;
static std::map<uint32_t,uint64_t> bodies;static std::map<uint64_t,Pose> peer_points;
static uint32_t next=0x10020020u,outputs[8]{},returned_foreign=0;
static unsigned created=0,styled=0,removed=0;
static uint64_t generation_counter=0;static bool birth_ready=true,lose_post_cut=false;static uint32_t known_handle=0;
AttachedRadarBirthCut mock_birth(){AttachedRadarBirthCut cut{};if(!birth_ready)return cut;cut.complete=true;cut.scope=17;for(auto& [h,m]:marks){if(!m.generation)m.generation=++generation_counter;cut.live.emplace(h,m.generation);if(m.owned)cut.owned.insert(h);}return cut;}
bool known(uint32_t h){return h&&h==known_handle;}

static bool handlers=true,unknown_ped=false,unknown_type=false,unknown_point=false,fail_delete=false,fail_style=false,recycle_style=false,byte_display=true;
namespace natives{bool Find(Ctx&,uint32_t){return handlers;}}
uint32_t Out(int i){return uint32_t(i);}uint32_t OutVal(int i){return outputs[i];}void Wr32(uint32_t i,uint32_t v){outputs[i]=v;}uint32_t Bits(float f){return fbits(f);}float Float(uint32_t v){return unbits(v);}
bool B(uint32_t hash,std::initializer_list<uint32_t> args){assert(hash==0x590A6FF4u);return marks.contains(*args.begin());}
uint32_t N(uint32_t hash,std::initializer_list<uint32_t> x){
 auto a=x.begin();if(hash==0x19A64C5Du){assert(x.size()==2);assert(bodies.contains(a[0]));if(returned_foreign){outputs[a[1]]=returned_foreign;return 0;}uint32_t h=++next;marks[h]={a[0],4,0,0};marks[h].owned=true;outputs[a[1]]=h;++created;if(lose_post_cut)birth_ready=false;return 0;}
 if(hash==0x3E7D3074u){assert(x.size()==4);if(returned_foreign){outputs[a[3]]=returned_foreign;return 0;}uint32_t h=++next;marks[h]={0,8,0,0,{Float(a[0]),Float(a[1]),Float(a[2]),0}};marks[h].owned=true;outputs[a[3]]=h;++created;if(lose_post_cut)birth_ready=false;return 0;}
 auto& m=marks.at(a[0]);
 switch(hash){
 case 0x5FD47B45u:return unknown_ped?a[0]:m.ped;
 case 0x6A9E5CE5u:return unknown_type?a[0]:m.type;
 case 0x1B731C3Fu:return byte_display?(a[0]&0xffffff00u)|m.display:m.display;
 case 0x59B425DAu:outputs[a[1]]=m.colour;return 0;
 case 0x4C1E75DBu:if(!unknown_point){outputs[a[1]]=Bits(m.point.x);outputs[a[1]+1]=Bits(m.point.y);outputs[a[1]+2]=Bits(m.point.z);}return 0;
 case 0x3ACC1794u:++styled;if(!fail_style)m.display=a[1];if(recycle_style){m.type=99;m.generation=++generation_counter;m.owned=false;}return 0;
 case 0x1D8800E3u:++styled;if(!fail_style)m.colour=a[1];return 0;
 case 0x2ED90276u:++styled;return 0;
 case 0x7BBF3625u:++removed;if(!fail_delete)marks.erase(a[0]);return 0;
 default:assert(false);return 0; // especially no coordinate setter
 }
}
''' + display + ops + r'''
bool witness(AttachedRadarTarget t){if(t.coordinate){auto i=peer_points.find(t.peer);return t.valid()&&i!=peer_points.end()&&peer_marker_matches(t.point,i->second,6);}auto i=bodies.find(t.ped);return t.valid()&&i!=bodies.end()&&i->second==t.peer;}
void tick(AttachedPeerRadar& r,size_t slot,AttachedRadarTarget want,Clock::time_point now){
 r.tick(slot,want,now,witness,LLMPAttachedRadarCreate,LLMPAttachedRadarRead,[](uint32_t h,auto check){LLMPAttachedRadarStyle(h,check);},LLMPAttachedRadarRemove,mock_birth,known);
}
int main(){
 auto now=Clock::now();AttachedPeerRadar r;
 const AttachedRadarTarget a{1,77},b{2,88},c{3,99};
 tick(r,0,a,now);assert(marks.empty());bodies={{77,1},{88,2},{99,3}};
 tick(r,0,a,now);assert(created==1&&marks.size()==1&&styled==3);auto h=marks.begin()->first;
 for(int i=0;i<50;++i)tick(r,0,a,now+=20ms);assert(marks.size()==1&&created==1&&styled==3&&marks.at(h).ped==77);
 tick(r,1,a,now);assert(marks.size()==1);tick(r,1,b,now);assert(marks.size()==2);
 // A late deletion failure cannot create a second arrow in that slot.
 fail_delete=true;tick(r,0,c,now+=20ms);assert(marks.size()==2&&created==2&&r.tracks(h));
 tick(r,0,c,now+=2s);assert(created==2&&r.tracks(h));fail_delete=false;tick(r,0,c,now+=10ms);assert(marks.size()==1&&!r.tracks(h));
 tick(r,0,c,now+=300ms);assert(created==3&&marks.size()==2);
 // Unknown ped/type or missing observer handler must block retirement/mutation.
 unsigned n=removed,z=created;unknown_ped=true;r.request_clear();tick(r,0,a,now+=1s);assert(created==z&&removed==n);
 unknown_ped=false;handlers=false;tick(r,0,a,now+=1s);assert(created==z&&removed==n);
 handlers=true;tick(r,0,a,now+=1s);assert(removed==n+1);tick(r,1,{},now);assert(marks.empty());
 // Returned foreign marker: do not style, delete, or adopt.
 AttachedPeerRadar r2;marks[123]={88,4,2,6};returned_foreign=123;n=removed;z=styled;tick(r2,0,a,now);assert(removed==n&&styled==z&&marks.size()==1);returned_foreign=0;marks.clear();
 // Recycled during first style setter: no remaining writes or removal.
 AttachedPeerRadar r3;recycle_style=true;n=removed;z=styled;tick(r3,0,a,now);assert(styled==z+1&&removed==n&&marks.begin()->second.type==99);recycle_style=false;marks.clear();
 // An unreadable new binding is never styled or removed on a later frame.
 AttachedPeerRadar r4;unknown_type=true;n=removed;z=styled;tick(r4,0,a,now);assert(styled==z&&removed==n&&marks.size()==1);unknown_type=false;
 tick(r4,0,b,now+=2s);assert(removed==n&&marks.size()==1);marks.clear();
 tick(r4,0,b,now+=2s);assert(marks.size()==1&&marks.begin()->second.ped==88);
 // Losing avatar birth continuity suppresses all native mutations, even
 // when the raw handle, type, ped number and style still appear identical.
 bodies[88]=99;n=removed;z=created;tick(r4,0,c,now+=1s);assert(removed==n&&created==z);marks.clear();tick(r4,0,c,now+=1s);assert(created==z+1);
 // Style damaged on a previously proved marker: fail closed; foreign style
 // cannot be deleted or traced into a duplicate after reconnect.
 marks.begin()->second.colour=4;n=removed;z=created;tick(r4,0,a,now+=1s);assert(removed==n&&created==z);marks.clear();tick(r4,0,a,now+=1s);assert(created==z+1);
 // Synchronous partial styling can remove the just-returned exact binding;
 // a failed delete leaves one quarantined marker; never retry raw deletion
 // after that frame, never make a replacement until observed detach.
 AttachedPeerRadar r5;marks.clear();fail_style=fail_delete=true;n=removed;z=created;tick(r5,0,a,now);assert(removed==n+1&&created==z+1&&marks.size()==1);
 fail_style=fail_delete=false;tick(r5,0,c,now+=2s);assert(removed==n+1&&created==z+1&&marks.size()==1);marks.clear();
 tick(r5,0,c,now+=2s);assert(created==z+2&&marks.size()==1);r5.clear_slot(0,witness,LLMPAttachedRadarRead,LLMPAttachedRadarRemove,mock_birth,known);assert(marks.empty());

 // Near -> far -> near: exactly one marker, no coordinate setter, despite
 // model streaming and updated coordinates. Foreign unrelated story blip.
 AttachedPeerRadar r6;marks[123]={999,99,2,4,{50,60,7,0}};bodies[77]=1;peer_points[1]={100,20,5,0};tick(r6,0,a,now);
 assert(marks.size()==2);auto near=next;unsigned base=created;
 AttachedRadarTarget far{1,0,true,peer_points[1]};
 fail_delete=true;tick(r6,0,far,now+=20ms);assert(marks.size()==2&&created==base&&marks.contains(near));
 fail_delete=false;tick(r6,0,far,now+=20ms);assert(marks.size()==1&&!marks.contains(near));tick(r6,0,far,now+=300ms);
 assert(marks.size()==2&&created==base+1&&marks.at(next).type==8&&marks.at(next).point.x==100);
 auto far_handle=next;peer_points[1].x=240;far.point=peer_points[1];tick(r6,0,far,now+=500ms);assert(next==far_handle);
 tick(r6,0,far,now+=300ms);assert(marks.size()==2&&next!=far_handle&&marks.at(next).point.x==240&&!marks.contains(far_handle));
 far_handle=next;unknown_point=true;tick(r6,0,a,now+=1000ms);assert(marks.size()==2&&next==far_handle);unknown_point=false;
 tick(r6,0,a,now+=20ms);assert(marks.size()==1);tick(r6,0,a,now+=300ms);assert(marks.size()==2&&marks.at(next).ped==77);
 r6.request_clear();tick(r6,0,{},now+=100ms);assert(marks.size()==1&&marks.contains(123));
 // Fresh far peer stale/disconnect: removal does not need a current network
 // sample, but exact past position/type/style ownership is mandatory.
 peer_points[1]={500,50,5,0};far.point=peer_points[1];tick(r6,0,far,now+=300ms);assert(marks.size()==2);
 peer_points.clear();tick(r6,0,{},now+=3s);assert(marks.size()==1&&marks.contains(123));
 // Reused coordinate handle with wrong type is never removed (story marker).
 peer_points[1]={600,50,5,0};far.point=peer_points[1];tick(r6,0,far,now+=300ms);assert(marks.size()==2);auto foreign=next;marks.at(foreign).type=99;
 n=removed;tick(r6,0,{},now+=3s);assert(removed==n&&marks.contains(foreign)&&marks.contains(123));
 // A disappearing coordinate marker can recover at latest pose without
 // touching unrelated story markers. A failed move never uses setter.
 marks.erase(foreign);peer_points[1]={650,50,5,0};far.point=peer_points[1];tick(r6,0,far,now+=300ms);assert(marks.size()==2&&marks.at(next).point.x==650);
 r6.request_clear();tick(r6,0,{},now+=3s);assert(marks.size()==1&&marks.contains(123));
 peer_points[1]={700,50,5,0};peer_points[2]={800,50,5,0};far.point=peer_points[1];
 AttachedRadarTarget far2{2,0,true,peer_points[2]};tick(r6,0,far,now+=1s);tick(r6,1,far2,now);
 assert(marks.size()==3);r6.request_clear();tick(r6,0,{},now+=1s);tick(r6,1,{},now);assert(marks.size()==1&&marks.contains(123));

 // Native stub is an incomplete observer: absolutely no ADD call even
 // with valid bodies/coordinates. No fictitious platform proof is generated.
 AttachedPeerRadar stub;marks.clear();bodies[77]=1;peer_points[1]={900,30,5,0};
 auto same_point=AttachedRadarTarget{1,0,true,peer_points[1]};n=removed;z=styled;unsigned fresh_adds=created;
 stub.tick(0,a,now,witness,LLMPAttachedRadarCreate,LLMPAttachedRadarRead,[](uint32_t h,auto check){LLMPAttachedRadarStyle(h,check);},LLMPAttachedRadarRemove,LLMPAttachedRadarBirthCut,known);
 stub.tick(1,same_point,now,witness,LLMPAttachedRadarCreate,LLMPAttachedRadarRead,[](uint32_t h,auto check){LLMPAttachedRadarStyle(h,check);},LLMPAttachedRadarRemove,LLMPAttachedRadarBirthCut,known);
 assert(created==fresh_adds&&styled==z&&removed==n&&marks.empty());
 // Same-target preexisting foreign blips must never receive style/delete:
 // previous pilot erroneously accepted both coordinate and ped aliases.
 AttachedPeerRadar alias_coord;marks[444]={0,99,1,4,peer_points[1]};returned_foreign=444;
 tick(alias_coord,0,same_point,now+=3s);alias_coord.request_clear();tick(alias_coord,0,{},now+=3s);
 assert(styled==z&&removed==n&&marks.at(444).display==1&&marks.at(444).colour==4&&!alias_coord.tracks(444));
 AttachedPeerRadar alias_ped;marks[445]={77,99,1,4,{}};returned_foreign=445;
 tick(alias_ped,0,a,now+=3s);alias_ped.request_clear();tick(alias_ped,0,{},now+=3s);
 assert(styled==z&&removed==n&&marks.at(445).display==1&&marks.at(445).colour==4&&!alias_ped.tracks(445));
 returned_foreign=0;marks.clear();
 // An independent known-owner collision blocks otherwise valid returned
 // handle, and an unavailable post-cut quarantines without repeated adds.
 AttachedPeerRadar collision;known_handle=next+1;tick(collision,0,a,now+=3s);assert(styled==z&&removed==n&&!collision.tracks(known_handle));known_handle=0;marks.clear();
 AttachedPeerRadar uncertain;lose_post_cut=true;tick(uncertain,0,a,now+=3s);fresh_adds=created;
 assert(styled==z&&removed==n&&uncertain.held()==1);
 lose_post_cut=false;birth_ready=true;tick(uncertain,0,a,now+=3s);assert(created==fresh_adds&&styled==z&&removed==n);
 marks.clear();tick(uncertain,0,a,now+=3s);assert(created==fresh_adds+1&&styled==z+3);uncertain.request_clear();tick(uncertain,0,{},now+=3s);assert(marks.empty());
 // Same numeric handle, same type/ped/style, different independent birth
 // generation: never delete the recycled marker.
 AttachedPeerRadar recycled;tick(recycled,0,a,now+=3s);auto recycled_h=next;marks.at(recycled_h).generation=++generation_counter;marks.at(recycled_h).owned=false;n=removed;z=styled;
 recycled.request_clear();tick(recycled,0,{},now+=3s);assert(removed==n&&styled==z&&marks.contains(recycled_h));marks.clear();
 std::puts("Independent birth proof: unavailable pre-cut no ADD; same-target aliases untouched; known-owner collision; uncertain post-cut quarantine; same-handle generation recycle PASS.");

 // Negative control: the actual old generic coordinate ledger treats an
 // asynchronous/partial setter as ambiguous, and only the old coordinate
 // remains its ownership witness. Even if the engine later completes that
 // write, a subsequent network position cannot move its frozen arrow.
 PeerPlayerMarkers legacy;std::array<Remote,1> peers{};peers[0].id=42;peers[0].goal={10,0,5,0};peers[0].seen=now;
 Pose actual{};unsigned updates=0,cleans=0;bool live=false;
 auto old_tick=[&](){legacy.tick(peers,true,now,[&](Pose p){live=true;actual=p;return uint32_t(400);},
   [&](uint32_t,Pose p){++updates;actual.x=(actual.x+p.x)/2;return false;},
   [&](uint32_t){++cleans;live=false;return true;},[&](uint32_t){return live;},
   [&](uint32_t,Pose p){return !live?PeerMarkerProof::Gone:peer_marker_matches(p,actual,6)?PeerMarkerProof::Owned:PeerMarkerProof::Ambiguous;});};
 old_tick();peers[0].goal.x=30;peers[0].seen=now+=300ms;old_tick();assert(live&&updates==1&&actual.x==20);
 actual.x=30; // late setter completion, not the old expected x=10
 peers[0].goal.x=80;peers[0].seen=now+=300ms;old_tick();assert(live&&updates==1&&actual.x==30&&cleans==0);
 std::puts("Old coordinate ledger negative control: delayed partial move freezes arrow at completed prior position (source-level reproduction, runtime not proven).");
 std::puts("Attached and replace-only Mac radar: near/far/near, one marker, stale/paused/rejoin, no coordinate setter, guarded styling, cleanup and foreign/readback faults PASS; no game.");

}
'''
with tempfile.TemporaryDirectory() as d:
 p=Path(d)/'fixture.cpp';p.write_text(cpp);exe=Path(d)/'fixture'
 subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-UNDEBUG','-I'+str(root/'game-adapters/liberty-pro-max'),str(p),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
