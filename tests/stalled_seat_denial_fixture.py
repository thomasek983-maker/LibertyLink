#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""A passenger is put out of a car only over an answer to this very ride.

Real Client and UDP socket, and the exact adapter lines which eject the local
player. After a stall the socket still holds the relay's answers to poses from
before the ride; read late they are contact at best, not a refused seat.
"""
import os
from pathlib import Path
import subprocess
import tempfile
ROOT=Path(__file__).resolve().parents[1]
def lines(path,ride_begin):
    s=(ROOT/path).read_text()
    i=s.index('const bool denied=client.passenger_denied(');j=s.index('riding=0;}',i)+len('riding=0;}')
    return s[i:j]
win=lines('game-client/native_crossplay.inc',0);mac=lines('game-adapters/liberty-pro-max/llmp_native_frame.inc',0)
assert 'WarpCharFromCarToCoord' in win and 'exit_car' in mac
common=r'''
#include "llmp_native_net.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <functional>
using namespace llmp_native;using namespace std::chrono_literals;
static int ejected;
namespace n{struct Vector3{float x,y,z;};static void WarpCharFromCarToCoord(uint32_t,Vector3){++ejected;}}
static struct{uint32_t ped=1;}g;static void exit_car(uint32_t,Pose){++ejected;}
static const Pose foot{1,2,3,4};
static Pose seat(uint64_t owner,uint32_t n){Pose p=foot;p.car=2;p.owner=owner;p.seat=n;return p;}
struct Game {
 int fd;unsigned port;sockaddr_in from{};Client client;Clock::time_point now=Clock::now();Pose own=foot;
 uint64_t riding=0;uint32_t riding_seat=0;Clock::time_point ride_since{};std::vector<Packet> asked;
 Game(){fd=socket(AF_INET,SOCK_DGRAM,0);sockaddr_in a{};a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);assert(!bind(fd,reinterpret_cast<sockaddr*>(&a),sizeof a));socklen_t l=sizeof a;assert(!getsockname(fd,reinterpret_cast<sockaddr*>(&a),&l));port=ntohs(a.sin_port);ejected=0;}
 ~Game(){close(fd);}
 // One adapter frame: ride bookkeeping, session tick, then the denial lines.
 void frame(std::chrono::milliseconds dt=16ms){now+=dt;[[maybe_unused]] const uint32_t me=1;
  if(own.seat){if(riding!=own.owner||riding_seat!=own.seat){riding=own.owner;riding_seat=own.seat;ride_since=now;}}else{riding=0;riding_seat=0;}
  client.tick(own,now,"127.0.0.1",port);
  DENIAL
  for(;;){uint8_t b[1500];socklen_t l=sizeof from;const auto got=recvfrom(fd,b,sizeof b,MSG_DONTWAIT,reinterpret_cast<sockaddr*>(&from),&l);if(got<0)break;if(got==52&&!std::memcmp(b,"LLN3UP00",8)){Packet p{};std::copy_n(b,p.size(),p.begin());asked.push_back(p);}}}
 void send(uint32_t seq,Pose p){auto b=packet(client.identity(),seq,p);std::memcpy(b.data(),"LLN3DN00",8);assert(sendto(fd,b.data(),b.size(),0,reinterpret_cast<sockaddr*>(&from),sizeof from)==52);}
 // The relay: accepts every claim, or answers that the seat was not granted.
 void answer(bool grant=true){for(const auto& p:asked)send(get32(p,16),grant?pose(p):foot);asked.clear();}
 void play(std::chrono::milliseconds d,bool grant=true){for(const auto end=now+d;now<end;){frame();answer(grant);}}
 // Frames until the last one sent a pose, whose answer is not read yet.
 uint32_t until_sent(){asked.clear();for(;;){frame();if(!asked.empty())return get32(asked.back(),16);}}
};
int main(){int failed=0;const auto check=[&](bool ok,const char* what,long long ms=0){if(!ok){++failed;std::fprintf(stderr,"FAILED NAME: %s (%lld ms)\n",what,ms);}};
 for(const auto stall:{450ms,1000ms,2900ms}){
  // On foot, the answer is under way, the player gets in, then a stall. The
  // relay has not even seen the claim.
  {Game w;w.play(1s);w.until_sent();const auto before=w.asked;w.own=seat(9,1);w.frame(1ms);assert(w.asked.size()==before.size()); // one pose per 50 ms: no claim sent yet
   w.answer();
   w.frame(stall);check(!ejected,"put out over an answer from before the ride",stall.count());w.answer();w.play(1s);check(!ejected&&w.client.acknowledged.seat==1,"granted ride goes on",stall.count());}
  // The relay takes back the seat in the car just left; the new ride is not it.
  {Game w;w.own=seat(9,1);w.play(1s);const auto old=w.until_sent();w.answer();w.frame();assert(w.client.acknowledged.seat==1);w.asked.clear();
   w.own=seat(8,2);w.frame(1ms);assert(w.asked.empty());w.send(old,foot);
   w.frame(stall);check(!ejected,"put out over the previous car's seat",stall.count());w.answer();w.play(1s);check(!ejected&&w.client.acknowledged.owner==8,"new ride goes on",stall.count());}
  // A refusal without a named vehicle incarnation cannot authorize native movement.
  {Game w;w.play(1s);w.own=seat(9,1);w.play(600ms);w.until_sent();w.answer(false);w.frame(stall);check(!ejected,"legacy refused claim must not trigger native ejection",stall.count());}
 }
 // No verified vehicle generation (legacy transport): no auto-ejection.
 {Game w;w.play(1s);w.own=seat(9,1);w.play(390ms,false);check(!ejected,"grace period");w.play(150ms,false);check(!ejected,"legacy refused seat cannot authorize native ejection");}
 // Granted, then taken back for the same pose while riding.
 {Game w;w.play(1s);w.own=seat(9,1);w.play(1s);const auto last=w.until_sent();w.answer();w.frame();check(!ejected,"granted");w.send(last,foot);w.frame();check(!ejected,"legacy revoked seat cannot authorize native ejection");}
 if(!failed)std::puts("NAME: legacy stale/refused seat never grants native movement PASS");return failed!=0;
}
'''
failed=0
for name,text in (('Windows',win),('Mac',mac)):
    with tempfile.TemporaryDirectory() as td:
        p=Path(td)/'seat.cpp';exe=Path(td)/'seat';p.write_text(common.replace('DENIAL',text).replace('NAME',name))
        subprocess.run([os.environ.get('CXX','clang++'),'-std=c++20','-I'+str(ROOT/'game-adapters/liberty-pro-max'),str(p),'-o',str(exe)],check=True)
        failed|=subprocess.run([str(exe)]).returncode
raise SystemExit(bool(failed))
