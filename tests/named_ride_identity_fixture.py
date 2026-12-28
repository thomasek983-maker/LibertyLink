#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Actual adapter ride bookkeeping and denial against the real C++ UDP client. No GTA native execution."""
import os,re,subprocess,tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
fake=(ROOT/'tests/host_car_return_client_test.cpp').read_text().split('int main(){',1)[0].replace('"../game-adapters/liberty-pro-max/llmp_native_net.h"','"llmp_native_net.h"')
common=fake+r'''
static int ejected=0;
namespace n {struct Vector3{float x,y,z;};static void WarpCharFromCarToCoord(uint32_t,Vector3){++ejected;}}
static struct{uint32_t ped=1;} g;static void exit_car(uint32_t,Pose){++ejected;}
struct NamedGame{
 FakeRelay r;Client client;Clock::time_point now=Clock::now();Pose own{1,2,3,4};uint64_t riding=0,riding_session=0;uint32_t riding_seat=0,riding_kind=0,riding_vehicle=0;Clock::time_point ride_since{};
 // A real UDP client and fake relay receive exact 52/56 byte LLN3 packets.
 // Do not infer named identity from a model or local handle.
 std::vector<std::vector<uint8_t>> asked;
 NamedGame(){r.send_cut=false;ejected=0;}
 void send(uint32_t q,Pose p,bool named){auto b=packet(client.identity(),q,p);std::vector<uint8_t> v(b.begin(),b.end());std::memcpy(v.data(),named?"LLN3DN01":"LLN3DN00",8);if(named){v.resize(56);host_world_put32(v.data()+52,p.car?p.vehicle:0);}r.emit(v);}
 void answer(bool grant=true){for(auto& v:asked){Packet b{};std::copy_n(v.begin(),52,b.begin());auto p=pose(b);if(v.size()==56)p.vehicle=host_world_u32(v.data()+52);send(get32(b,16),grant?p:Pose{1,2,3,4},v.size()==56);}asked.clear();}
 void drain(){for(int i=0;i<256;++i){std::array<uint8_t,1200>b{};AddrLen len=sizeof r.peer;auto n=recvfrom(r.fd,reinterpret_cast<char*>(b.data()),int(b.size()),0,reinterpret_cast<sockaddr*>(&r.peer),&len);if(n<0)break;
 const auto is=[&](const char* m){return !std::memcmp(b.data(),m,8);};
 if(is("LLN3UP00")||is("LLN3UP01")){r.own=get64(b.data()+8);asked.emplace_back(b.begin(),b.begin()+n);r.story();}
 else if(is("LLS1UP01")){std::array<uint8_t,32>q{};std::memcpy(q.data(),"LLR1DN00",8);put64(q.data()+8,r.own);host_world_put32(q.data()+16,host_world_u32(b.data()+17));put64(q.data()+20,r.inc);r.emit(q);}
 else if(is("LLV2QRY0")){std::array<uint8_t,24>q{};std::memcpy(q.data(),"LLV2CAP0",8);put64(q.data()+8,r.own);put64(q.data()+16,r.inc);r.emit(q);}
 }}
 void frame(std::chrono::milliseconds dt=16ms){now+=dt;[[maybe_unused]]const uint32_t me=1;
 RIDE
 client.tick(own,now,"127.0.0.1",r.port);client.send_story_sample(false,now);
 DENIAL
 drain();}
 void play(std::chrono::milliseconds d,bool grant=true){for(auto end=now+d;now<end;){frame();answer(grant);}}
 uint32_t until_named(){asked.clear();for(int i=0;i<100;++i){frame();if(!asked.empty()&&asked.back().size()==56)return host_world_u32(asked.back().data()+16);answer();}assert(false);return 0;}
 Pose seat(uint64_t owner=9,uint32_t seat=1,uint32_t gen=41,uint32_t kind=2){Pose p{1,2,3,4};p.car=kind;p.owner=owner;p.seat=seat;p.vehicle=gen;return p;}
};
int main(){using namespace llmp_native;int failures=0;auto check=[&](bool ok,const char* why){if(!ok){std::fprintf(stderr,"NAME FAIL: %s\n",why);++failures;}};
 // Same owner, same seat, same model, another verified named vehicle instance.
 // Old same-sequence revoke arrives before new attempt can be sent.
 for(int which:{0,1,2,3}){NamedGame g;g.play(2s);assert(g.client.vehicle_identity_ready(g.now));g.own=g.seat();g.play(900ms);auto old=g.until_named();g.answer();g.frame(1ms);assert(g.client.acknowledged.seat==1);g.asked.clear();
  g.own=which==0?g.seat(9,1,42):which==1?g.seat(9,1,41,3):which==2?g.seat(9,2,41):g.seat(8,1,41);g.frame(1ms);assert(g.asked.empty());g.send(old,Pose{1,2,3,4},true);g.frame(1ms);check(!ejected,"old revoke ejected newly changed named ride");g.answer();g.play(500ms);check(!ejected,"granted newly named ride ejected");}
 // Correct, current named claim denied after grace still exits; correct same
 // sequence revoke within source freshness exits too.
 {NamedGame g;g.play(2s);g.own=g.seat();g.play(390ms,false);check(!ejected,"grace period");g.play(160ms,false);check(ejected>0,"current named denial did not eject");}
 {NamedGame g;g.play(2s);g.own=g.seat();g.play(1s);auto q=g.until_named();g.answer();g.frame(1ms);g.send(q,Pose{1,2,3,4},true);g.frame(1ms);check(ejected==1,"same sequence current named revoke did not eject");}
 // Exact age boundary: same sequence at 600 ms is still this named
 // ride's evidence; at 601 ms no native action is allowed.
 for(int age:{600,601}){NamedGame g;g.play(2s);g.own=g.seat();g.play(900ms);auto q=g.until_named();g.answer();g.frame(1ms);g.send(q,Pose{1,2,3,4},true);g.frame(std::chrono::milliseconds(age-1));check(ejected==(age==600),"named same-sequence freshness boundary");}
 // No known serial: not enough authority for a local native ejection.
 {NamedGame g;g.play(2s);g.own=g.seat(9,1,0);g.play(700ms,false);check(!ejected,"unknown generation triggered native ejection");}
 // Refusal stayed queued >600 ms, never authority now; a fresh refused
 // claim afterwards must still produce a legitimate exit.
 {NamedGame g;g.play(2s);g.own=g.seat();g.play(800ms);g.until_named();g.answer(false);g.frame(800ms);check(!ejected,"expired refusal triggered native ejection");g.answer(false);g.play(200ms,false);check(ejected>0,"fresh denial after stale delay did not eject");}
 // Held membership invalidates the old sent pose; same-seq late revoke
 // after resume cannot affect the current car. Fresh denial recovers.
 {NamedGame g;g.play(2s);g.own=g.seat();g.play(800ms);auto q=g.until_named();g.answer();g.frame(1ms);g.now+=100ms;g.client.keep_alive(false,0,g.now);g.drain();g.asked.clear();g.send(q,Pose{1,2,3,4},true);g.frame(16ms);check(!ejected,"held old revoke triggered native ejection");g.answer();g.play(100ms);check(!ejected,"held resume granted ride ejected");}
 // Fresh exact same-sequence revoke ages from the sent sample, not the
 // delayed read. A corrupt feet pose is not the relay's exact refusal.
 {NamedGame g;g.play(2s);g.own=g.seat();g.play(900ms);auto q=g.until_named();g.answer();g.frame(1ms);g.send(q,Pose{1,2,3,4},true);g.frame(650ms);check(!ejected,"expired same sequence revoke triggered ejection");g.answer();g.play(100ms);check(!ejected,"current grant after old revoke ejected");}
 {NamedGame g;g.play(2s);g.own=g.seat();g.play(900ms);auto q=g.until_named();g.send(q,Pose{2,2,3,4},true);g.frame(1ms);check(!ejected,"unmatched coordinates accepted as refusal");g.asked.clear();g.play(100ms);check(!ejected,"current grant after malformed denial ejected");}
 // New UDP identity clears old sent stamps and all authority.
 {NamedGame g;g.play(2s);g.own=g.seat();g.play(900ms);auto q=g.until_named();g.answer();g.frame(1ms);auto prior=g.client.identity();g.client.disconnect();g.asked.clear();g.frame(1ms);assert(g.client.identity()!=prior);g.send(q,Pose{1,2,3,4},true);g.frame(1ms);check(!ejected,"reconnect accepted previous sent sequence");g.answer();g.play(2s);check(!ejected&&g.client.vehicle_identity_ready(g.now),"reconnect granted named ride failed");g.play(200ms,false);check(ejected>0,"current denial after reconnect did not eject");}
 if(!failures)std::puts("NAME actual named current ride rejection/revocation, old/unknown/expired/held guard PASS");return failures!=0;
}
'''
failed=0
for name,path in [('Windows','game-client/native_crossplay.inc'),('Mac','game-adapters/liberty-pro-max/llmp_native_frame.inc')]:
 s=(ROOT/path).read_text();i=s.index('if(own.seat',s.index('static uint64_t riding=0'));j=s.index('ride_since=now',i);# production block may span the following else
 end=s.index('\n',s.index('else{riding=',j));ride=s[i:end];a=s.index('const bool denied=client.passenger_denied(');b=s.index('riding=0;}',a)+len('riding=0;}');denial=s[a:b]
 with tempfile.TemporaryDirectory() as d:
  pp=Path(d)/'case.cpp';pp.write_text(common.replace('RIDE',ride).replace('DENIAL',denial).replace('NAME',name));exe=Path(d)/'case'
  subprocess.run([os.environ.get('CXX','g++'),'-std=c++20','-I'+str(ROOT/'game-adapters/liberty-pro-max'),str(pp),'-o',str(exe)],check=True)
  failed|=subprocess.run([str(exe)]).returncode
raise SystemExit(bool(failed))
