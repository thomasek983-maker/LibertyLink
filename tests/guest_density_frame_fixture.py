#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exercise exact density callback and shared state machine without a game."""
import os,pathlib,subprocess,tempfile
R=pathlib.Path(__file__).resolve().parents[1]
common=r'''
#include "llmp_host_world.h"
#undef NDEBUG
#include <cassert>
#include <bit>
using namespace llmp_native;using namespace std::chrono_literals;
static bool ready=true;static uint32_t missing=0;static std::vector<float> calls;
'''
mac=r'''
int context=0,*g_c=&context;
namespace natives{bool Find(int,uint32_t h){return ready&&h!=missing;}}
uint32_t Bits(float f){return std::bit_cast<uint32_t>(f);}
void N(uint32_t,std::initializer_list<uint32_t> vals){calls.push_back(std::bit_cast<float>(*vals.begin()));}
'''
win=r'''
namespace n{bool available(){return ready;}bool handler(uint32_t h){return h!=missing;}void invoke(uint32_t,float d){calls.push_back(d);}}
'''
main=r'''
int main(){auto set=@SET@;auto now=Clock::now();GuestPopulation g;
 GuestPopulationProof p{};p.guest=p.playable=p.host_fresh=p.wanted_clear=true;HostWorldCoverage c{};c.flags=host_world_all;c.region.radius=110.f;p.cover=c;
 auto gap=p;gap.cover.reset();missing=0x073505E0u;
 assert(g.wanted(p,now));g.finish(true,now,set);
 assert(calls.empty()&&!g.thinned()&&!g.wanted(gap,now+1ms));
 missing=0;assert(g.wanted(p,now+16ms));g.finish(true,now+16ms,set);assert(calls.size()==4&&g.thinned());
 g.finish(true,now+32ms,set);assert(calls.size()==4);
 assert(g.wanted(p,now+4s));missing=0x010C7044u;g.finish(true,now+4s,set);
 assert(!g.thinned()&&calls.size()==4&&!g.wanted(gap,now+4001ms));
 g.finish(false,now+4001ms,set);assert(calls.size()==4);
 missing=0;g.finish(false,now+4002ms,set);assert(calls.size()==8&&calls.back()==1.f&&!g.thinned());
 g.finish(false,now+4003ms,set);assert(calls.size()==8);
 // A callback that partly succeeds still leaves a restore obligation.
 GuestPopulation partial;unsigned restored=0;auto interrupted=[&](float f){if(f==1.f){++restored;return true;}return false;};
 assert(partial.wanted(p,now));partial.finish(true,now,interrupted);assert(!partial.thinned());partial.finish(false,now+1ms,interrupted);assert(restored==1);
 // RAII early exit retries a previously failed activation.
 GuestPopulation early;missing=0x073505E0u;{GuestPopulationFrame f{early,set};f.want=true;}assert(!early.thinned());missing=0;{GuestPopulationFrame f{early,set};}assert(calls.size()==12&&calls.back()==1.f);
}
'''
for label,rel,mock in [('Mac','game-adapters/liberty-pro-max/llmp_native_frame.inc',mac),('Windows','game-client/native_crossplay.inc',win)]:
 s=(R/rel).read_text();i=s.index('[](float density){',s.index('GuestPopulationFrame population_frame'));j=s.index('return true;}};',i)+len('return true;}');callback=s[i:j]
 with tempfile.TemporaryDirectory() as d:
  p=pathlib.Path(d)/'fixture.cpp';p.write_text(common+mock+main.replace('@SET@',callback));exe=p.with_suffix('')
  subprocess.run([os.environ.get('CXX','c++'),'-std=c++20','-Wall','-Wextra','-Werror','-Wno-misleading-indentation','-I'+str(R/'game-adapters/liberty-pro-max'),str(p),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
 print(label,'actual density callback failure/restore proof PASS')
