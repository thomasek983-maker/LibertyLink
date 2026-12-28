#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Extract actual Mac tag block/projection; no game or rendering.
Negative control: HUD/screen viewport cannot project the synthetic game point.
The native mock models the separate game viewport documented by GTAC and
used by GTA IV FPV's camera test. It is not evidence of live Mac behavior.
"""
from pathlib import Path
import os, subprocess, sys, tempfile
ROOT=Path(__file__).resolve().parents[1]
def part(s,a,b):
    i=s.index(a); return s[i:s.index(b,i)]
def source(rev):
    if rev:
        return subprocess.check_output(['git','-C',str(ROOT),'show',f'{rev}:game-adapters/liberty-pro-max/llmp_native_frame.inc'],text=True)
    return (ROOT/'game-adapters/liberty-pro-max/llmp_native_frame.inc').read_text()
def run(rev):
    s=source(rev)
    current='bool LLMPPeerTagProject(' in s
    helper=part(s,'bool LLMPPeerTagProject(','// Pause menu or cutscene') if current else ''
    body=part(s,'    if(peer_hud&&tag_native&&draw_ready){','    static auto peer_hud_report=' if current else '    const auto current_ped_model=')
    cpp=r'''
#include "llmp_native_net.h"
#include <cassert>
#include <cstdio>
#include <vector>
#include <initializer_list>
using namespace llmp_native;
struct Ctx{};Ctx ctx;Ctx* g_c=&ctx;
static bool game_viewport_present=true,active=true,write_viewport=true,write_projection=true,offscreen=false,projection_failure=false;
namespace natives {bool Find(Ctx&,uint32_t h){return h!=0x57F7558Bu||game_viewport_present;}}
uint32_t outs[8]{};uint32_t Out(int i){return unsigned(i);}uint32_t OutVal(int i){return outs[i];}void Wr32(uint32_t i,uint32_t v){outs[i]=v;}
uint32_t Bits(float f){return fbits(f);}float Float(uint32_t f){return unbits(f);}
constexpr uint32_t coords=0x2B5C06E6u;
constexpr uint32_t game_viewport=23,screen_viewport=11;
uint32_t N(uint32_t h,std::initializer_list<uint32_t> v){
 std::vector<uint32_t> a(v);
 switch(h){
  case 0x57F7558Bu:if(write_viewport)Wr32(a[0],game_viewport);break;
  case 0x25271044u:Wr32(a[0],screen_viewport);break;
  case coords: assert(a[0]==42);Wr32(a[1],Bits(10));Wr32(a[2],Bits(20));Wr32(a[3],Bits(5));break;
  default: assert(false);
 }
 return 0;
}
bool B(uint32_t h,std::initializer_list<uint32_t> v){
 std::vector<uint32_t> a(v);
 if(h==0x5D2B2A9Au)return active&&a[0]==game_viewport;
 assert(h==0x287A49A5u&&a.size()==6);
 if(a[3]!=game_viewport||projection_failure)return false;
 assert(Float(a[0])==10.f&&Float(a[1])==20.f&&std::abs(Float(a[2])-6.35f)<.001f);
 if(write_projection){Wr32(a[4],Bits(offscreen?-.1f:.5f));Wr32(a[5],Bits(.5f));}
 return true;
}
''' + helper + r'''
struct Avatar{uint64_t id=0;uint32_t ped=0;bool owned=false;};
struct Client{std::array<Remote,3> peers{};}client;
std::array<Avatar,3> avatars{};
bool ours(const Avatar& a){return a.owned;}
bool peer_hud=true,tag_native=true,draw_ready=true;
unsigned g_line=0;constexpr unsigned kLinesPerBank=64;
unsigned rects=0,peer_tags_submitted=0;std::vector<std::string> labels;
void Rect(float,float,float,float,unsigned,unsigned,unsigned,unsigned){++rects;}
void Text(float,float,const std::string& name,float,unsigned,unsigned,unsigned){labels.push_back(name);++g_line;}
void step(Clock::time_point now){rects=0;labels.clear();peer_tags_submitted=0;
''' + body + r'''
}
int main(){
 auto now=Clock::now();auto& r=client.peers[0];r.id=91;r.goal={10,20,5,0};r.seen=now;r.nickname="Tom-1";r.named_at=now;avatars[0]={91,42,true};
 step(now);if(labels!=std::vector<std::string>{"Tom-1"}||rects!=2){std::puts("game-world projection missing");return 3;}
 g_line=0;avatars[0].owned=false;step(now);assert(labels.empty()&&!rects);avatars[0].owned=true;
 avatars[0].id=92;step(now);assert(labels.empty()&&!rects);avatars[0].id=91;
 r.goal.x=100;step(now);assert(labels.empty()&&!rects);r.goal.x=10;
 r.seen=now-std::chrono::seconds(1);step(now);assert(labels.empty()&&!rects);r.seen=now;
 r.nickname="bad ~format";step(now);assert(labels==std::vector<std::string>{"PLAYER 1"});r.nickname="Tom-1";g_line=0;
 game_viewport_present=false;step(now);assert(labels.empty()&&!rects);game_viewport_present=true;
 active=false;step(now);assert(labels.empty()&&!rects);active=true;
 write_viewport=false;step(now);assert(labels.empty()&&!rects);write_viewport=true;
 write_projection=false;step(now);assert(labels.empty()&&!rects);write_projection=true;
 offscreen=true;step(now);assert(labels.empty()&&!rects);offscreen=false;
 projection_failure=true;step(now);assert(labels.empty()&&!rects);projection_failure=false;
 g_line=kLinesPerBank;step(now);assert(labels.empty()&&!rects);g_line=0;
 peer_hud=false;step(now);assert(labels.empty()&&!rects);
 std::puts("game viewport, stale/foreign entity, name sanitization, unread/inactive projection, text budget and disconnected HUD PASS");return 0;
}
'''
    with tempfile.TemporaryDirectory() as d:
        path=Path(d)/'fixture.cpp';path.write_text(cpp);exe=Path(d)/'fixture'
        subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-Wall','-Wextra','-Werror','-isystem',str(ROOT/'game-adapters/liberty-pro-max'),str(path),'-o',str(exe)],check=True)
        return subprocess.run([str(exe)],capture_output=True,text=True)
if __name__=='__main__':
    rev=sys.argv[2] if len(sys.argv)==3 and sys.argv[1]=='--expect-bug' else None
    assert len(sys.argv)==1 or rev
    r=run(rev);print(r.stdout.strip());assert r.returncode==(3 if rev else 0),r.stderr
    if rev:print('Negative control: frozen source fails separate synthetic game viewport')
