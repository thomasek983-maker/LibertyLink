#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Actual Mac/Windows animated grant readiness lambdas; synthetic readbacks."""
import os
from pathlib import Path
import subprocess
import tempfile
ROOT=Path(__file__).resolve().parents[1]
common=r'''
#include "llmp_host_car.h"
#include <cassert>
#include <initializer_list>
using namespace llmp_native;
struct Avatar{uint32_t ped=23;} a;
struct Peer{uint64_t id=7;} r;
auto now=Clock::now();uint32_t hash=123;
bool owned=true,pool_ok=true,readable=true,in_car=true,write_current=true,write_wheel=true,flip_after_read=false;
uint32_t current=77,wheel=23;unsigned calls=0;
bool ours(const Avatar&){return owned;}
bool grant_pool_usable(uint32_t h,uint32_t m,uint32_t p,bool mode,EntityPoolLayout){assert(h==77&&m==123&&p==23&&mode);return pool_ok;}
struct Grant{template<class R> bool boarding_adoption_ready(uint64_t guest,uint32_t ped,Clock::time_point,R read){assert(guest==7&&ped==23);return read(77,true,{});}} host_car_grants;
int context=0;int* g_c=&context;
constexpr uint32_t IS_CHAR_IN_ANY_CAR=0x71184DA3u,GET_CAR_CHAR_IS_USING=0x21CC647Fu,driver=0x22457083u;
namespace natives {bool Find(int&,uint32_t){return readable;}}
bool B(uint32_t,std::initializer_list<uint32_t>){return in_car;}
uint32_t output[7]{};uint32_t Out(uint32_t p){return p;}uint32_t OutVal(uint32_t p){return output[p];}
void Wr32(uint32_t pos,uint32_t x){output[pos]=x;}
uint32_t N(uint32_t h,std::initializer_list<uint32_t> args){auto p=args.begin();++calls;
 if(h==GET_CAR_CHAR_IS_USING&&write_current)output[p[1]]=current;
 if(h==driver&&write_wheel)output[p[1]]=wheel;
 if(h==driver&&flip_after_read)owned=false;return 0;}
namespace n{
 using Vehicle=int32_t;using Ped=uint32_t;
 bool handler(uint32_t){return readable;}bool IsCharInAnyCar(Ped){return in_car;}
 template<class T,class H>void invoke(uint32_t h,H,T* dst){++calls;
  if(h==GET_CAR_CHAR_IS_USING&&write_current)*dst=static_cast<T>(current);
  if(h==driver&&write_wheel)*dst=static_cast<T>(wheel);
  if(h==driver&&flip_after_read)owned=false;
 }
}
int main(){
'''
tail=r'''
assert(board_ready()&&calls==2);
calls=0;pool_ok=false;assert(!board_ready()&&!calls);pool_ok=true;
readable=false;assert(!board_ready()&&!calls);readable=true;
in_car=false;assert(!board_ready()&&!calls);in_car=true;
owned=false;assert(!board_ready()&&!calls);owned=true;
write_current=false;assert(!board_ready());write_current=true;
write_wheel=false;assert(!board_ready());write_wheel=true;
current=76;assert(!board_ready());current=77;
wheel=98;assert(!board_ready());wheel=23;
flip_after_read=true;assert(!board_ready());owned=true;flip_after_read=false;
assert(board_ready());
}
'''
for path in ('game-adapters/liberty-pro-max/llmp_native_frame.inc','game-client/native_crossplay.inc'):
 text=(ROOT/path).read_text()
 first=text.index('const auto board_ready=[&]()')
 last=text.index('if(!board_ready())continue;',first)
 gate=text[first:last]
 peer_loop=text.index('host_car_grants.boarding_task_pending')
 assert peer_loop<text.index('dispatch_remote_foot(',peer_loop)
 assert text.index('host_car_grants.note_boarding_task')<first
 assert '&&board_ready();' in text[last:text.index('if(given)',last)]
 assert 'host_car_grants.boarding_retirement_pending' in text[:peer_loop]
 with tempfile.TemporaryDirectory() as name:
  cpp=Path(name)/'actual.cpp';exe=cpp.with_suffix('.exe');cpp.write_text(common+gate+tail)
  subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-Wall','-Wextra','-Werror','-Wno-misleading-indentation','-Wno-unused-variable',
                 '-isystem',str(ROOT/'game-adapters/liberty-pro-max'),str(cpp),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
 print(path+': actual reciprocal readback gate, sentinel/mismatch/conflict/identity loss and pre-adopt recheck PASS')
