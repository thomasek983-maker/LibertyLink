#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compile actual Windows peer radar frame/ownership dispatch, not GTA."""
from pathlib import Path
import os,subprocess,tempfile
ROOT=Path(__file__).resolve().parents[1]
frame=(ROOT/'game-client/native_crossplay.inc').read_text()
def part(a,b):
 i=frame.index(a);return frame[i:frame.index(b,i)]
proof=part('auto proof_ready=[]()','auto retry_peer_clear=')
cleanup=part('auto retry_peer_clear=','static const bool nickname_initialized')
tick=part('if(blip_natives&&proof_ready())peer_map.tick','static PeerMapMarkers waypoint_marks;')
source=r'''
#include "llmp_native_net.h"
#include <cassert>
#include <map>
using namespace llmp_native;
static bool upstream_players_enabled(){return false;}
struct Mark{Pose p{};uint32_t type=4,display=0,sprite=0;int colour=0;};
static std::map<uint32_t,Mark> marks;
static bool byte_result=false;static uint32_t next=100;static int made=0,moved=0,removed=0;static bool skip_colour=false,move_broken=false,delete_broken=false,move_partial=false,coords_unknown=false,recycle_on_style=false;static uint32_t unknown_handle=0;
namespace n {
using Vector3=struct {float x,y,z;};
bool available(){return true;}bool handler(uint32_t){return true;}
template<class R> R invoke(uint32_t hash,uint32_t h){
 if(hash==0x590A6FF4u)return R(marks.count(h));
 assert(marks.count(h));if(hash==0x6A9E5CE5u)return R(marks.at(h).type);
 assert(hash==0x1B731C3Fu);return R(byte_result?(h&0xffffff00u)|uint32_t(marks.at(h).display):uint32_t(marks.at(h).display));
}
void invoke(uint32_t hash,uint32_t h,int* out){assert(hash==0x59B425DAu);*out=marks.at(h).colour;}
void invoke(uint32_t hash,uint32_t h,Vector3* out){assert(hash==0x4C1E75DBu);if(coords_unknown&&h==unknown_handle)return;const auto p=marks.at(h).p;*out={p.x,p.y,p.z};}
void invoke(uint32_t hash,float x,float y,float z,int* out){assert(hash==0x3E7D3074u);*out=int(next++);marks[uint32_t(*out)].p={x,y,z,0};++made;}
void invoke(uint32_t hash,uint32_t h,int v){auto& m=marks.at(h);if(hash==0x3ACC1794u){m.display=v;if(recycle_on_style)m.type=99;}else if(hash==0x6A90123Du)m.sprite=v;else if(hash==0x1D8800E3u){if(!skip_colour)m.colour=v;}else assert(hash==0x2ED90276u);}
void invoke(uint32_t hash,uint32_t h,float x,float y,float z){assert(hash==0x3D91564Eu);if(move_partial)marks.at(h).p.x=(marks.at(h).p.x+x)/2;else if(!move_broken)marks.at(h).p={x,y,z,0};++moved;}
void invoke(uint32_t hash,uint32_t h){assert(hash==0x7BBF3625u);++removed;if(!delete_broken)marks.erase(h);}
}
int main(int argc,char**){byte_result=argc>1;using namespace std::chrono;PeerPlayerMarkers peer_map;struct Client {std::array<Remote,3> peers{};} client;
 bool blip_natives=true,peer_hud=true,peer_radar_pending=false;auto now=Clock::now();auto t=now;auto& p=client.peers[0];p.id=9;p.goal={100,200,30,0};p.seen=now;
'''+proof+cleanup+r'''
 auto step=[&]{if(peer_radar_pending)retry_peer_clear();
'''+tick+r'''
 };
 // A default-colour coordinate is not owned. Correct native must set colour as well as sprite.
 step();assert(made==1&&marks.at(100).sprite==0&&marks.at(100).colour==6&&marks.at(100).display==2);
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
 // Void move failure followed by failed delete and identity replacement.
 marks.clear();p.id=901;p.goal.x=10;p.seen=now=t+10000ms;step();
 move_broken=true;delete_broken=true;p.goal.x=50;p.seen=now=t+10300ms;step();
 assert(marks.size()==1&&marks.begin()->second.p.x==10);
 p.id=902;p.goal.x=80;p.seen=now=t+10600ms;step();
 assert(marks.size()==1&&marks.begin()->second.p.x==10);
 delete_broken=false;p.seen=now=t+10900ms;step();
 assert(marks.size()==1&&marks.begin()->second.p.x==80);
 p.goal.x=120;p.seen=now=t+11200ms;step();
 assert(marks.size()==1&&marks.begin()->second.p.x==120);
 move_broken=false;now=t+12100ms;step();assert(marks.empty());
 // Actual frame's clear path must retain proven arrow + pending reset until
 // the native acknowledges removal, including temporarily unavailable HUD.
 p.id=903;p.goal.x=140;p.seen=now=t+13000ms;step();assert(marks.size()==1);
 delete_broken=true;blip_natives=false;now=t+13300ms;step();
 assert(peer_radar_pending&&marks.size()==1);
 p.id=904;p.goal.x=150;p.seen=now=t+13600ms;blip_natives=true;step();
 assert(peer_radar_pending&&marks.size()==1&&marks.begin()->second.p.x==140);
 delete_broken=false;p.seen=now=t+13900ms;step();assert(!peer_radar_pending&&marks.size()==1&&marks.begin()->second.p.x==150);
 p.seen=now=t+14200ms;step();assert(marks.size()==1&&marks.begin()->second.p.x==150);
 now=t+15100ms;step();assert(marks.empty());
 // Unproven raw allocation + failed immediate cleanup: quarantine until gone.
 skip_colour=delete_broken=true;p.id=905;p.goal.x=50;p.seen=now=t+16000ms;step();assert(marks.size()==1);
 p.id=906;p.goal.x=55;p.seen=now=t+16300ms;step();assert(marks.size()==1&&marks.begin()->second.p.x==50);
 // Unrelated live identity in another slot must still render normally.
 skip_colour=false;auto& other=client.peers[1];other.id=999;other.goal={80,200,30,0};other.seen=now=t+16350ms;step();assert(marks.size()==2);
 other={};
 marks.clear();skip_colour=delete_broken=false;p.seen=now=t+16600ms;step();assert(marks.size()==1&&marks.begin()->second.p.x==55);
 now=t+17300ms;step();assert(marks.empty());
 // Native setter partial position or unreadable coordinates while EXISTS
 // true must not allow duplicate creation across identity change.
 for(int fault=0;fault<2;++fault){p.id=910+fault*10;p.goal.x=10;p.seen=now=t+milliseconds(18000+fault*5000);step();assert(marks.size()==1);
  const uint32_t old=marks.begin()->first;unknown_handle=old;
  move_partial=fault==0;coords_unknown=fault==1;p.goal.x=50;p.seen=now+=300ms;step();
  const float old_x=marks.at(old).p.x;
  move_partial=false;p.id++;p.goal.x=80;p.seen=now+=300ms;step();
  assert(marks.size()==1&&marks.count(old)&&marks.at(old).p.x==old_x);
  auto& different=client.peers[1];different.id=990+fault;different.goal={99,200,30,0};different.seen=p.seen=now+=100ms;step();
  assert(marks.size()==2&&marks.count(old));
  if(fault==0)marks.at(old).type=99;else marks.erase(old);
  coords_unknown=false;different.seen=p.seen=now+=300ms;step();
  assert(marks.size()==size_t(fault==0?3:2)&&bool(marks.count(old))==(fault==0));
  assert(!peer_marker_types.count(old)); // detached quarantine must forget typed witness
  now+=901ms;step();
  if(fault==0){assert(marks.size()==1&&marks.count(old));marks.clear();}
  else assert(marks.empty());
  different={};
 }



 // Native marker explicitly disappears; same peer recovers at latest goal.
 p.id=1001;p.goal.x=10;p.seen=now+=1000ms;step();assert(marks.size()==1);
 marks.clear();p.goal.x=30;p.seen=now+=300ms;step();
 p.goal.x=40;p.seen=now+=20ms;step();assert(marks.size()==1&&marks.begin()->second.p.x==40);
 now+=901ms;step();assert(marks.empty());
 // Existing fresh identity: quarantine then native deletion must forget witness.
 p.id=1009;p.goal.x=15;p.seen=now+=1000ms;step();assert(marks.size()==1);
 const auto old=marks.begin()->first;unknown_handle=old;coords_unknown=true;
 p.goal.x=30;p.seen=now+=300ms;step();assert(peer_marker_types.count(old));
 marks.erase(old);coords_unknown=false;p.goal.x=40;p.seen=now+=300ms;step();
 assert(marks.size()==1&&marks.begin()->second.p.x==40&&!peer_marker_types.count(old));
 now+=901ms;step();assert(marks.empty());
 // Definite foreign type during raw allocation must survive untouched.
 recycle_on_style=true;p.id=1002;p.seen=now+=1000ms;step();recycle_on_style=false;
 assert(marks.size()==1&&marks.begin()->second.type==99);
 now+=901ms;step();assert(marks.size()==1&&marks.begin()->second.type==99);

}
'''
with tempfile.TemporaryDirectory() as d:
 p=Path(d)/'fixture.cpp';p.write_text(source);exe=Path(d)/'fixture'
 subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-Wall','-Wextra','-Werror','-isystem',str(ROOT/'game-adapters/liberty-pro-max'),str(p),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True);subprocess.run([str(exe),'byte-returning-natives'],check=True)
print('Windows actual peer radar dispatch/colour, movement, expiry, rejoin and unproven handle PASS')
