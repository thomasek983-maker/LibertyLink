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
namespace xlog{inline void info(const char* f,const char* a){if(!std::strstr(f,"descriptor"))last_state=a;}inline void info(const char*,const char* why,const char* game,const char* leave="leave unknown"){last_end=std::string(why)+" | "+game+" | "+leave;}template<class...A>void warn(const char*,A...){}}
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
// Commands on stdin change the faked game; logs and state go to stdout. The
// launcher, issuer and relay live outside this process.
#include <fcntl.h>
int main(){
  ::fcntl(0,F_SETFL,O_NONBLOCK);std::setvbuf(stdout,nullptr,_IOLBF,0);
  std::string line,state,end;float speed=0;
  for(;;){
    char c;ssize_t got;
    while((got=::read(0,&c,1))==1){
      if(c!='\n'){line+=c;continue;}
      const auto space=line.find(' ');const std::string what=line.substr(0,space);const float v=space==line.npos?0:std::stof(line.substr(space+1));line.clear();
      if(what=="car")in_car=v!=0;else if(what=="speed")speed=v;else if(what=="mission")mission=v!=0;
      else if(what=="interior")inside=v!=0;else if(what=="ped")ped_id=int(v);else if(what=="jump")px+=v;
      else if(what=="hitch")std::this_thread::sleep_for(Ms(int(v)));else if(what=="untouched")vehicle_touches_output=false;
      else if(what=="exit")std::_Exit(0);
    }
    if(got==0)std::_Exit(0);
    px+=speed*.008f;LLMPCommunityPublicPreviewTick();
    if(state!=last_state)std::printf("state %s\n",(state=last_state).c_str());
    if(!last_end.empty()){std::printf("ended %s\n",last_end.c_str());last_end.clear();}
    std::this_thread::sleep_for(Ms(8));
  }
}
