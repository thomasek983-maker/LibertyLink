#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compile both actual waypoint capture and marker frames against mock natives."""
from pathlib import Path
import os,subprocess,tempfile
R=Path(__file__).resolve().parents[1]
common=r'''
#include "llmp_native_net.h"
#include <cassert>
#include <map>
using namespace llmp_native;
struct Mark{Pose p{};uint32_t type=4,display=0,sprite=0;int colour=0;};static std::map<uint32_t,Mark> marks;static uint32_t next=100,first=0,returned=0;static unsigned made=0,moved=0,removed=0,styled=0;static bool delete_broken=false,move_broken=false,no_coords=false,recycle_style=false,skip_colour=false,change_first=false,proof=true;static uint32_t unknown=0;static std::unordered_map<uint32_t,std::pair<uint32_t,bool>> peer_marker_types;
struct Client{HostWaypoint wp{};bool host=false,sent_present=false;Pose sent{};HostWaypoint waypoint(Clock::time_point)const{return wp;}uint64_t identity()const{return 2;}bool waypoint_due(Clock::time_point){return true;}HostStoryState story(Clock::time_point now){return {host?2u:1u,1,false,now};}void send_waypoint(bool present,Pose p,Clock::time_point){sent_present=present;sent=p;}}client;
struct Menu{bool active(){return true;}}menu;
void style(uint32_t hash,uint32_t h,int v){auto& m=marks.at(h);if(hash==0x3ACC1794u){m.display=v;if(recycle_style)m.type=99;}else if(hash==0x6A90123Du)m.sprite=v;else if(hash==0x1D8800E3u){if(!skip_colour)m.colour=v;}else assert(hash==0x2ED90276u);++styled;}
void move(uint32_t h,Pose p){if(!move_broken)marks.at(h).p=p;++moved;}
void erase(uint32_t h){++removed;if(!delete_broken)marks.erase(h);}
'''
win=r'''
namespace n {using Vector3=struct{float x,y,z;};bool handler(uint32_t){return proof;}template<class R> R invoke(uint32_t hash,uint32_t h){if(hash==0x3BD729E9u)return R(first);if(hash==0x590A6FF4u)return R(marks.count(h));if(hash==0x6A9E5CE5u)return R(marks.at(h).type);assert(hash==0x1B731C3Fu);return R(marks.at(h).display);}void invoke(uint32_t hash,uint32_t h,int* out){assert(hash==0x59B425DAu);*out=marks.at(h).colour;}void invoke(uint32_t hash,uint32_t h,Vector3* out){assert(hash==0x4C1E75DBu);if(no_coords&&h==unknown)return;const auto p=marks.at(h).p;*out={p.x,p.y,p.z};if(change_first)first=0;}void invoke(uint32_t hash,float x,float y,float z,int* out){assert(hash==0x3E7D3074u);if(returned){*out=int(returned);return;}*out=int(next++);marks[uint32_t(*out)].p={x,y,z,0};++made;}void invoke(uint32_t hash,uint32_t h,int v){style(hash,h,v);}void invoke(uint32_t hash,uint32_t h,float x,float y,float z){assert(hash==0x3D91564Eu);move(h,{x,y,z,0});}void invoke(uint32_t hash,uint32_t h){assert(hash==0x7BBF3625u);erase(h);}}
auto proof_ready=[](){return proof;};
'''
mac=r'''
static int ctx=0;static int* g_c=&ctx;namespace natives{bool Find(int&,uint32_t){return proof;}}bool LLMPPeerRadarProofReady(){return proof;}auto& LLMPPeerRadarTypes(){return peer_marker_types;}bool LLMPPeerRadarTracks(uint32_t h){return peer_marker_types.contains(h);}
static uint32_t out[8]{};uint32_t Out(unsigned i){return i;}void Wr32(uint32_t i,uint32_t v){out[i]=v;}uint32_t OutVal(unsigned i){return out[i];}uint32_t Bits(float f){return fbits(f);}float Float(uint32_t bits){return unbits(bits);}bool B(uint32_t hash,std::initializer_list<uint32_t> args){assert(hash==0x590A6FF4u);return marks.count(*args.begin());}uint32_t N(uint32_t hash,std::initializer_list<uint32_t> args){auto a=args.begin();if(hash==0x3BD729E9u)return first;if(hash==0x3E7D3074u){if(returned){out[a[3]]=returned;return 0;}out[a[3]]=next++;marks[out[a[3]]].p={unbits(a[0]),unbits(a[1]),unbits(a[2]),0};++made;return 0;}auto& m=marks.at(a[0]);if(hash==0x6A9E5CE5u)return m.type;if(hash==0x1B731C3Fu)return m.display;if(hash==0x59B425DAu){out[a[1]]=uint32_t(m.colour);return 0;}if(hash==0x4C1E75DBu){if(no_coords&&a[0]==unknown)return 0;out[a[1]]=Bits(m.p.x);out[a[1]+1]=Bits(m.p.y);out[a[1]+2]=Bits(m.p.z);if(change_first)first=0;return 0;}if(hash==0x3D91564Eu)move(a[0],{unbits(a[1]),unbits(a[2]),unbits(a[3]),0});else if(hash==0x7BBF3625u)erase(a[0]);else style(hash,a[0],int(a[1]));return 0;}
'''
for platform,rel,stub in [('mac','game-adapters/liberty-pro-max/llmp_native_frame.inc',mac),('win','game-client/native_crossplay.inc',win)]:
 s=(R/rel).read_text();i=s.index('static WaypointMarkerWitness waypoint_witness;');capture=s[i:min(s.index('if(menu.active()&&client.identity()){',i),s.index('HostPeerFrameCut ped_frame_cut',i))];i=s.index('static PeerMapMarkers waypoint_marks;');block=s[i:s.index('static MissionCoordinateMarkers mission_route_marks',i)]
 source=common+stub+r'''int main(){using namespace std::chrono;bool connected=true,blip_natives=true,module_gps_allowed=true;auto now=Clock::now();auto t=now;client.wp={1,1,true,{10,20,3,0},now};auto step=[&]{'''+capture+block+r'''};auto fresh=[&](uint64_t id,float x){client.wp={id,1,true,{x,20,3,0},now};};step();assert(made==1&&marks.at(100).sprite==8&&marks.at(100).colour==waypoint_marker_colour&&marks.at(100).display==2);
 now=t+300ms;fresh(1,30);step();assert(moved==1&&marks.at(100).p.x==30);
 marks.at(100).type=99;now+=300ms;fresh(1,50);step();assert(moved==1&&marks.at(100).p.x==30);client.wp.present=false;now+=300ms;step();assert(removed==0&&marks.count(100));marks.clear();
 // A failed move/delete cannot produce two arrows across host migration.
 now+=300ms;fresh(3,10);step();auto old=next-1;move_broken=delete_broken=true;now+=300ms;fresh(3,40);step();assert(marks.size()==1&&marks.at(old).p.x==10);now+=300ms;fresh(4,70);step();assert(marks.size()==1&&marks.count(old));delete_broken=move_broken=false;now+=300ms;fresh(4,70);step();assert(marks.size()==1&&marks.begin()->second.p.x==70);
 // No known proof: retain old arrow, do not allocate another. Once available
 // retire before admitting a new host; failed delete remains quarantined.
 proof=false;client.wp.present=false;now+=300ms;step();assert(marks.size()==1);proof=true;delete_broken=true;now+=300ms;fresh(5,80);step();assert(marks.size()==1&&marks.begin()->second.p.x==70);delete_broken=false;now+=300ms;fresh(5,80);step();assert(marks.size()==1&&marks.begin()->second.p.x==80);client.wp.present=false;now+=300ms;step();assert(marks.empty());
 // An unreadable fresh allocation is never styled or deleted; no duplicate
 // until it disappears. A recycled type during styling stops remaining writes.
 no_coords=true;unknown=next;unsigned style0=styled,remove0=removed;now+=300ms;fresh(6,10);step();assert(marks.size()==1&&styled==style0&&removed==remove0);now+=300ms;fresh(7,20);step();assert(marks.size()==1);marks.clear();no_coords=false;now+=300ms;fresh(7,20);step();assert(marks.size()==1&&marks.begin()->second.p.x==20);client.wp.present=false;now+=300ms;step();assert(marks.empty());
 recycle_style=true;style0=styled;remove0=removed;now+=300ms;fresh(8,10);step();recycle_style=false;assert(marks.size()==1&&marks.begin()->second.type==99&&styled==style0+1&&removed==remove0);client.wp.present=false;now+=300ms;step();assert(marks.size()==1&&removed==remove0);marks.clear();
 // Failed colour with proven fresh raw identity may be cleaned once; a failed
 // cleanup blocks replacement until explicit disappearance.
 skip_colour=delete_broken=true;now+=300ms;fresh(9,10);step();assert(marks.size()==1);now+=300ms;fresh(10,20);step();assert(marks.size()==1);marks.clear();skip_colour=delete_broken=false;now+=300ms;fresh(10,20);step();assert(marks.size()==1);auto remote=marks.begin()->first;
 // Host capture must not report the remote marker upon host migration.
 client.host=true;first=remote;client.wp.present=false;now+=300ms;step();assert(!client.sent_present&&marks.empty());
 marks[1].p={0,0,0,0};first=1;now+=300ms;step();assert(client.sent_present&&client.sent.x==0);no_coords=true;unknown=1;now+=300ms;step();assert(!client.sent_present);no_coords=false;change_first=true;first=1;now+=300ms;step();assert(!client.sent_present);change_first=false;first=1;peer_marker_types[1]={4,false};now+=300ms;step();assert(!client.sent_present);assert(marks.count(1));
 // A raw allocation aliasing a known local or player marker is quarantined
 // without style/delete, not treated as an ordinary new owned handle.
 client.host=false;peer_marker_types.clear();marks.clear();marks[11].p={15,20,3,0};first=11;returned=11;style0=styled;remove0=removed;now+=300ms;fresh(12,15);step();assert(styled==style0&&removed==remove0&&marks.size()==1);returned=0;now+=300ms;fresh(13,20);step();assert(marks.size()==1&&marks.count(11));marks.clear();first=0;now+=300ms;fresh(13,20);step();assert(marks.size()==1);client.wp.present=false;now+=300ms;step();assert(marks.empty());
 marks[12].p={15,20,3,0};peer_marker_types[12]={4,false};returned=12;style0=styled;remove0=removed;now+=300ms;fresh(14,15);step();assert(styled==style0&&removed==remove0&&marks.size()==1);returned=0;now+=300ms;fresh(15,20);step();assert(marks.size()==1&&marks.count(12));marks.clear();peer_marker_types.clear();now+=300ms;fresh(15,20);step();assert(marks.size()==1);client.wp.present=false;now+=300ms;step();assert(marks.empty());
}'''
 with tempfile.TemporaryDirectory() as d:
  path=Path(d)/'fixture.cpp';path.write_text(source);exe=Path(d)/'fixture';subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-Wall','-Wextra','-Werror','-Wno-misleading-indentation','-isystem',str(R/'game-adapters/liberty-pro-max'),str(path),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
 print(platform,'actual waypoint capture, typed ownership, foreign/unknown/failed delete, fresh recovery and no duplicates PASS')
