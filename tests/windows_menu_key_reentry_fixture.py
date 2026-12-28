#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Windows hotkeys around pause, Alt-Tab and stalls: the actual adapter block.

A key already held when frames come back is no request. F11 would join a
server, F10 start the LAN search, Enter confirm the selected row (leave, stop
hosting, remove player), F12 move the player. Released and pressed again, each
key works at once.
"""
import os
from pathlib import Path
import re
import subprocess
import tempfile

ROOT=Path(__file__).resolve().parents[1]
source=(ROOT/'game-client/native_crossplay.inc').read_text()
def cut(a,b):
    i=source.index(a);j=source.index(b,i);return source[i:j+len(b)]
trainer=cut('struct WindowsTrainerInput {','\n};')
keep=cut('void llmp_native_keep_alive(){','\n}')
held='  if(std::exchange(llmp_native_held,false))'
start=held if held in source else '  trainer_edges.sample(Clock::now()'
i=source.index(start);j=source.index('\n',source.index('  auto key=[&](int vk){',i));block=source[i:j]
assert 'VK_F11' in block and 'join_configured' in block
ride=re.search(r'^ *const bool ride_pressed=.*$',source,re.M).group(0);assert 'VK_F12' in ride or ('physical_f12' in ride and 'VK_F12' in block)
hold=re.search(r'^static bool llmp_native_held=false;.*$',source,re.M)
cpp=r'''
#include "llmp_menu.h"
#include "llmp_minigames.h"
#include <cstdio>
#include <string>
using namespace llmp_native;
static bool physical[256]{};static bool draws=true,cars=true;static uintptr_t hwnd=1;static std::chrono::steady_clock::time_point at=std::chrono::steady_clock::now();
constexpr int VK_F3=0x72,VK_F4=0x73,VK_F10=0x79,VK_F11=0x7a,VK_F12=0x7b;
static short GetAsyncKeyState(int k){return physical[k]?short(0x8000):short(0);}
static uintptr_t LLMPTrainerFocusedWindow(){return hwnd;}
// Pinned iv-coop input.h: an edge needs focus, the state is kept without it.
namespace input{static bool pressed(int k,bool& was){const bool down=physical[k],edge=down&&!was&&hwnd;was=down;return edge;}}
namespace n{static bool handler(uint32_t){return true;}template<class T> T invoke(uint32_t){return T{};}}
namespace log_stub{static void info(const char*){}}
#define log log_stub
static bool llmp_community_requested(){return false;}
struct Session{void keep_alive(std::optional<bool>,uint8_t,Clock::time_point){}};
static Session session;static Session*& session_client(){static Session* p=&session;return p;}
struct TestTrainer{void suspend_ui(){}};
static int joins;struct TestMenu{bool active()const{return false;}bool open()const{return false;}void join_configured(Session&){++joins;}};
'''+trainer+'\n'+(hold.group(0) if hold else '')+'\n'+keep.replace('llmp_native::Client','Session')+r'''
constexpr int action[]={0x0d,0x08,0x25,0x26,0x27,0x28}; // Enter, Backspace, arrows
struct Hits{bool menu[6]{},mini[6]{},f10=false,f3=false,f12=false;int joined=0;
 bool any()const{for(int i=0;i<6;++i)if(menu[i]||mini[i])return true;return f10||f3||f12||joined;}};
static Hits frame(){
 static WindowsTrainerInput trainer_edges;static TestTrainer trainer;static TestMenu menu;static Session client;static bool keys[256]{},mini_keys[256]{},direct_key=false,ride_key=true;const bool connected=true;
 struct Clock{static std::chrono::steady_clock::time_point now(){return at;}};
 const int before=joins;
'''+block+'\n'+r''' bool ride_pressed=false; if(cars){ '''+ride.replace('const bool ride_pressed=','ride_pressed=')+r''' }
 Hits h;h.f10=key(VK_F10);h.f3=f3;h.f12=ride_pressed;for(int i=0;i<6;++i){h.menu[i]=draws&&key(action[i]);h.mini[i]=mini_input.pressed(action[i]);}h.joined=joins-before;return h;
}
static bool hit(const Hits& h,int k){if(k==VK_F10)return h.f10;if(k==VK_F3)return h.f3;if(k==VK_F11)return h.joined==1;if(k==VK_F12)return h.f12;for(int i=0;i<6;++i)if(action[i]==k)return h.menu[i]&&h.mini[i];return false;}
int main(){
 int failed=0;const auto check=[&](bool ok,const char* what,int key){if(!ok){++failed;std::fprintf(stderr,"FAILED: %s (key 0x%02x)\n",what,unsigned(key));}};
 const auto play=[&](int count){Hits all{};for(int i=0;i<count;++i){at+=std::chrono::milliseconds(16);const auto h=frame();if(h.any())all=h;}return all;};
 constexpr int all[]={VK_F11,VK_F10,VK_F3,VK_F12,0x0d,0x08,0x25,0x26,0x27,0x28};
 // Held on the very first frame of the session.
 for(int k:all)physical[k]=true;check(!play(1).any(),"held on the first frame",0);check(!play(5).any(),"still held after it",0);
 for(int k:all)physical[k]=false;play(3);
 for(int k:all){
  const auto held_only=[&](const char* what){check(!play(1).any(),what,k);check(!play(5).any(),"still held after it",k);physical[k]=false;check(!play(3).any(),"release is no request",k);
   physical[k]=true;check(hit(play(1),k),"pressed again after it",k);check(!play(5).any(),"holding does not repeat",k);physical[k]=false;play(3);};
  physical[k]=true;check(hit(play(1),k),"ordinary press",k);physical[k]=false;play(3);
  for(const int length:{48,2000}){ // pause menu, session only kept alive
   for(int i=0;i<length/16;++i){at+=std::chrono::milliseconds(16);if(i)physical[k]=true;llmp_native_keep_alive();}held_only(length<500?"held out of a short pause":"held out of a long pause");}
  physical[k]=true;at+=std::chrono::milliseconds(501);held_only("held out of a stall over 500 ms");
  physical[k]=true;at+=std::chrono::seconds(4);held_only("held out of a long stall");
  hwnd=0;play(3);physical[k]=true;hwnd=1;held_only("held while focus returns");
  hwnd=0;physical[k]=true;check(!play(4).any(),"typed in another program",k);hwnd=1;held_only("held since another program");
  physical[k]=false;play(2);hwnd=2;physical[k]=true;held_only("held into another window");hwnd=1;play(3);
  // Pressed and released elsewhere: nothing is remembered.
  hwnd=0;physical[k]=true;play(3);physical[k]=false;play(3);hwnd=1;check(!play(5).any(),"typed and released elsewhere",k);
 }
 // Actual adapter skips F12 branch when car natives unavailable, and
 // Menu.frame is skipped when draw natives unavailable. Re-entry must still
 // sample the physical edge before these feature checks.
 for(int k:{VK_F12,0x0d}){
  physical[k]=true;cars=false;draws=false;at+=std::chrono::milliseconds(501);
  check(!play(1).any(),"reentry while feature unavailable",k);
  cars=true;draws=true;check(!play(1).any(),"feature ready while key still held",k);
  physical[k]=false;play(3);
 }
 if(!failed)std::puts("Windows hotkeys: nothing held across start, pause, stall or focus change acts, no join; new presses work PASS");
 return failed!=0;
}
'''
with tempfile.TemporaryDirectory() as td:
    p=Path(td)/'keys.cpp';exe=Path(td)/'keys';p.write_text(cpp)
    subprocess.run([os.environ.get('CXX','clang++'),'-std=c++20','-I'+str(ROOT/'game-adapters/liberty-pro-max'),str(p),'-o',str(exe)],check=True)
    raise SystemExit(subprocess.run([str(exe)]).returncode)
