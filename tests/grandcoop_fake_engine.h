// SPDX-License-Identifier: GPL-3.0-only
// A small simulated game behind gciv::NativeHost. No GTA evidence.
#pragma once
#include "../game-client/grandcoop/session.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
using namespace gciv;
#define REQUIRE(x) do{if(!(x)){std::fprintf(stderr,"%s:%d %s\n",__FILE__,__LINE__,#x);std::abort();}}while(0)
static uint32_t g_now=1000;
constexpr uint32_t Cop=0xC0,Civ=0xC1,Player=0x6F0783F5u,Sultan=0xCA0;
struct Fake final:NativeHost {
    struct Ped {uint32_t model;float x,y,z,h=0,vx=0,vy=0,hp=200;int car=0,seat=-2;bool task=false,invincible=false;float gx=0,gy=0;uint32_t mode=0;int enter=0,enter_seat=0;uint32_t enter_at=0;bool ambient=true;};
    struct Car {uint32_t model;float x,y,z,vx=0,vy=0,h=0;std::map<int,int> seats{};bool ambient=true;};
    struct Blip {float x,y,z;int ped=0;int colour=0;uint32_t sprite=0;};
    std::map<int,Ped> P;std::map<int,Car> C;std::map<int,Blip> B;
    int me=0;float density=1;unsigned snaps=0,deleted=0,walk_orders=0,created=0;std::set<int> loaded;
    // Lowest free number: a stale handle quickly becomes somebody else.
    template<class M>static int slot(const M& m){int i=1;while(m.count(i))++i;return i;}
    int ped(uint32_t model,float x,float y,bool ambient=true){const int h=slot(P);P[h]={model,x,y,5};P[h].ambient=ambient;return h;}
    int car(float x,float y){const int h=slot(C);C[h]={Sultan,x,y,5};return h;}
    void sit(int p,int c,int s){leave(p);P[p].car=c;P[p].seat=s;C[c].seats[s]=p;P[p].x=C[c].x;P[p].y=C[c].y;P[p].enter=0;}
    void leave(int p){auto& q=P[p];if(q.car&&C.count(q.car))C[q.car].seats.erase(q.seat);q.car=0;q.seat=-2;}
    void erase_ped(int p){if(P.count(p))leave(p);P.erase(p);for(auto i=B.begin();i!=B.end();)i=i->second.ped==p?B.erase(i):std::next(i);++deleted;}
    void erase_car(int c){for(auto [s,p]:std::map<int,int>(C[c].seats))erase_ped(p);C.erase(c);++deleted;}
    void step(float dt){
        for(auto& [h,p]:P){
            if(p.enter&&C.count(p.enter)&&g_now-p.enter_at>900){const int c=p.enter,s=p.enter_seat;if(!C[c].seats.count(s))sit(h,c,s);p.enter=0;}
            if(p.car){p.x=C[p.car].x;p.y=C[p.car].y;continue;}
            if(p.task){const float dx=p.gx-p.x,dy=p.gy-p.y,d=std::hypot(dx,dy),v=p.mode<=2?1.8f:p.mode==3?4.5f:6.8f;if(d<.2f)p.task=false;else{p.x+=dx/d*std::min(d,v*dt);p.y+=dy/d*std::min(d,v*dt);}}
            else {p.x+=p.vx*dt;p.y+=p.vy*dt;}
        }
        for(auto& [h,c]:C){c.x+=c.vx*dt;c.y+=c.vy*dt;}
        for(auto& [h,b]:B)if(b.ped){b.x=P[b.ped].x;b.y=P[b.ped].y;}
    }
    void peds(std::vector<int32_t>& out)override{out.clear();for(auto& [h,p]:P)out.push_back(h);}
    void vehicles(std::vector<int32_t>& out)override{out.clear();for(auto& [h,c]:C)out.push_back(h);}
    bool ambient(int32_t h)override{return P.count(h)&&P[h].ambient;}
    uint32_t now_ms()override{return g_now;}
    bool has(uint32_t)override{return true;}
    uint32_t call(uint32_t hash,NativeArg* a,uint32_t n)override{
        auto w=[&](unsigned i){return int(a[i].word);};auto f=[&](unsigned i){float v;std::memcpy(&v,&a[i].word,4);return v;};
        auto of=[&](unsigned i,float v){REQUIRE(a[i].kind==NativeArg::Kind::Out);std::memcpy(a[i].data,&v,4);};auto oi=[&](unsigned i,int v){REQUIRE(a[i].kind==NativeArg::Kind::Out);std::memcpy(a[i].data,&v,4);};
        auto bits=[](float v){uint32_t b;std::memcpy(&b,&v,4);return b;};(void)bits;(void)n;
        auto pd=[&](int h)->Ped&{REQUIRE(P.count(h));return P[h];};auto cr=[&](int h)->Car&{REQUIRE(C.count(h));return C[h];};
        switch(hash){
        case 0x62E319C6u:return 0;case 0x511454A9u:oi(1,me);return 0;case 0x46531797u:return P.count(w(0));case 0x67A42263u:return C.count(w(0));case 0x590A6FF4u:return B.count(w(0));
        case 0x5E0713B2u:case 0x30CD2F1Fu:return 1;
        case 0x771C2838u:return w(0)==int(Cop)||w(0)==int(Civ)||w(0)==int(Sultan)||uint32_t(w(0))==iv::Models::MultiplayerMale();
        case 0x0E2438E5u:return w(0)!=int(Sultan);case 0x62BC0AEEu:return w(0)==int(Sultan);
        case 0x502B5185u:loaded.insert(w(0));return 0;case 0x4E61480Au:return loaded.count(w(0));
        case 0x2B5C06E6u:{auto& p=pd(w(0));of(1,p.x);of(2,p.y);of(3,p.z);return 0;}
        case 0x057A3AC7u:of(1,pd(w(0)).h);return 0;case 0x46B5523Bu:pd(w(0)).h=f(1);return 0;
        case 0x57C758F0u:{auto& p=pd(w(0));if(std::hypot(p.x-f(1),p.y-f(2))>1.5f)++snaps;p.x=f(1);p.y=f(2);p.z=f(3);p.task=false;return 0;}
        case 0x3B977FD4u:{auto& p=pd(w(0));of(1,p.vx);of(2,p.vy);of(3,0);return 0;}case 0x07C76803u:{auto& p=pd(w(0));p.vx=f(1);p.vy=f(2);return 0;}
        case 0x0A3D60CEu:oi(1,int(pd(w(0)).model));return 0;case 0x5FF84497u:oi(1,int(cr(w(0)).model));return 0;
        case 0x71184DA3u:case 0x1DBD7385u:return P.count(w(0))&&P[w(0)].car!=0;case 0x7D037B40u:return P.count(w(0))&&w(1)&&P[w(0)].car==w(1);
        case 0x21CC647Fu:case 0x1B067237u:oi(1,pd(w(0)).car);return 0;
        case 0x22457083u:{auto& s=cr(w(0)).seats;oi(1,s.count(-1)?s[-1]:0);return 0;}
        case 0x5E756B51u:{auto& s=cr(w(0)).seats;oi(2,s.count(w(1))?s[w(1)]:0);return 0;}
        case 0x554014F1u:oi(1,3);return 0;case 0x5BE30681u:{int k=0;for(auto& [s,p]:cr(w(0)).seats)k+=s>=0;oi(1,k);return 0;}
        case 0x1BDA0DA5u:return !cr(w(0)).seats.count(w(1));
        case 0x2D432EABu:{auto& c=cr(w(0));of(1,c.x);of(2,c.y);of(3,c.z);return 0;}case 0x46803CFAu:of(1,cr(w(0)).h);return 0;case 0x12D64378u:{auto& c=cr(w(0));c.x=f(1);c.y=f(2);c.z=f(3);return 0;}
        case 0x6C5871D6u:{for(int i=1;i<4;++i)of(i,0);of(4,1);return 0;}
        case 0x112E7FB1u:{Vec3Native v{cr(w(0)).vx,cr(w(0)).vy,0};std::memcpy(a[1].data,&v,12);return 0;}
        case 0x73D3504Au:sit(w(0),w(1),-1);return 0;case 0x172376FEu:sit(w(0),w(1),w(2));return 0;
        case 0x5BF03315u:{auto& p=pd(w(0));p.enter=w(1);p.enter_seat=-1;p.enter_at=g_now;return 0;}case 0x0A2C70AFu:{auto& p=pd(w(0));p.enter=w(1);p.enter_seat=w(3);p.enter_at=g_now;return 0;}
        case 0x6A77506Au:leave(w(0));pd(w(0)).x=f(1);pd(w(0)).y=f(2);return 0;case 0x1114089Du:leave(w(0));return 0;
        case 0x19591255u:{auto& p=pd(w(0));p.gx=f(1);p.gy=f(2);p.mode=uint32_t(w(4));p.task=true;++walk_orders;return 0;}
        case 0x4AB470F3u:pd(w(0)).task=false;return 0;
        case 0x4A673763u:{const int h=ped(uint32_t(w(1)),f(2),f(3),false);P[h].z=f(4)+1;++created;oi(5,h);return 0;}
        case 0x2F1D6843u:{const int h=car(f(1),f(2));C[h].ambient=false;++created;oi(4,h);return 0;}
        case 0x0E3B49BFu:{int h;std::memcpy(&h,a[0].data,4);REQUIRE(P.count(h)&&!P[h].ambient&&h!=me);erase_ped(h);oi(0,0);return 0;}
        case 0x7F71342Du:{int h;std::memcpy(&h,a[0].data,4);REQUIRE(C.count(h)&&!C[h].ambient);erase_car(h);oi(0,0);return 0;}
        case 0x0B774604u:case 0x20C76FD1u:oi(0,0);return 0;
        case 0x19A64C5Du:{const int h=slot(B);B[h]={pd(w(0)).x,pd(w(0)).y,5,w(0)};oi(1,h);return 0;}
        case 0x3E7D3074u:{const int h=slot(B);B[h]={f(0),f(1),f(2)};oi(3,h);return 0;}
        case 0x7BBF3625u:REQUIRE(B.count(w(0)));B.erase(w(0));return 0;case 0x1D8800E3u:B.at(w(0)).colour=w(1);return 0;case 0x6A90123Du:B.at(w(0)).sprite=uint32_t(w(1));return 0;
        case 0x0AA73A12u:case 0x540F2DF7u:density=f(0);return 0;
        case 0x2A58578Bu:pd(w(0)).invincible=w(1);return 0;
        }
        // Everything else reads as zero; out arguments keep upstream defaults.
        return 0;
    }
};
