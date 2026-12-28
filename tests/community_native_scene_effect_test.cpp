// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_community_scene_effect.h"
#include <cassert>
#include <iostream>
using namespace llmp_community_scene;
using namespace std::chrono_literals;
int main(){
    Follower f;auto now=Clock::now();
    std::optional<Target> target=Target{0,480,0};
    std::optional<Observed> obs=Observed{12,0,4};bool allowed=false;
    unsigned reads=0,clock=0,weather=0,expected=1,expectedH=8,expectedM=0;
    bool revoke_on_read=false,revoke_on_clock=false;
    auto run=[&]{return f.frame(now,[&]{return target;},[&]{return allowed;},
        [&]{++reads;if(revoke_on_read)allowed=false;return obs;},
        [&](unsigned h,unsigned m){assert(h==expectedH&&m==expectedM);++clock;if(revoke_on_clock)allowed=false;},
        [&](unsigned w){assert(w==expected);++weather;});};
    assert(!run()&&!reads&&!clock&&!weather);
    allowed=true;assert(run()&&clock==1&&weather==1);
    now+=100ms;assert(!run()&&reads==1);
    now+=1s;assert(!run()&&clock==1&&weather==1);
    now+=2s;revoke_on_read=true;assert(!run()&&clock==1&&weather==1);
    revoke_on_read=false;allowed=true;now+=10s;target=Target{360,660,1};
    expected=3;expectedH=11;expectedM=0;
    revoke_on_clock=true;assert(run()&&clock==2&&weather==1);
    revoke_on_clock=false;allowed=true;now+=2s;
    assert(run()&&clock==3&&weather==2);
    now+=12s;target=Target{720,840,2};expected=4;expectedH=14;obs=Observed{14,0,1};assert(run()&&clock==3&&weather==3);
    now+=12s;target=Target{721,0,2};assert(!run()&&clock==3&&weather==3);
    target=Target{0,480,0};assert(!run());
    target.reset();assert(!run());
    std::cout<<"NATIVE SCENE EFFECT: exact server minute/weather mapping, fail-closed freshness, revalidation and bounded updates passed\n";
}
