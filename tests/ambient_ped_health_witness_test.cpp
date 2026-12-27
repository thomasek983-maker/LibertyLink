// SPDX-License-Identifier: GPL-3.0-only
#include "../game-adapters/liberty-pro-max/llmp_native_net.h"
#include <cassert>
#include <cstdio>
using namespace llmp_native;using namespace std::chrono_literals;
int main(){const auto now=Clock::now();EntityPoolCut before;before.failure=PoolFailure::None;before.pool=0x10000;before.objects=0x20000;before.flags=0x30000;before.count=8;before.entry=0x100;before.handles={0x101};auto after=before;after.handles.push_back(0x201);AmbientPedProof p{EntityPoolReader::identity(after),0x201,42,{100,100,5,0},false};AmbientPedWitness w;
 assert(!w.allocate(100,after,after,p,p.at,now));w={};assert(w.allocate(100,before,after,p,p.at,now));uint32_t health=150,writes=0;bool identified=true,write_effect=true;
 auto read=[&](){return health;};auto set=[&](uint32_t value){++writes;if(write_effect)health=value;};auto identify=[&](){return identified&&w.matches(p,now);};
 assert(!w.health(101,100,now,identify,read,set)&&!writes);assert(!w.health(100,{},now,identify,read,set)&&!writes);assert(!w.health(100,0,now,identify,read,set)&&!writes);
 assert(w.health(100,100,now,identify,read,set)&&writes==1&&health==100&&w.confirmed(now));assert(w.health(100,100,now,identify,read,set)&&writes==1);
 assert(!w.health(100,120,now,identify,read,set)&&writes==1&&!w.confirmed(now));
 auto later=now+100ms;assert(w.matches(p,later));auto other=p;other.pool.pool+=4;assert(!w.matches(other,later));assert(!w.health(100,120,later,[](){return true;},read,set)&&writes==1);
 w={};p.mission=true;assert(w.allocate(100,before,after,p,p.at,now));assert(!w.health(100,120,now,[](){return true;},read,set)&&writes==1);p.mission=false;w={};assert(w.allocate(100,before,after,p,p.at,now));assert(!w.matches(p,now+251ms));
 w={};assert(w.allocate(100,before,after,p,p.at,now));health=0xffffffffu;assert(!w.health(100,120,now,[](){return true;},read,set)&&writes==1);health=100;write_effect=false;assert(!w.health(100,120,now,[](){return true;},read,set)&&writes==2&&!w.confirmed(now));
 std::puts("Ped allocation, incarnation, freshness, unknown/mission/recycled, bounded setter and post-readback PASS");}
