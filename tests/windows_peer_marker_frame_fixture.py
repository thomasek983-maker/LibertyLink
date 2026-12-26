#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compile actual Windows peer radar frame/ownership dispatch, not GTA."""
from pathlib import Path
import os,subprocess,tempfile
ROOT=Path(__file__).resolve().parents[1]
frame=(ROOT/'game-client/native_crossplay.inc').read_text()
def part(a,b):
 i=frame.index(a);return frame[i:frame.index(b,i)]
proof=part('auto proof_ready=[]()','auto clear_peer_map=')
tick=part('if(blip_natives&&proof_ready())peer_map.tick','static PeerMapMarkers waypoint_marks;')
source=r'''
#include "llmp_native_net.h"
#include <cassert>
#include <map>
using namespace llmp_native;
struct Mark{Pose p{};uint32_t type=4,display=0,sprite=0;int colour=0;};
static std::map<uint32_t,Mark> marks;
static uint32_t next=100;static int made=0,moved=0,removed=0;static bool skip_colour=false;
namespace n {
using Vector3=struct {float x,y,z;};
bool available(){return true;}bool handler(uint32_t){return true;}
template<class R> R invoke(uint32_t hash,uint32_t h){
 if(hash==0x590A6FF4u)return R(marks.count(h));
 assert(marks.count(h));if(hash==0x6A9E5CE5u)return R(marks.at(h).type);
 assert(hash==0x1B731C3Fu);return R(marks.at(h).display);
}
void invoke(uint32_t hash,uint32_t h,int* out){assert(hash==0x59B425DAu);*out=marks.at(h).colour;}
void invoke(uint32_t hash,uint32_t h,Vector3* out){assert(hash==0x4C1E75DBu);const auto p=marks.at(h).p;*out={p.x,p.y,p.z};}
void invoke(uint32_t hash,float x,float y,float z,int* out){assert(hash==0x3E7D3074u);*out=int(next++);marks[uint32_t(*out)].p={x,y,z,0};++made;}
void invoke(uint32_t hash,uint32_t h,int v){auto& m=marks.at(h);if(hash==0x3ACC1794u)m.display=v;else if(hash==0x6A90123Du)m.sprite=v;else if(hash==0x1D8800E3u){if(!skip_colour)m.colour=v;}else assert(hash==0x2ED90276u);}
void invoke(uint32_t hash,uint32_t h,float x,float y,float z){assert(hash==0x3D91564Eu);marks.at(h).p={x,y,z,0};++moved;}
void invoke(uint32_t hash,uint32_t h){assert(hash==0x7BBF3625u);++removed;marks.erase(h);}
}
int main(){using namespace std::chrono;PeerPlayerMarkers peer_map;struct Client {std::array<Remote,3> peers{};} client;
 bool blip_natives=true,peer_hud=true;auto now=Clock::now();auto t=now;auto& p=client.peers[0];p.id=9;p.goal={100,200,30,0};p.seen=now;
'''+proof+r'''
 auto clear_peer_map=[&]{peer_map.clear(peer_remove,peer_matches);peer_marker_types.clear();};
 auto step=[&]{
'''+tick+r'''
 };
 // A default-colour coordinate is not owned. Correct native must set colour as well as sprite.
 step();assert(made==1&&marks.at(100).sprite==6&&marks.at(100).colour==6&&marks.at(100).display==2);
 p.goal.x=120;p.seen=now=t+300ms;step();assert(moved==1&&marks.at(100).p.x==120&&marks.size()==1);
 now=t+901ms;step();assert(removed==1&&marks.empty());
 p.seen=now=t+1000ms;step();assert(made==2&&marks.size()==1);
 // Recycled/unproven coordinate is not updated/deleted.
 marks.at(101).type=99;p.goal.x=140;p.seen=now=t+1300ms;step();assert(moved==1&&removed==1);
 now=t+2000ms;step();assert(removed==1&&marks.count(101));
 // Five failed-style reconnects: shared raw-handle contract must remove
 // each just-created marker immediately, never leak it or touch foreign 101.
 skip_colour=true;
 for(int retry=0;retry<5;++retry){
  p.id=1000+retry;const auto start=t+milliseconds(2100+1000*retry);
  p.seen=now=start;step();assert(made==3+retry&&removed==2+retry&&marks.size()==1&&marks.count(101));
  p.seen=now=start+300ms;step();assert(made==3+retry&&removed==2+retry&&moved==1);
  now=start+901ms;step();assert(marks.size()==1&&peer_marker_types.empty());
 }
 // A valid style recovers after failure, and a recycled display cannot be touched.
 skip_colour=false;p.id=2000;p.seen=now=t+8000ms;step();const auto live=next-1;
 assert(marks.size()==2&&peer_marker_types.count(live));marks.at(live).display=1;
 p.goal.x=160;p.seen=now=t+8300ms;step();assert(moved==1&&marks.count(live));
 now=t+9001ms;step();assert(marks.size()==2&&peer_marker_types.empty());
}
'''
with tempfile.TemporaryDirectory() as d:
 p=Path(d)/'fixture.cpp';p.write_text(source);exe=Path(d)/'fixture'
 subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-Wall','-Wextra','-Werror','-isystem',str(ROOT/'game-adapters/liberty-pro-max'),str(p),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
print('Windows actual peer radar dispatch/colour, movement, expiry, rejoin and unproven handle PASS')
