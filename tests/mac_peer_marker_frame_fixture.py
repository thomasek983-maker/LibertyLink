#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exact Mac minimap marker frame code with a native mock keyed by the pinned
native names (ChangeBlipSprite 0x6A90123D and ChangeBlipColour 0x1D8800E3 are
different natives). No game. Proves dispatch/ownership only, not rendering.

Usage: mac_peer_marker_frame_fixture.py [--expect-bug GIT_REV]
Without arguments the current checkout must keep exactly one arrow per peer,
follow its movement and clean up on expiry/rejoin, and story markers must be
proven or removed. With --expect-bug the same harness, run on an older
revision, must reproduce the duplicate/frozen arrow (negative control).
"""
from pathlib import Path
import os, subprocess, sys, tempfile

ROOT = Path(__file__).resolve().parents[1]


def frame_source(rev):
    if rev is None:
        return (ROOT / 'game-adapters/liberty-pro-max/llmp_native_frame.inc').read_text()
    return subprocess.check_output(['git', '-C', str(ROOT), 'show', f'{rev}:game-adapters/liberty-pro-max/llmp_native_frame.inc'], text=True)


def header_source(rev):
    if rev is None:
        return None
    return subprocess.check_output(['git', '-C', str(ROOT), 'show', f'{rev}:game-adapters/liberty-pro-max/llmp_native_net.h'], text=True)


def part(s, a, b):
    i = s.index(a)
    return s[i:s.index(b, i)]


def build(rev):
    frame = frame_source(rev)
    typed = 'LLMPPeerRadarTypes()' in frame
    matches = part(frame, ('std::unordered_map<uint32_t,std::pair<uint32_t,bool>>& LLMPPeerRadarTypes()' if 'std::pair<uint32_t,bool>>& LLMPPeerRadarTypes()' in frame else 'std::unordered_map<uint32_t,uint32_t>& LLMPPeerRadarTypes()') if typed else 'bool LLMPPeerRadarMatches(', 'void LLMPPeerRadarClear(')
    head = next(h for h in ('LLMPPeerRadar().tick(client.peers,peer_hud&&!upstream_players_enabled(),now,', 'LLMPPeerRadar().tick(client.peers,peer_hud,now,') if h in frame)
    radar_call = part(frame, head, ',LLMPPeerRadarMatches);')
    radar_lambdas = radar_call[len(head):]
    read_coordinate = part(frame, 'auto read_coordinate=', '\n    if(mission_coordinates_enabled())')
    story = part(frame, 'auto create_story_marker=', 'auto update_story_marker=')
    return r'''
#include "llmp_native_net.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <map>
#include <vector>
using namespace llmp_native;
struct Blip{float x,y,z;int colour=0,sprite=0;uint32_t display=0,type=4;};
static std::map<uint32_t,Blip> blips;static uint32_t next=40;static bool colour_broken=false,move_broken=false,delete_broken=false,move_partial=false,coords_unknown=false,recycle_on_style=false,byte_display=false;static uint32_t forced_display=0;static bool use_forced_display=false;static uint32_t unknown_handle=0;
struct Ctx{};Ctx ctx;Ctx* g_c=&ctx;namespace natives{bool Find(Ctx&,uint32_t){return true;}}
static uint32_t outs[8]{};uint32_t Out(int i){return unsigned(i);}uint32_t OutVal(int i){return outs[i];}void Wr32(uint32_t i,uint32_t v){outs[i]=v;}
uint32_t Bits(float f){return fbits(f);}float Float(uint32_t f){return unbits(f);}
bool B(uint32_t h,std::initializer_list<uint32_t> v){assert(h==0x590A6FF4u);return blips.count(*v.begin())!=0;} // DOES_BLIP_EXIST
uint32_t N(uint32_t h,std::initializer_list<uint32_t> v){std::vector<uint32_t> a(v);
 if(h==0x3E7D3074u){const uint32_t id=++next;blips[id]={Float(a[0]),Float(a[1]),Float(a[2])};Wr32(a[3],id);return 0;} // ADD_BLIP_FOR_COORD
 auto& b=blips.at(a[0]);
 switch(h){
 case 0x3ACC1794u:b.display=a[1];if(recycle_on_style)b.type=99;return 0;                       // CHANGE_BLIP_DISPLAY
 case 0x6A90123Du:b.sprite=int(a[1]);return 0;                   // CHANGE_BLIP_SPRITE
 case 0x1D8800E3u:if(!colour_broken)b.colour=int(a[1]);return 0; // CHANGE_BLIP_COLOUR
 case 0x2ED90276u:return 0;                                      // CHANGE_BLIP_SCALE / flag
 case 0x59B425DAu:Wr32(a[1],uint32_t(b.colour));return 0;        // GET_BLIP_COLOUR
 case 0x4C1E75DBu:if(coords_unknown&&a[0]==unknown_handle)return 0;Wr32(a[1],Bits(b.x));Wr32(a[1]+1,Bits(b.y));Wr32(a[1]+2,Bits(b.z));return 0; // GET_BLIP_COORDS
 case 0x3D91564Eu:if(move_partial)b.x=(b.x+Float(a[1]))/2;else if(!move_broken){b.x=Float(a[1]);b.y=Float(a[2]);b.z=Float(a[3]);}return 0; // CHANGE_BLIP_COORDS
 case 0x1B731C3Fu:return use_forced_display?forced_display:(byte_display?(a[0]&0xffffff00u)|b.display:b.display);                              // GET_BLIP_INFO_ID_DISPLAY
 case 0x6A9E5CE5u:return b.type;                                 // GET_BLIP_INFO_ID_TYPE
 case 0x7BBF3625u:if(!delete_broken)blips.erase(a[0]);return 0;                    // REMOVE_BLIP
 }
 std::fprintf(stderr,"unexpected native %08X\n",h);assert(false);return 0;
}
''' + matches + r'''
int main(){
 PeerPlayerMarkers radar;std::array<Remote,2> peers{};auto now=Clock::now();int bugs=0;
 auto tick=[&](){radar.tick(peers,true,now,''' + radar_lambdas + r''',LLMPPeerRadarMatches);};
 auto arrows=[&](){int n=0;for(auto& [h,b]:blips)if(b.display==2)++n;return n;};
 auto at=[&](float x){for(auto& [h,b]:blips)if(std::abs(b.x-x)<.01f)return true;return false;};
 peers[0].id=7;peers[0].goal={100,0,5,0};peers[0].seen=now;tick();
 if(arrows()!=1)++bugs;
 for(int i=0;i<4;++i){now+=std::chrono::milliseconds(300);peers[0].goal.x+=20;peers[0].seen=now;tick();}
 if(!at(peers[0].goal.x)){std::puts("arrow frozen");++bugs;}
 // Expiry, then the same player reconnects with a new identity.
 now+=std::chrono::seconds(4);tick();
 if(arrows()!=0){std::puts("stale arrow after expiry");++bugs;}
 peers[0]={};peers[0].id=9;peers[0].goal={300,0,5,0};peers[0].seen=now;tick();
 now+=std::chrono::milliseconds(300);peers[0].seen=now;tick();
 if(arrows()!=1){std::printf("%d arrows after rejoin\n",arrows());++bugs;}
 // Two peers: one arrow each.
 peers[1].id=11;peers[1].goal={0,50,5,0};peers[1].seen=now;tick();
 if(arrows()!=2){std::printf("%d arrows for two peers\n",arrows());++bugs;}
 // An arrow replaced behind our back (handle recycled elsewhere) is never removed by us.
 blips.clear();now+=std::chrono::milliseconds(300);peers[0].seen=peers[1].seen=now;tick();
 const auto foreign=blips.size();radar.clear([](uint32_t h){N(0x7BBF3625u,{h});},LLMPPeerRadarMatches);
 if(blips.size()!=foreign)++bugs;
 // Contract: a marker that cannot be proven right after creation is removed
 // by the shared layer at once, across repeated reconnects: never an orphan.
 {blips.clear();PeerPlayerMarkers r2;std::array<Remote,2> ps{};colour_broken=true;
  for(int round=0;round<5;++round){ps[0]={};ps[0].id=uint64_t(100+round);ps[0].goal={10,0,5,0};ps[0].seen=now;
   r2.tick(ps,true,now,''' + radar_lambdas + r''',LLMPPeerRadarMatches);
   if(!blips.empty()){std::printf("orphan arrow after unproven create, round %d\n",round);++bugs;break;}
   now+=std::chrono::seconds(4);r2.tick(ps,true,now,''' + radar_lambdas + r''',LLMPPeerRadarMatches);}
  colour_broken=false;}
 // A recycled handle with our colour and position but another native type or
 // display is foreign: never moved, never removed.
 for(int change=0;change<2;++change){blips.clear();PeerPlayerMarkers r3;std::array<Remote,2> ps{};ps[0].id=500;ps[0].goal={10,0,5,0};ps[0].seen=now;
  auto t3=[&](){r3.tick(ps,true,now,''' + radar_lambdas + r''',LLMPPeerRadarMatches);};
  t3();if(blips.size()!=1){++bugs;continue;}
  auto& foreign=blips.begin()->second;if(change)foreign.display=1;else foreign.type=99;
  now+=std::chrono::milliseconds(300);ps[0].goal.x=50;ps[0].seen=now;t3();
  now+=std::chrono::seconds(4);t3();
  if(blips.size()!=1||blips.begin()->second.x!=10.f){std::puts("foreign recycled arrow touched");++bugs;}}
 // Failed void coordinate update leaves the original arrow alive. It must
 // never become an orphan or create a second arrow after identity changes.
 {blips.clear();PeerPlayerMarkers r4;std::array<Remote,2> ps{};ps[0].id=901;ps[0].goal={10,0,5,0};ps[0].seen=now;
  auto t4=[&]{r4.tick(ps,true,now,''' + radar_lambdas + r''',LLMPPeerRadarMatches);};
  t4();move_broken=true;delete_broken=true;
  now+=std::chrono::milliseconds(300);ps[0].goal.x=50;ps[0].seen=now;t4();
  if(blips.size()!=1||!at(10))++bugs;
  // No confirmed deletion yet: don't allocate over the old owned arrow.
  ps[0].id=902;now+=std::chrono::milliseconds(300);ps[0].goal.x=80;ps[0].seen=now;t4();
  if(blips.size()!=1||!at(10)){std::printf("duplicate after failed remove: %zu arrows\n",blips.size());++bugs;}
  delete_broken=false;now+=std::chrono::milliseconds(300);ps[0].seen=now;t4();
  if(blips.size()!=1||!at(80)){std::printf("stale arrow survived identity change: %zu arrows\n",blips.size());++bugs;}
  now+=std::chrono::milliseconds(300);ps[0].goal.x=120;ps[0].seen=now;t4();
  if(blips.size()!=1||!at(120)){std::puts("failed movement not recovered");++bugs;}
  move_broken=false;now+=std::chrono::seconds(4);t4();
  if(!blips.empty()){std::puts("stale after expiry");++bugs;}
 }
 // Failed immediate removal of a raw unproven allocation cannot be
 // retried blindly later, nor create duplicates after the peer rejoins.
 {blips.clear();PeerPlayerMarkers r5;std::array<Remote,2> ps{};ps[0].id=9010;ps[0].goal={10,0,5,0};ps[0].seen=now;
  auto t5=[&]{r5.tick(ps,true,now,''' + radar_lambdas + r''',LLMPPeerRadarMatches);};
  colour_broken=delete_broken=true;t5();if(blips.size()!=1)++bugs;
  ps[0].id=9011;ps[0].goal.x=90;ps[0].seen=now+=std::chrono::milliseconds(300);t5();
  if(blips.size()!=1||!at(10))++bugs;
  // A disappeared raw handle is no longer an orphan. Recover without
  // deleting any unproved/recycled foreign marker.
  colour_broken=delete_broken=false;blips.clear();ps[0].seen=now+=std::chrono::milliseconds(300);t5();
  if(blips.size()!=1||!at(90))++bugs;
  now+=std::chrono::seconds(4);t5();if(!blips.empty())++bugs;
 }
 // Partial move or unreadable native coordinate is NOT proof that the
 // original visible handle was recycled. Quarantine precisely that slot.
 for(int fault=0;fault<2;++fault){blips.clear();PeerPlayerMarkers r6;std::array<Remote,2> ps{};ps[0].id=9030+fault*10;ps[0].goal={10,0,5,0};ps[0].seen=now;
  auto t6=[&]{r6.tick(ps,true,now,''' + radar_lambdas + r''',LLMPPeerRadarMatches);};
  t6();unknown_handle=blips.begin()->first;move_partial=fault==0;coords_unknown=fault==1;ps[0].goal.x=50;ps[0].seen=now+=std::chrono::milliseconds(300);t6();
  const float old_x=blips.begin()->second.x;const auto old_h=blips.begin()->first;
  ps[0].id++;ps[0].goal.x=80;ps[0].seen=now+=std::chrono::milliseconds(300);move_partial=false;t6();
  if(blips.size()!=1||!blips.count(old_h)||!at(old_x)){std::printf("ambiguous %d duplicate=%zu\n",fault,blips.size());++bugs;}
  // Different, fresh identity slot remains unaffected.
  ps[1].id=9990+fault;ps[1].goal={99,0,5,0};ps[1].seen=now+=std::chrono::milliseconds(100);ps[0].seen=now;t6();
  if(blips.size()!=2||!at(99)||!blips.count(old_h))++bugs;
  // The engine later either proves another native type (leave foreign
  // intact), or confirms the old handle gone. Rejoin/retry is then safe.
  if(fault==0)blips.at(old_h).type=99;else blips.erase(old_h);
  coords_unknown=false;ps[0].seen=ps[1].seen=now+=std::chrono::milliseconds(300);t6();
  if(blips.size()!=size_t(fault==0?3:2)||!at(80)||!at(99)||(fault==0&&!blips.count(old_h)))++bugs;
  if(LLMPPeerRadarTypes().count(old_h)){std::puts("quarantined handle witness leaked after detach");++bugs;}
  now+=std::chrono::seconds(4);t6();
  if(fault==0){if(blips.size()!=1||!blips.count(old_h))++bugs;blips.clear();}
  else if(!blips.empty())++bugs;
 }
 // Definitively gone can recover for the SAME fresh identity at latest pose.
 {blips.clear();PeerPlayerMarkers r7;std::array<Remote,2> ps{};ps[0].id=9050;ps[0].goal={10,0,5,0};ps[0].seen=now;
  auto t7=[&]{r7.tick(ps,true,now,''' + radar_lambdas + r''',LLMPPeerRadarMatches);};
  t7();blips.clear();ps[0].goal.x=30;ps[0].seen=now+=std::chrono::milliseconds(300);t7();
  ps[0].goal.x=40;ps[0].seen=now+=std::chrono::milliseconds(20);t7();
  if(blips.size()!=1||!at(40))++bugs;
  now+=std::chrono::seconds(4);t7();if(!blips.empty())++bugs;
  // Definite foreign type returned during creation is never blindly deleted.
  recycle_on_style=true;ps[0].id++;ps[0].seen=now;t7();recycle_on_style=false;
  if(blips.size()!=1||blips.begin()->second.type!=99)++bugs;
  now+=std::chrono::seconds(4);t7();if(blips.size()!=1||blips.begin()->second.type!=99)++bugs;blips.clear();
 }
 // The SAME identity can have an ambiguous handle disappear independently.
 {blips.clear();PeerPlayerMarkers r8;std::array<Remote,2> ps{};ps[0].id=9055;ps[0].goal={10,0,5,0};ps[0].seen=now;
  auto t8=[&]{r8.tick(ps,true,now,''' + radar_lambdas + r''',LLMPPeerRadarMatches);};
  t8();const auto old=blips.begin()->first;unknown_handle=old;coords_unknown=true;
  ps[0].goal.x=30;ps[0].seen=now+=std::chrono::milliseconds(300);t8();
  if(!LLMPPeerRadarTypes().count(old))++bugs;
  blips.erase(old);coords_unknown=false;ps[0].goal.x=40;ps[0].seen=now+=std::chrono::milliseconds(300);t8();
  if(blips.size()!=1||!at(40)||LLMPPeerRadarTypes().count(old)){std::puts("same-peer quarantined handle witness leaked");++bugs;}
  now+=std::chrono::seconds(4);t8();
 }
 // 1.0.x ScriptHook reads GET_BLIP_INFO_ID_DISPLAY as byte; LPM
 // returns the full arg/result word. Simulate a high-generation handle.
 {blips.clear();PeerPlayerMarkers r9;std::array<Remote,2> ps{};ps[0].id=9801;ps[0].goal={10,0,5,0};ps[0].seen=now;
  next=0x10020020u;byte_display=true;
  auto t9=[&]{r9.tick(ps,true,now,''' + radar_lambdas + r''',LLMPPeerRadarMatches);};
  t9();if(blips.size()!=1||!at(10)){std::puts("byte-return display: valid allocated marker lost");++bugs;}
  else {
   const auto h=blips.begin()->first;
   ps[0].goal.x=30;ps[0].seen=now+=std::chrono::milliseconds(300);t9();
   if(blips.size()!=1||!at(30)||!blips.count(h)){std::puts("byte-return display: live marker move failed");++bugs;}
   // Arbitrary unrelated garbage, untouched argument, and failure sentinel
   // must not be interpreted as a proven display or permit unsafe mutation.
   const uint32_t bad[]={0xabcd0002u,h,0xffffffffu};
   for(const auto raw:bad){use_forced_display=true;forced_display=raw;
    if(LLMPPeerRadarMatches(h,{30,0,5,0})==PeerMarkerProof::Owned){std::puts("bad display recognized as ownership");++bugs;}}
   use_forced_display=false;
   now+=std::chrono::seconds(4);t9();if(!blips.empty()){std::puts("byte-return display: expiry cleanup failed");++bugs;}
  }
  byte_display=false;blips.clear();
 }
 // Story marker: created, styled, proven, else removed.
 const bool coordinate_read_natives=true;(void)coordinate_read_natives;
 ''' + read_coordinate + r'''
 ''' + story + r'''
 blips.clear();const auto m=create_story_marker({10,20,3,0});
 const bool story_ok=mission_marker_handle(m).handle&&blips.size()==1&&owns_story_marker(m.handle,{10,20,3,0},m.type);
 if(!story_ok){std::printf("story marker unproven (blips=%zu)\n",blips.size());++bugs;}
 std::printf("bugs=%d\n",bugs);return bugs?3:0;
}
'''


def run(rev):
    with tempfile.TemporaryDirectory() as d:
        tmp = Path(d)
        include = ROOT / 'game-adapters/liberty-pro-max'
        header = header_source(rev)
        if header is not None:
            (tmp / 'inc').mkdir()
            for name in ('llmp_chat.h', 'llmp_social.h', 'llmp_entity_pool.h'):
                (tmp / 'inc' / name).write_text(subprocess.check_output(['git', '-C', str(ROOT), 'show', f'{rev}:game-adapters/liberty-pro-max/{name}'], text=True))
            (tmp / 'inc' / 'llmp_native_net.h').write_text(header)
            include = tmp / 'inc'
        src = tmp / 'fixture.cpp'
        src.write_text(build(rev))
        exe = tmp / 'fixture'
        subprocess.run([os.environ.get('CXX', 'c++'), '-std=c++20', '-Wall', '-Wextra', '-Werror', '-Wno-unused-lambda-capture', '-Wno-unused-variable', '-UNDEBUG',
                        '-isystem', str(include), str(src), '-o', str(exe)], check=True)
        return subprocess.run([str(exe)], text=True, capture_output=True)


def main():
    if len(sys.argv) == 3 and sys.argv[1] == '--expect-bug':
        r = run(sys.argv[2])
        print(r.stdout.strip())
        assert r.returncode == 3, 'negative control did not reproduce the old marker bug'
        print('Negative control: old revision reproduces the minimap bug')
        return
    assert len(sys.argv) == 1
    r = run(None)
    print(r.stdout.strip())
    assert r.returncode == 0, r.stderr
    print('Mac minimap: one proven arrow per peer, follows movement, expiry/rejoin cleanup, no foreign removal, story marker proven PASS')


if __name__ == '__main__':
    main()
