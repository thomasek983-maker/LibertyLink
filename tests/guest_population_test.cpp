// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_host_world.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
using namespace llmp_native;
int main(){
 GuestPopulation g;std::vector<float> calls;bool natives=true;auto now=Clock::now();
 auto set=[&](float d){if(!natives)return false;calls.push_back(d);return true;};
 GuestPopulationProof ok{};ok.guest=ok.members=ok.wanted_clear=ok.host_fresh=true;ok.live=3;ok.host={90,0,0,0};
 g.finish(false,now,set);assert(calls.empty()); // never touches the game unless it thinned it
 assert(g.wanted(ok));
 for(int m=0;m<6;++m){auto p=ok;if(m==0)p.guest=false;if(m==1)p.members=false;if(m==2)p.live=0;if(m==3)p.wanted_clear=false;if(m==4)p.host_fresh=false;if(m==5)p.host.x=NAN;assert(!g.wanted(p));}
 auto at=[&](float x){auto p=ok;p.host.x=x;return g.wanted(p);};
 assert(!at(110));
 g.finish(true,now,set);assert(calls==std::vector<float>{0.f}&&g.thinned());
 assert(at(110)&&!at(131)); // 100 m on, 130 m off
 g.finish(true,now+std::chrono::milliseconds(16),set);assert(calls.size()==1);
 g.finish(true,now+std::chrono::seconds(3),set);assert(calls.size()==2);
 // Lost natives keep the obligation; the restore happens exactly once.
 natives=false;g.finish(false,now,set);assert(g.thinned()&&calls.size()==2);
 natives=true;g.finish(false,now,set);assert(!g.thinned()&&calls.back()==1.f&&calls.size()==3);
 g.finish(false,now,set);assert(calls.size()==3);
 // Any early return from the frame restores.
 auto frame=[&](bool early){GuestPopulationFrame f{g,set};if(early)return;f.want=true;};
 frame(false);assert(g.thinned());frame(true);assert(!g.thinned()&&calls.back()==1.f);
 std::puts("guest population: proven need only, hysteresis, reassert, early-return and lost-native restore PASS");
}
