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
    matches = part(frame, 'std::unordered_map<uint32_t,uint32_t>& LLMPPeerRadarTypes()' if typed else 'bool LLMPPeerRadarMatches(', 'void LLMPPeerRadarClear(')
    radar_call = part(frame, 'LLMPPeerRadar().tick(client.peers,peer_hud,now,', ',LLMPPeerRadarMatches);')
    radar_lambdas = radar_call[len('LLMPPeerRadar().tick(client.peers,peer_hud,now,'):]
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
static std::map<uint32_t,Blip> blips;static uint32_t next=40;static bool colour_broken=false;
struct Ctx{};Ctx ctx;Ctx* g_c=&ctx;namespace natives{bool Find(Ctx&,uint32_t){return true;}}
static uint32_t outs[8]{};uint32_t Out(int i){return unsigned(i);}uint32_t OutVal(int i){return outs[i];}void Wr32(uint32_t i,uint32_t v){outs[i]=v;}
uint32_t Bits(float f){return fbits(f);}float Float(uint32_t f){return unbits(f);}
bool B(uint32_t h,std::initializer_list<uint32_t> v){assert(h==0x590A6FF4u);return blips.count(*v.begin())!=0;} // DOES_BLIP_EXIST
uint32_t N(uint32_t h,std::initializer_list<uint32_t> v){std::vector<uint32_t> a(v);
 if(h==0x3E7D3074u){const uint32_t id=++next;blips[id]={Float(a[0]),Float(a[1]),Float(a[2])};Wr32(a[3],id);return 0;} // ADD_BLIP_FOR_COORD
 auto& b=blips.at(a[0]);
 switch(h){
 case 0x3ACC1794u:b.display=a[1];return 0;                       // CHANGE_BLIP_DISPLAY
 case 0x6A90123Du:b.sprite=int(a[1]);return 0;                   // CHANGE_BLIP_SPRITE
 case 0x1D8800E3u:if(!colour_broken)b.colour=int(a[1]);return 0; // CHANGE_BLIP_COLOUR
 case 0x2ED90276u:return 0;                                      // CHANGE_BLIP_SCALE / flag
 case 0x59B425DAu:Wr32(a[1],uint32_t(b.colour));return 0;        // GET_BLIP_COLOUR
 case 0x4C1E75DBu:Wr32(a[1],Bits(b.x));Wr32(a[1]+1,Bits(b.y));Wr32(a[1]+2,Bits(b.z));return 0; // GET_BLIP_COORDS
 case 0x3D91564Eu:b.x=Float(a[1]);b.y=Float(a[2]);b.z=Float(a[3]);return 0; // CHANGE_BLIP_COORDS
 case 0x1B731C3Fu:return b.display;                              // GET_BLIP_INFO_ID_DISPLAY
 case 0x6A9E5CE5u:return b.type;                                 // GET_BLIP_INFO_ID_TYPE
 case 0x7BBF3625u:blips.erase(a[0]);return 0;                    // REMOVE_BLIP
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
            for name in ('llmp_chat.h', 'llmp_social.h'):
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
