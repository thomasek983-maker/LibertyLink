#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exercise actual Mac and Windows scene camera frame blocks with native mocks."""
from pathlib import Path
import os,subprocess,sys,tempfile
root=Path(__file__).resolve().parents[1]
common=r'''
#include "llmp_native_net.h"
#include <cassert>
#include <bit>
#include <iostream>
using namespace llmp_native;
constexpr uint32_t camera_handle=77;bool present=false,active_camera=false,readable=true,foreign_return=false;uint32_t missing=0;std::array<float,7> camera_pose{0,0,0,0,0,0,45};unsigned created=0,mutated=0,destroyed=0,render_on=0,render_off=0;
bool get_bool(uint32_t hash,uint32_t h=0){if(hash==0x46953225u)return h==camera_handle&&present;if(hash==0x348D7AF5u)return h==camera_handle&&active_camera;if(hash==0x2BC64736u||hash==0x71184DA3u)return false;assert(false);return false;}
void create_camera(uint32_t& h){h=camera_handle;present=true;++created;if(!foreign_return){active_camera=false;camera_pose={0,0,0,0,0,0,45};}}
void set_pose(uint32_t hash,uint32_t h,float x,float y,float z){assert(h==camera_handle);++mutated;const size_t i=hash==0x152F6314u?0:3;camera_pose[i]=x;camera_pose[i+1]=y;camera_pose[i+2]=z;}
void set_fov(uint32_t h,float value){assert(h==camera_handle);++mutated;camera_pose[6]=value;}
void set_active(uint32_t h,bool value){assert(h==camera_handle);++mutated;active_camera=value;}
void render(bool on){if(on)++render_on;else ++render_off;}
void destroy(uint32_t h){assert(h==camera_handle);++destroyed;present=false;active_camera=false;}
'''
mac=r'''
struct Local{uint32_t ped=1;}g;int context=0;int* g_c=&context;constexpr uint32_t IS_CHAR_IN_ANY_CAR=0x71184DA3u;
namespace natives{bool Find(int&,uint32_t h){return h!=missing;}}
std::array<uint32_t,8> out{};uint32_t Out(int i){return uint32_t(i);}void Wr32(uint32_t i,uint32_t v){out[i]=v;}uint32_t OutVal(int i){return out[i];}float Float(uint32_t v){return std::bit_cast<float>(v);}uint32_t Bits(float f){return std::bit_cast<uint32_t>(f);}
bool B(uint32_t hash,std::initializer_list<uint32_t> vals){return get_bool(hash,vals.size()?*vals.begin():0);}
uint32_t N(uint32_t hash,std::initializer_list<uint32_t> vals){const auto* v=vals.begin();uint32_t h=v[0];
 if(hash==0x694A0DC1u){assert(h==14);create_camera(out[v[1]]);}
 else if(hash==0x60C22E93u||hash==0x51A06698u){assert(h==camera_handle);if(readable){size_t i=hash==0x60C22E93u?0:3;Wr32(v[1],Bits(camera_pose[i]));Wr32(v[2],Bits(camera_pose[i+1]));Wr32(v[3],Bits(camera_pose[i+2]));}}
 else if(hash==0x7BF4652Du){assert(h==camera_handle);if(readable)Wr32(v[1],Bits(camera_pose[6]));}
 else if(hash==0x152F6314u||hash==0x746744D1u)set_pose(hash,h,Float(v[1]),Float(v[2]),Float(v[3]));
 else if(hash==0x55D470C2u)set_fov(h,Float(v[1]));else if(hash==0x43E42686u)set_active(h,v[1]!=0);else if(hash==0x3EBE11B9u)render(h!=0);else if(hash==0x14334EEEu)destroy(h);else assert(false);return 0;}
'''
win=r'''
uint32_t me=1;
namespace n{
 bool handler(uint32_t h){return h!=missing;}bool IsCharInAnyCar(uint32_t){return false;}
 template<class R> R invoke(uint32_t hash){return R(get_bool(hash));}
 template<class R> R invoke(uint32_t hash,uint32_t h){return R(get_bool(hash,h));}
 void invoke(uint32_t hash,int type,uint32_t* h){assert(hash==0x694A0DC1u&&type==14);create_camera(*h);}
 void invoke(uint32_t hash,uint32_t h,float* x,float* y,float* z){assert(h==camera_handle&&(hash==0x60C22E93u||hash==0x51A06698u));if(readable){size_t i=hash==0x60C22E93u?0:3;*x=camera_pose[i];*y=camera_pose[i+1];*z=camera_pose[i+2];}}
 void invoke(uint32_t hash,uint32_t h,float* f){assert(hash==0x7BF4652Du&&h==camera_handle);if(readable)*f=camera_pose[6];}
 void invoke(uint32_t hash,uint32_t h,float x,float y,float z){set_pose(hash,h,x,y,z);}void invoke(uint32_t hash,uint32_t h,float f){assert(hash==0x55D470C2u);set_fov(h,f);}
 void invoke(uint32_t hash,uint32_t h,bool on){assert(hash==0x43E42686u);set_active(h,on);}void invoke(uint32_t hash,bool on,bool){assert(hash==0x3EBE11B9u);render(on);}
 void invoke(uint32_t hash,uint32_t h){assert(hash==0x14334EEEu);destroy(h);}
}
'''
start=r'''
int main(){using namespace std::chrono;setenv("LLMP_SYNC_SCENE_CAMERA","1",1);auto t=Clock::now(),now=t;
 [[maybe_unused]] bool participation_alive=true,participation_ready=false,guest_cleanup_ready=false;Pose own{10,20,3,0};
 HostStoryState authority{99,1,true,t};SceneCamera sample{99,1,1,1,{10,20,3,0,0,0,45},t,4,true};
 struct Menu{bool active(){return true;}}menu;
 struct Client{HostStoryState authority;SceneCamera sample;bool connected(Clock::time_point){return true;}uint64_t identity(){return 22;}HostStoryState story(Clock::time_point){return authority;}bool terminal_attempt(Clock::time_point){return false;}uint32_t route_candidate_revision(uint8_t,Clock::time_point){return 0;}void send_verified_scene_camera(SceneCamera,Clock::time_point){}SceneCamera verified_scene_camera(Clock::time_point){return sample;}}client{authority,sample};
 guest_mission_gate().set_available(true);guest_mission_gate().set_launch_available(true);guest_mission_gate().frame(true,true,true,22,authority);scene_camera_observation().available(true);
 GuestMissionVisualGate gate;GuestMissionVisualStamp stamp{22,99,1,4,1,0};
 [[maybe_unused]] auto guest_visual=[&](const auto& c){return gate.allows(c.id,c.epoch,c.candidate_revision,c.seen,now);};
 auto step=[&](int millis,bool fresh=true){now=t+milliseconds(millis);if(fresh){client.sample.seen=now;++client.sample.seq;}gate.frame(guest_cleanup_ready&&participation_ready&&!scene_camera_observation().local_scene(),stamp,now);
'''
checks=r'''
 };
#ifdef EXPECT_OLD_FOREIGN
 guest_cleanup_ready=true;participation_ready=true;step(0);step(20);assert(created==1&&render_on==1);const auto foreign_before=mutated;camera_pose[0]=500;step(40);assert(mutated>foreign_before&&camera_pose[0]==10);std::cout<<"Original scene camera recycled foreign transform overwritten REPRO\n";return 0;
#endif
 step(0);step(20);
#ifdef EXPECT_OLD
 assert(created==1&&render_on==1);std::cout<<"Original scene camera took viewport while local readiness false REPRO\n";return 0;
#else
 assert(created==0&&render_on==0);guest_cleanup_ready=true;participation_ready=true;step(40,false);step(60,false);assert(created==0);step(80);assert(created==1&&render_on==1&&active_camera);
 const auto before=mutated;guest_cleanup_ready=false;participation_ready=false;step(100);assert(mutated==before&&destroyed==0&&render_off==0);
 guest_cleanup_ready=true;participation_ready=true;step(120,false);assert(destroyed==1&&render_off==1);step(140,false);assert(created==1);step(160);assert(created==2&&render_on==2);
 const auto before_foreign=mutated;camera_pose[0]=500;step(180);assert(mutated==before_foreign&&camera_pose[0]==500&&destroyed==1&&render_off==1);
 // New mission scope, genuinely owned camera, local cutscene: release
 // own object only; never disable the other scene's global render mode.
 ++client.sample.candidate_revision;stamp.candidate_revision=client.sample.candidate_revision;step(200);step(220);assert(created==3&&render_on==3);scene_camera_observation().scripted("roman1",true);guest_cleanup_ready=false;step(240);assert(destroyed==2&&render_off==1);scene_camera_observation().scripted("roman1",false);guest_cleanup_ready=true;
 // A returned active object or no-write camera readback must never activate global rendering.
 ++client.sample.candidate_revision;stamp.candidate_revision=client.sample.candidate_revision;foreign_return=true;present=true;active_camera=true;const auto before_active=mutated;step(260);step(280);assert(created==4&&render_on==3&&mutated==before_active);foreign_return=false;active_camera=false;
 ++client.sample.candidate_revision;stamp.candidate_revision=client.sample.candidate_revision;readable=false;step(300);step(320);assert(created==5&&render_on==3&&!active_camera);readable=true;
 std::cout<<"Actual scene camera readiness, source requalification, native ownership, known local scene and no global foreign restore PASS\n";
#endif
}
'''
for path,mock in [('game-adapters/liberty-pro-max/llmp_native_frame.inc',mac),('game-client/native_crossplay.inc',win)]:
 src=(root/path).read_text();a=src.index('if(scene_camera_enabled()){');b=src.index('if(save_event_audit_enabled()){',a);actual=src[a:b]
 with tempfile.TemporaryDirectory(prefix='llmp-scene-camera-frame-') as name:
  d=Path(name);cpp=d/'fixture.cpp';exe=d/'fixture';cpp.write_text(common+mock+start+actual+checks)
  flags=(['-DEXPECT_OLD']if '--old'in sys.argv else [])+(['-DEXPECT_OLD_FOREIGN']if '--old-foreign'in sys.argv else [])
  subprocess.run([os.environ.get('CXX','clang++'),'-std=c++20','-Wall','-Wextra','-Werror',*flags,'-I'+str(root/'game-adapters/liberty-pro-max'),str(cpp),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
