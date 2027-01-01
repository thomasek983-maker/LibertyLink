#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Compiles exact source hook blocks against inert data/mocked send, no engine/network.
from pathlib import Path
import subprocess,tempfile,os,shutil
ROOT=Path(__file__).resolve().parents[1]
NET=(ROOT/'game-adapters/liberty-pro-max/llmp_native_net.h').read_text()
PREFIX=r'''
#include "llmp_menu.h"
#include "llmp_host_world.h"
#include <cassert>
#include <iostream>
#include <cstdarg>
using namespace llmp_native;using namespace std::chrono;using namespace std::chrono_literals;
std::vector<std::string> lines;unsigned ordinary=0;
void capture(const std::string& line){assert(line.size()<512);lines.push_back(line);}
#ifdef LLMP_QA_ENTITY_EVIDENCE
void setup(){qa::install_sink(capture);}
#else
void setup(){}
#endif
bool saw(const std::string& s){return std::any_of(lines.begin(),lines.end(),[&](const auto& l){return l.find(s)!=std::string::npos;});}
void forbid_private(){for(const auto& l:lines){assert(l.find("1234.5")==std::string::npos);assert(l.find("4321.25")==std::string::npos);assert(l.find("192.168.")==std::string::npos);}}
'''
FRAME=r'''
void WarnF(const char*,...){++ordinary;}
namespace qa_log {template<class... T> void info(const char*,T&&...){++ordinary;}}
#define log qa_log
struct Fixture{
 unsigned member_calls=0,cover_calls=0;HostWorldCoverage c{};
 uint64_t identity()const{return 7;}
 HostStoryState story(Clock::time_point)const{return {8,3,false,{}};}
 std::optional<int> host_world_members(Clock::time_point){++member_calls;return 1;}
 std::optional<HostWorldCoverage> host_world_coverage(Clock::time_point){++cover_calls;return c;}
} client;
struct Visual{unsigned calls=0;std::vector<WorldEntity> records;std::vector<WorldEntity> verified_records(){++calls;return records;}} ambient_peds,parked_visuals;
struct Pop{bool thinned(){return false;}}guest_population;
struct Count{size_t count(){return 0;}}traffic_drivers,traffic_passengers;
struct Host{struct Stat{HostCut last=HostCut::Idle;uint32_t peds=0,cars=0;bool confirmed=false;}s;const Stat& stats(){return s;}}host_world;
void frame(Clock::time_point now,bool connected=true,bool car_natives=true){
'''
FRAME_END=r'''
}
int main(){setup();WorldEntity ped{},car{};ped.id=1;ped.owner=8;ped.kind=WorldPed;ped.model=123;ped.x=1234.5;car=ped;car.id=2;car.kind=WorldVehicle;client.c={4,host_world_all,{},{ped,car}};client.c.region.inc=9;client.c.region.host=8;client.c.region.epoch=3;client.c.region.commit=4;client.c.region.flags=host_world_all;ambient_peds.records={ped};
 auto now=Clock::now();frame(now);assert(shared_world_status().offered==2&&shared_world_status().shown==1);assert(client.member_calls==1&&client.cover_calls==1&&ambient_peds.calls==1&&parked_visuals.calls==1&&ordinary==1);
 frame(now+100ms);assert(client.member_calls==2&&client.cover_calls==2&&ambient_peds.calls==2&&parked_visuals.calls==2&&ordinary==1); // no extra cadence
#ifdef LLMP_QA_ENTITY_EVIDENCE
 assert(lines.size()==1&&saw("LLMP QA readback")&&saw("commit=4")&&saw("offered=2 matched=1")&&saw("first_missing=2"));
#else
 assert(lines.empty());
#endif
 forbid_private();std::cout<<"frame readback PASS\n";}
'''
# The composed private Mac cut already guards vehicle readback and uses an RAII status frame.
MAC_FRAME=FRAME.replace('bool car_natives=true){','bool car_natives=true,bool parked_guest_allowed=true){\n MacSharedWorldStatusFrame world_status_frame{shared_world_status()};')
MAC_FRAME=MAC_FRAME.replace('size_t count(){return 0;}','size_t count(){return 1;}')
MAC_FRAME_END=FRAME_END.replace('forbid_private();std::cout',r'''// Closed lane must not read car replicas or credit existing traffic counts.
 parked_visuals.records={car};frame(now+200ms,true,true,false);
 assert(shared_world_status().shown==1&&shared_world_status().drivers==0&&shared_world_status().passengers==0);
 assert(parked_visuals.calls==2&&ambient_peds.calls==3&&ordinary==1);
 frame(now+300ms,true,true,true);assert(shared_world_status().shown==2&&shared_world_status().drivers==1&&shared_world_status().passengers==1);assert(parked_visuals.calls==3&&ambient_peds.calls==4);
 forbid_private();std::cout''')
RSTART=r'''
std::vector<uint8_t> sent_packet;bool send_ok=true;unsigned sends=0;
int fixture_send(int,const char* data,int n,int){++sends;sent_packet.assign(data,data+n);return send_ok?n:-1;}
#define send fixture_send
struct Fixture {
 int fd=3;uint64_t own=7;uint32_t host_world_ack_seq_=0;Clock::time_point host_world_acked_{};bool pending=false;
 struct Snapshot{uint32_t seq=5;std::map<uint64_t,WorldEntity> records;} snapshot;
 HostWorldBinding binding{};
 HostWorldObservation host_world_status(Clock::time_point)const{HostWorldObservation o{};o.incarnation=9;o.host=8;o.epoch=3;o.committed=4;return o;}
 HostStoryState story(Clock::time_point)const{return {8,3,false,{}};}
 auto newest_bound_snapshot(const HostWorldObservation&,Clock::time_point)const{return std::pair{&snapshot,&binding};}
 bool ambient_pending_conflict(uint64_t id)const{return pending&&id==2;}
'''
REND=r'''
};
#undef send
int main(){setup();Fixture f;f.binding.commit=4;f.binding.ids={1,2};WorldEntity a{},b{};a.id=1;a.owner=8;a.kind=WorldPed;a.model=111;a.x=1234.5;b=a;b.id=2;b.kind=WorldVehicle;f.snapshot.records={{1,a},{2,b}};
 auto now=Clock::now();auto wrong_owner=a;wrong_owner.owner=99;assert(f.send_host_world_receipt({wrong_owner,wrong_owner},now)); // ACK uses exact pre-existing predicate, not stricter readback
 assert(sent_packet==host_world_ack(7,9,8,3,1,5,4,{1},2));assert(f.host_world_ack_seq_==1&&f.host_world_acked_==now);
 assert(!f.send_host_world_receipt({a,b},now+100ms)&&sends==1);
 send_ok=false;assert(!f.send_host_world_receipt({a,b},now+2s)&&sends==2&&f.host_world_acked_==now);
 send_ok=true;f.pending=true;assert(f.send_host_world_receipt({a,b},now+3s)&&sends==3);assert(sent_packet==host_world_ack(7,9,8,3,3,5,4,{1},2));
#ifdef LLMP_QA_ENTITY_EVIDENCE
 assert(lines.size()==2&&saw("LLMP QA receipt-sent")&&saw("offered=2 matched=1")&&saw("first_missing=2")&&saw("snapshot=5 ack_seq=1")&&saw("snapshot=5 ack_seq=3")&&!saw("ack_seq=2"));
#else
 assert(lines.empty());
#endif
 forbid_private();std::cout<<"receipt exact packet success/failure PASS\n";}
'''
SSTART=r'''
bool send_ok=true;int fixture_send(int,const char*,int n,int){return send_ok?n:-1;}
#define send fixture_send
struct Fixture {
 int fd=3;uint64_t own=7;uint32_t seq=0,ack_seq=0;Clock::time_point ack{},acknowledged_at{},seat_revoked_at{};bool held_pose_barrier_valid_=false;int rtt=0;Pose acknowledged{},acknowledged_ride_{};
#ifdef LLMP_QA_ENTITY_EVIDENCE
 qa::Scope current_scope{9,8,3,4};qa::Scope qa_scope(Clock::time_point)const{return current_scope;}
#endif
'''
SMID=r'''
 std::array<Sent,64> history{};
 void send_pose(Pose p,Clock::time_point now,bool named=true){++seq;std::array<uint8_t,56> b{};int size=56;
'''
SMID2=r'''
 }
 void echo(uint32_t q,Pose next,Clock::time_point now,bool named=true){const auto& stamp=history[q%history.size()];const bool sent_stamp=stamp.seq==q&&stamp.at!=Clock::time_point{}&&now>=stamp.at&&int32_t(q-seq)<=0;
'''
SEND=r'''
 }
};
#undef send
int main(){setup();Fixture f;auto t=Clock::now();Pose claim{1234.5f,-4321.25f,8,0,3,8,2,11};auto foot=claim;foot.car=foot.seat=foot.vehicle=0;foot.owner=0;
 f.send_pose(claim,t);f.echo(1,claim,t+20ms);assert(f.ack_seq==1&&f.acknowledged.seat==2);
 f.echo(1,foot,t+30ms);assert(f.ack_seq==1&&!f.acknowledged.seat&&f.seat_revoked_at==t+30ms);
 auto driver=claim;driver.seat=0;driver.owner=7;f.send_pose(driver,t+40ms);f.echo(2,foot,t+60ms);assert(f.ack_seq==2&&!f.acknowledged.seat); // not an actual on-foot send
 send_ok=false;f.send_pose(foot,t+70ms);f.echo(3,foot,t+80ms);assert(f.ack_seq==2);send_ok=true;
 f.send_pose(foot,t+90ms);f.echo(4,foot,t+110ms);assert(f.ack_seq==4);
 f.echo(3,claim,t+120ms);assert(f.ack_seq==4&&!f.acknowledged.seat);
#ifdef LLMP_QA_ENTITY_EVIDENCE
 assert(lines.size()==5&&saw("event=claim-sent")&&saw("event=echo-accepted")&&saw("event=echo-revoked")&&saw("event=on-foot-sent")&&saw("event=on-foot-echo")&&!saw("pose_seq=2")&&!saw("pose_seq=3"));
 assert(std::count_if(lines.begin(),lines.end(),[](auto& l){return l.find("pose_seq=4")!=std::string::npos;})==2);
#else
 assert(lines.empty());
#endif
 // Independent reproduced delayed first echo after epoch rollover; still live under existing 3s link timeout.
 Fixture g;g.own=77;g.send_pose(claim,t+10ms);g.echo(1,claim,t+20ms);g.send_pose(claim,t+30ms);g.echo(2,claim,t+40ms);
 g.send_pose(foot,t+50ms);
#ifdef LLMP_QA_ENTITY_EVIDENCE
 g.current_scope={9,8,4,5};
#endif
 g.echo(3,foot,t+1000ms);assert(g.ack_seq==3&&g.ack==t+50ms&&!remote_pose_fresh(g.ack,t+1000ms)&&t+1000ms-g.ack<3s);
#ifdef LLMP_QA_ENTITY_EVIDENCE
 auto find=[&](uint32_t q,const std::string& kind){return std::find_if(lines.begin(),lines.end(),[&](const auto& l){return l.find("peer=77 pose_seq="+std::to_string(q)+" ")!=std::string::npos&&l.find(kind)!=std::string::npos;});};
 auto historic=find(3,"event=historical-echo kind=on-foot-echo evidence=historical stale=1 scope-changed=1");assert(historic!=lines.end()&&historic->find("send_epoch=3 send_cut=4")!=std::string::npos&&historic->find("observe_epoch=4 observe_cut=5 age_ms=950")!=std::string::npos&&historic->find("relay-reset=unverified")!=std::string::npos);assert(find(3,"event=on-foot-echo")==lines.end());
 assert(find(2,"event=echo-accepted")==lines.end()); // identical fresh same tuple/scope dedup
#endif
 g.send_pose(foot,t+1010ms);
#ifdef LLMP_QA_ENTITY_EVIDENCE
 g.current_scope.commit=6;
#endif
 g.echo(4,foot,t+1030ms);assert(g.ack_seq==4);
#ifdef LLMP_QA_ENTITY_EVIDENCE
 auto fresh=find(4,"event=on-foot-echo evidence=current");assert(fresh!=lines.end()&&fresh->find("send_epoch=4 send_cut=5")!=std::string::npos&&fresh->find("observe_epoch=4 observe_cut=6 age_ms=20")!=std::string::npos);
#endif
 g.send_pose(claim,t+1040ms);g.echo(5,claim,t+1641ms);assert(g.ack_seq==5);
#ifdef LLMP_QA_ENTITY_EVIDENCE
 assert(find(5,"event=historical-echo kind=echo-accepted evidence=historical stale=1")!=lines.end()&&find(5,"event=echo-accepted")==lines.end());
#endif
 g.send_pose(claim,t+1650ms);g.echo(6,claim,t+1670ms);assert(g.ack_seq==6);
#ifdef LLMP_QA_ENTITY_EVIDENCE
 assert(find(6,"event=echo-accepted evidence=current")!=lines.end()); // historical did not suppress later current same tuple
 g.current_scope={9,8,0,0};
#endif
 g.send_pose(foot,t+1680ms);
#ifdef LLMP_QA_ENTITY_EVIDENCE
 g.current_scope={9,8,4,6};
#endif
 g.echo(7,foot,t+1700ms);assert(g.ack_seq==7);
#ifdef LLMP_QA_ENTITY_EVIDENCE
 assert(find(7,"event=unknown-echo kind=on-foot-echo evidence=unknown")!=lines.end()&&find(7,"event=on-foot-echo")==lines.end());
#endif
 forbid_private();std::cout<<"seat pose/echo/revoke exact foot provenance, delayed first echo/epoch rollover/dedup PASS\n";}
'''
ROSTER_START=r"""
struct Fixture {std::array<HostSeatRoster,8> host_seat_rosters_{};
 HostStoryState story(Clock::time_point)const{return {8,3,false,{}};}
 void receive(HostSeatPart p,Clock::time_point now){
"""
ROSTER_END=r"""
 }
};
int main(){setup();Fixture f;auto t=Clock::now();HostSeatPart p{9,8,3,4,0,1,{}};
 for(uint8_t i=0;i<5;++i)p.seats.push_back({2,uint32_t(i+1),0x12345678u,i,host_seat_person});
 auto wrong=p;wrong.epoch=5;f.receive(wrong,t);assert(!f.host_seat_rosters_[4].complete()&&lines.empty());
 f.receive(p,t);assert(f.host_seat_rosters_[4].complete());f.receive(p,t+20ms);
 auto bad=p;bad.commit=5;bad.seats[1].serial=bad.seats[0].serial;f.receive(bad,t+1s);assert(f.host_seat_rosters_[5].invalid&&!f.host_seat_rosters_[5].complete());
 auto empty=p;empty.commit=6;empty.seats.clear();f.receive(empty,t+6s);assert(f.host_seat_rosters_[6].complete());
#ifdef LLMP_QA_ENTITY_EVIDENCE
 assert(lines.size()==5&&saw("roster-received (sample)")&&saw("serial=1")&&saw("serial=4")&&!saw("serial=5")&&saw("roster-received empty")&&!saw("commit=5"));
#else
 assert(lines.empty());
#endif
 std::cout<<"roster complete/duplicate/malformed/sampled PASS\n";}
"""
def extract_frame(path):
 s=(ROOT/path).read_text();i=s.rindex('{auto& w=shared_world_status();');j=s.index('\n    // Grant scope',i) if 'liberty-pro-max' in path else s.index('\n}',i);return s[i:j]
def excerpt(first,last):
 i=NET.index(first);return NET[i:NET.index(last,i)]
receipt=excerpt(' bool send_host_world_receipt(',' // Host: fresh receipts')
struct=excerpt(' struct Sent {',' std::array<Sent,64> history{};')
# Only extract struct declaration; preceding/following declarations differ across revisions.
struct=struct[:struct.index(' };')+3] if ' };' in struct else struct[:struct.index('};')+2]
# In current QA struct closes as standalone ' };', default branch preserved.
ride=excerpt(' static bool same_named_ride(','\n')
send_pose=excerpt('#ifdef LLMP_QA_ENTITY_EVIDENCE\n   if(send(fd,reinterpret_cast<const char*>(b.data()),size,0)==size){const auto qa_sent_scope=','   sent=now;}')
echo=excerpt('    if(sent_stamp&&(ack==Clock::time_point{}||int32_t(q-ack_seq)>0))','continue;}')
roster=excerpt('#ifdef LLMP_QA_ENTITY_EVIDENCE\n     const auto h=story(now);if(h.id==p.host&&h.epoch==p.epoch&&!h.active){auto& roster=', '    }continue;')
fixtures={
 'roster':PREFIX+ROSTER_START+roster+ROSTER_END,
 'mac-frame':PREFIX+MAC_FRAME+extract_frame('game-adapters/liberty-pro-max/llmp_native_frame.inc')+MAC_FRAME_END,
 'windows-frame':PREFIX+FRAME+extract_frame('game-client/native_crossplay.inc')+FRAME_END,
 'receipt':PREFIX+RSTART+receipt+REND,
 'seat':PREFIX+SSTART+struct+'\n'+ride+'\n'+SMID+send_pose+SMID2+echo+SEND,
}
with tempfile.TemporaryDirectory(prefix='qa-hooks-') as tmp:
 for name,source in fixtures.items():
  p=Path(tmp)/f'{name}.cpp';p.write_text(source)
  for enabled in (False,True):
   compiler=os.environ.get('CXX','cl' if os.name=='nt' else 'g++')
   compiler_path=shutil.which(compiler)
   if compiler_path is None: raise SystemExit(f'Compiler unavailable: {compiler}; no fallback or test PASS claimed')
   msvc=Path(compiler).name.lower() in ('cl','cl.exe','clang-cl','clang-cl.exe')
   exe=Path(tmp)/(f'{name}-{enabled}.exe' if msvc or os.name=='nt' else f'{name}-{enabled}')
   inc=str(ROOT/'game-adapters/liberty-pro-max')
   if msvc:
    flags=['/DLLMP_QA_ENTITY_EVIDENCE'] if enabled else []
    args=[compiler_path,'/nologo','/std:c++20','/EHsc','/utf-8','/DNOMINMAX','/DWIN32_LEAN_AND_MEAN','/permissive-','/I'+inc,*flags,'/Fe:'+str(exe),'/Fo:'+str(exe.with_suffix('.obj')),str(p),'ws2_32.lib']
   else:
    flags=['-DLLMP_QA_ENTITY_EVIDENCE'] if enabled else []
    args=[compiler_path,'-std=c++20','-O0','-pthread','-I',inc,*flags,str(p),'-o',str(exe)]
   subprocess.run(args,cwd=tmp,check=True)
   output=subprocess.check_output([str(exe)],text=True).strip();print(f'{name} {"QA" if enabled else "default"}: {output}',flush=True)
