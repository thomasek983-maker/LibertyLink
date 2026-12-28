// SPDX-License-Identifier: GPL-3.0-only
// Real preview tick, FrameBridge and PipeClient; faked GTA natives, Win32 and launcher.
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>
#include <concepts>
#include <utility>
#define _WIN32 1
#include <windows.h>
#include "community_frame_driver.h"
#include "community_preview_rendezvous.h"
using Ms=std::chrono::milliseconds;
static std::string last_state;static std::atomic<bool> vehicle_touches_output{true};static bool in_car=false,mission=false,inside=false;static int ped_id=77;static float px=10;static std::string last_end;static unsigned labels=0;
namespace xlog{inline void info(const char* f,const char* a){if(!std::strstr(f,"descriptor"))last_state=a;}inline void info(const char*,const char* why,const char*){last_end=why;}template<class...A>void warn(const char*,A...){}}
namespace n{using Vehicle=int;using Ped=int;
inline bool available(){return true;}inline bool handler(std::uint32_t){return true;}
inline int GetPlayerId(){return 0;}inline bool IsPlayerPlaying(int){return true;}inline bool IsPlayerDead(int){return false;}
inline int GetPlayerChar(int){return ped_id;}inline bool DoesCharExist(int){return true;}inline bool IsCharDead(int){return false;}
inline bool IsPedRagdoll(int){return false;}inline bool IsCharGettingUp(int){return false;}inline bool IsCharInAnyCar(int){return in_car;}
inline std::uint32_t GetCharModel(int){return 0x6F0783F5u;}
inline void fx(std::uint32_t h,int,std::uint32_t*p){if(h==0x028227F7u)*p=inside?9:0;}
inline void fx(std::uint32_t h,int,int*p){if(h==0x1B067237u&&vehicle_touches_output)*p=0;}
inline void fx(std::uint32_t,int,float*x,float*y,float*z){*x=px;*y=20;*z=5;}
inline void fx(...){}
template<class R=void,class...A>R invoke(std::uint32_t h,A...a){
  if constexpr(requires{fx(h,a...);})fx(h,a...);
  if(h==0x661B239Au)++labels;
  if constexpr(!std::is_void_v<R>)return R(h==0x30CD2F1Fu||(h==0x2BC64736u&&mission));
}}
namespace llmp_native{struct Cam{bool local_scene()const{return false;}};inline Cam scene_camera_observation(){return{};}}
static int LLMPTrainerFocusedWindow(){return 1;}
static const llct1::PreviewDiscovery& llmp_preview_discovery(){static const auto d=llct1::discover_preview();return d;}
#define log xlog
#include "tick.inc"
#undef log
// Fake launcher and server. Wire: greeting, P->T, W->w. Server rules taken from
// actorregistry: >2 s without a pose or >90 m/s+15 m retires the player and its
// binding then blocks a fresh join for 90 s; a clean Q frees it immediately.
using Clock=std::chrono::steady_clock;
static std::atomic<int> poses{0},admissions{0},dropped{0},reply_delay{0};
static std::atomic<bool> launcher_on{true},cut{false};
static void publish_descriptor(bool on){
  std::lock_guard l(g_map_lock);std::memset(g_map,0,64);g_map_live=on;if(!on)return;
  std::memcpy(g_map,"LCP1",4);auto put=[&](int at,int n,std::uint64_t v){for(int i=0;i<n;++i)g_map[at+i]=std::uint8_t(v>>(8*i));};
  put(4,4,g_launcher);put(8,8,7);put(16,8,GetTickCount64()+299000);
  std::memcpy(g_map+24,"llct1-0123456789abcdef0123456789abcdef",38);
}
static bool session(int fd,int admission_ms){ // true: clean leave
  auto rd=[&](void*b,size_t n){return ::recv(fd,b,n,MSG_WAITALL)==ssize_t(n);};
  std::this_thread::sleep_for(Ms(admission_ms));
  std::uint8_t g[28]={'C','W','S','2'};for(int i=4;i<20;++i)g[i]=std::uint8_t(i);g[27]=std::uint8_t(admissions+1);
  if(::send(fd,g,28,MSG_NOSIGNAL)!=28)return true;
  ++admissions;std::uint64_t tick=10;std::optional<float> at;Clock::time_point seen{};float slack=15;
  for(std::uint8_t op;rd(&op,1);){
    if(cut.exchange(false))return false;
    if(op=='P'){
      std::uint8_t b[12];if(!rd(b,12))return true;std::this_thread::sleep_for(Ms(110));
      const auto now=Clock::now();const float x=std::bit_cast<float>(llct1::get_u32(b));
      if(at){const float dt=std::chrono::duration<float>(now-seen).count();
        const float room=90*dt+slack,moved=std::fabs(x-*at);if(dt>2.f||moved>room)return false;slack=std::min(15.f,room-moved);}
      at=x;seen=now;std::this_thread::sleep_for(Ms(reply_delay.exchange(0)));
      std::uint8_t r[2]={'T',0};if(::send(fd,r,2,MSG_NOSIGNAL)!=2)return true;++poses;
    }else if(op=='W'){std::uint8_t r[36]{};r[0]='w';std::memcpy(r+1,g+4,24);++tick;for(int i=0;i<8;++i)r[25+i]=std::uint8_t(tick>>(56-8*i));unsigned m=(480+tick/2)%1440;r[33]=m>>8;r[34]=m;r[35]=(tick/360)%3;::send(fd,r,36,MSG_NOSIGNAL);}
    else return true;
  }
  return true;
}
static void launcher(){
  Clock::time_point blocked{};
  while(launcher_on){
    int sv[2];if(socketpair(AF_UNIX,SOCK_STREAM,0,sv))std::abort();
    g_client_fd=sv[0];publish_descriptor(true);
    while(g_client_fd>=0&&launcher_on)std::this_thread::sleep_for(Ms(5));
    bool clean=true;
    if(launcher_on&&Clock::now()>=blocked){clean=session(sv[1],1200);if(!clean){++dropped;blocked=Clock::now()+std::chrono::seconds(8);}} // 90 s, shortened
    ::close(sv[1]);publish_descriptor(false);std::this_thread::sleep_for(Ms(250));
  }
}
static void frames(int ms,int step=8){auto end=Clock::now()+Ms(ms);while(Clock::now()<end){LLMPCommunityPublicPreviewTick();std::this_thread::sleep_for(Ms(step));}}
static void hitch(int ms){std::this_thread::sleep_for(Ms(ms));}
int main(int c,char**v){
  std::string mode=c>1?v[1]:"smooth";
  if(mode=="untouched")vehicle_touches_output=false;
  std::thread(launcher).detach();std::this_thread::sleep_for(Ms(50));
  frames(1400);                     // qualified, now signing in
  if(mode=="hitch-admission")hitch(300);
  if(mode=="car-admission")in_car=true;
  frames(2500);
  if(mode=="hitch-live")hitch(300);
  if(mode=="hitch-1s")hitch(1000);
  if(mode=="slow-reply"){reply_delay=900;frames(1500);}
  if(mode=="car"){in_car=true;for(int i=0;i<250;++i){px+=.4f;frames(8);}in_car=false;} // ~40 m/s
  int settle=1500;
  if(mode=="pause2s"){hitch(2000);settle=11000;}
  if(mode=="pause20s"){hitch(20000);settle=11000;}
  if(mode=="mission"){mission=true;frames(4000);mission=false;settle=11000;}
  if(mode=="interior"){inside=true;frames(4000);inside=false;settle=11000;}
  if(mode=="respawn"){ped_id=78;settle=11000;}
  if(mode=="teleport"){px+=900;settle=11000;}
  if(mode=="server-cut"){cut=true;settle=30000;}
  if(mode=="launcher-closed"){cut=true;launcher_on=false;settle=13000;}
  frames(settle);
  const int before=poses;frames(1500);
  std::cout<<mode<<" state=\""<<last_state<<"\" ended=\""<<last_end<<"\" admissions="<<admissions<<" dropped="<<dropped<<" poses+="<<poses-before<<std::endl;
  std::_Exit(last_state=="Connected"&&poses>before&&dropped==(mode=="server-cut")?(admissions==1?0:1):last_state.starts_with("Open the")?2:3);
}
