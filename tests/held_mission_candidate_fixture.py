#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Pause/cutscene heartbeat: actual keep-alive functions of both adapters.

A mission that ends while the session is only kept alive must not lend its
script observation to the next attempt, exactly as in an ordinary frame.
"""
import os
from pathlib import Path
import subprocess
import tempfile
ROOT=Path(__file__).resolve().parents[1]
def body(path,head):
    s=(ROOT/path).read_text();i=s.index(head);return s[i:s.index('\n}',i)+2]
win=body('game-client/native_crossplay.inc','void llmp_native_keep_alive(){').replace('llmp_native::Client','Session')
mac=body('game-adapters/liberty-pro-max/llmp_native_frame.inc','void LLMPSessionKeepAlive(){')
common=r'''
#include "llmp_native_net.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
using namespace std::chrono_literals;
static std::optional<bool> flag;static llmp_native::Clock::time_point at=llmp_native::Clock::now();
struct Session{std::optional<bool> mission;uint8_t candidate=99;void keep_alive(std::optional<bool> m,uint8_t c,llmp_native::Clock::time_point){mission=m;candidate=c;}};
static Session session;static bool llmp_native_held=false;
static Session& LLMPNativeClient(){return session;}static Session*& session_client(){static Session* p=&session;return p;}
static bool llmp_community_requested(){return false;}
namespace n{static bool handler(uint32_t){return flag.has_value();}template<class T> T invoke(uint32_t){return T(*flag);}}
static int context;static int* g_c=&context;namespace natives{static bool Find(int&,uint32_t){return flag.has_value();}}
static bool B(uint32_t,std::initializer_list<uint32_t>){return *flag;}
'''
main=r'''
int main(){using namespace llmp_native;setenv("LLMP_NATIVE_HOST","127.0.0.1",1);auto& seen=mission_observation();(void)llmp_native_held;
 const auto beat=[&](std::optional<bool> mission){flag=mission;KEEP();assert(session.mission==mission);return int(session.candidate);};
 seen.observe("roman1",Clock::now());assert(beat(true)==1&&beat(true)==1); // the running mission is kept through the pause
 assert(beat(std::nullopt)==0&&beat(true)==1);                             // unreadable: no claim, nothing forgotten
 assert(beat(false)==0);                                                  // it ends
 const int stale=beat(true);if(stale){std::fprintf(stderr,"FAILED: next attempt inherits candidate %d without any script\n",stale);return 1;}
 seen.observe("vlad1",Clock::now());assert(beat(true)==15);                // the new one's own script vouches for it
 std::puts("NAME: ended mission forgotten during pause/cutscene PASS");
}
'''
failed=0
for name,function,call in (('Windows',win,'llmp_native_keep_alive'),('Mac',mac,'LLMPSessionKeepAlive')):
    with tempfile.TemporaryDirectory() as td:
        p=Path(td)/'hold.cpp';exe=Path(td)/'hold';p.write_text(common+function+main.replace('KEEP',call).replace('NAME',name))
        subprocess.run([os.environ.get('CXX','clang++'),'-std=c++20','-I'+str(ROOT/'game-adapters/liberty-pro-max'),str(p),'-o',str(exe)],check=True)
        failed|=subprocess.run([str(exe)]).returncode
raise SystemExit(bool(failed))
