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
static std::string last_state;static std::atomic<bool> vehicle_touches_output{true};static bool in_car=false;static unsigned labels=0;
namespace xlog{template<class...A>void info(const char*,A...a){((last_state=a),...);}template<class...A>void warn(const char*,A...){}}
namespace n{using Vehicle=int;using Ped=int;
inline bool available(){return true;}inline bool handler(std::uint32_t){return true;}
inline int GetPlayerId(){return 0;}inline bool IsPlayerPlaying(int){return true;}inline bool IsPlayerDead(int){return false;}
inline int GetPlayerChar(int){return 77;}inline bool DoesCharExist(int){return true;}inline bool IsCharDead(int){return false;}
inline bool IsPedRagdoll(int){return false;}inline bool IsCharGettingUp(int){return false;}inline bool IsCharInAnyCar(int){return in_car;}
inline std::uint32_t GetCharModel(int){return 0x6F0783F5u;}
inline void fx(std::uint32_t h,int,std::uint32_t*p){if(h==0x028227F7u)*p=0;}
inline void fx(std::uint32_t h,int,int*p){if(h==0x1B067237u&&vehicle_touches_output)*p=0;}
inline void fx(std::uint32_t,int,float*x,float*y,float*z){*x=10;*y=20;*z=5;}
inline void fx(...){}
template<class R=void,class...A>R invoke(std::uint32_t h,A...a){
  if constexpr(requires{fx(h,a...);})fx(h,a...);
  if(h==0x661B239Au)++labels;
  if constexpr(!std::is_void_v<R>)return R(h==0x30CD2F1Fu);
}}
namespace llmp_native{struct Cam{bool local_scene()const{return false;}};inline Cam scene_camera_observation(){return{};}}
static int LLMPTrainerFocusedWindow(){return 1;}
static const llct1::PreviewDiscovery& llmp_preview_discovery(){static llct1::PreviewDiscovery d{true,llct1::PreviewDescriptor{"llct1-0123456789abcdef0123456789abcdef",g_launcher,7,GetTickCount64()+300000}};return d;}
#define log xlog
#include "tick.inc"
#undef log
// Fake launcher speaking the exact CWS2 wire: greeting, P->T, W->w.
static std::atomic<int> poses{0},reply_delay{0};static std::atomic<bool> greeted{false};
static void launcher(int fd,int admission_ms){
  std::this_thread::sleep_for(Ms(admission_ms));
  std::uint8_t g[28]={'C','W','S','2'};for(int i=4;i<20;++i)g[i]=std::uint8_t(i);g[27]=1;
  if(::send(fd,g,28,MSG_NOSIGNAL)!=28){::close(fd);return;}greeted=true;
  auto rd=[&](void*b,size_t n){return ::recv(fd,b,n,MSG_WAITALL)==ssize_t(n);};
  std::uint64_t tick=10;
  for(std::uint8_t op;rd(&op,1);){
    if(op=='P'){std::uint8_t b[12];if(!rd(b,12))break;std::this_thread::sleep_for(Ms(110+reply_delay.exchange(0)));std::uint8_t r[2]={'T',0};if(::send(fd,r,2,MSG_NOSIGNAL)!=2)break;++poses;}
    else if(op=='W'){std::uint8_t r[36]{};r[0]='w';std::memcpy(r+1,g+4,24);++tick;for(int i=0;i<8;++i)r[25+i]=std::uint8_t(tick>>(56-8*i));unsigned m=(480+tick/2)%1440;r[33]=m>>8;r[34]=m;r[35]=(tick/360)%3;::send(fd,r,36,MSG_NOSIGNAL);}
    else break;
  }
  ::close(fd);
}
static void frames(int ms,int step=8){auto end=std::chrono::steady_clock::now()+Ms(ms);while(std::chrono::steady_clock::now()<end){LLMPCommunityPublicPreviewTick();std::this_thread::sleep_for(Ms(step));}}
static void hitch(int ms){std::this_thread::sleep_for(Ms(ms));}
int main(int c,char**v){
  std::string mode=c>1?v[1]:"smooth";
  int sv[2];assert(!socketpair(AF_UNIX,SOCK_STREAM,0,sv));g_client_fd=sv[0];
  std::thread(launcher,sv[1],1500).detach();
  if(mode=="untouched")vehicle_touches_output=false;
  frames(1500); // qualified, now signing in
  if(mode=="hitch-admission")hitch(300);
  if(mode=="car-admission"){in_car=true;frames(100);in_car=false;}
  frames(3000);
  if(mode=="hitch-live")hitch(300);
  if(mode=="pause2s")hitch(2000);
  if(mode=="pause7s")hitch(7000);
  if(mode=="slow-reply"){reply_delay=900;frames(1500);}
  if(mode=="car-live"){in_car=true;frames(100);in_car=false;}
  const int before=poses;frames(2500);
  std::cout<<mode<<": state=\""<<last_state<<"\" greeted="<<greeted<<" new poses="<<poses-before<<std::endl;
  std::_Exit(last_state=="Connected"&&poses>before?0:last_state.starts_with("Disconnected")?1:2);
}
