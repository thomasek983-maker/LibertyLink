#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compile the exact generated native read-only Community scene sampler.
No game, OS user, real profile, native writes, IPC admission or public endpoint.
"""
from pathlib import Path
import os,subprocess,sys,tempfile
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"tools"))
import patch_engine

def main(upstream):
    patch_engine.verify(upstream,"windows")
    frame,*_=patch_engine.transform(*((upstream/path).read_text(encoding="utf-8") for path in (
        "src/sync/remote_players.cpp","src/dllmain.cpp","src/net/protocol.h","src/sync/remote_players.h")))
    start=frame.index("[[maybe_unused]] static bool LLMPCommunityStockModelAvailable()")
    end=frame.index("// Generation-keyed Community remote presentation.",start)
    actual=frame[start:end]
    tick=frame[frame.index("static void llmp_community_tick()"):frame.index("void llmp_native_tick() {")]
    # Production remains fail-closed, never binds private observer or actual
    # backend. The fixture instantiates only the observation functions.
    assert "NoVerifiedAllocationProvider" in tick and "driver.frame(worker,false,true" in tick
    assert "PrivatePoseObserver" not in tick and "->start(" not in tick
    cpp=r'''
#include "community_frame_driver.h"
#include "llmp_native_net.h"
#include <cassert>
#include <cstdio>
namespace n{
using Ped=int;using Vehicle=int;using Player=unsigned;
bool ready=true,playing=true,control=true,dead=false,pedExists=true,pedDead=false,ragdoll=false,
     gettingUp=false,mission=false,faded=false,loaded=false,finished=true,car=false,positionKnown=true,
     modelValid=true,modelPed=true,changePedDuringRead=false,changeControlDuringRead=false;
uint32_t missing=0,interior=0,model=0x6f0783f5u;
int ped=9,usingCar=0;unsigned player=0;
unsigned native_reads=0;
bool available(){return ready;}
bool handler(uint32_t h){return h!=missing;}
Player GetPlayerId(){++native_reads;return player;}
bool IsPlayerPlaying(Player){++native_reads;return playing;}
bool IsPlayerDead(Player){++native_reads;return dead;}
Ped GetPlayerChar(Player){++native_reads;return ped;}
bool DoesCharExist(Ped p){++native_reads;return p==ped&&pedExists;}
bool IsCharDead(Ped){++native_reads;return pedDead;}
bool IsPedRagdoll(Ped){++native_reads;return ragdoll;}
bool IsCharGettingUp(Ped){++native_reads;return gettingUp;}
bool IsCharInAnyCar(Ped){++native_reads;return car;}
uint32_t GetCharModel(Ped){++native_reads;return model;}
bool IsModelInCdimage(uint32_t h){++native_reads;assert(h==0x879495e2u);return modelValid;}
bool IsThisModelAPed(uint32_t h){++native_reads;assert(h==0x879495e2u);return modelPed;}
template<class T>T invoke(uint32_t h){++native_reads;
 switch(h){case 0x2BC64736u:return T(mission);case 0x59EE3A11u:return T(faded);
 case 0x5DE43980u:return T(loaded);case 0x4ECE1AD2u:return T(finished);default:assert(false);return {};}
}
template<class T>T invoke(uint32_t h,Player){++native_reads;assert(h==0x30CD2F1Fu);return T(control);}
void invoke(uint32_t h,Ped,uint32_t* out){++native_reads;assert(h==0x028227F7u);*out=interior;}
void invoke(uint32_t h,Ped,Vehicle* out){++native_reads;assert(h==0x1B067237u);*out=usingCar;}
void invoke(uint32_t h,Ped,float* x,float* y,float* z){
 ++native_reads;assert(h==0x2B5C06E6u);
 if(positionKnown){*x=1;*y=2;*z=3;}
 if(changePedDuringRead)++ped;
 if(changeControlDuringRead)control=false;
}
}
namespace quiet_log{template<class... A>void warn(A&&...){}}
#define log quiet_log
''' + actual + r'''
#undef log
struct StagePipe {
    llct1::FrameMailbox mailbox;
    bool stopped=false;
    bool generation_live()const{return !stopped;}
    bool legacy_live()const{return false;}
    bool terminal()const{return stopped;}
    void request_stop(){stopped=true;mailbox.suspend();}
    bool offer(const llct1::FrameInput& frame,llct1::FrameMailbox::Moment now){return mailbox.offer(frame,now);}
    bool try_snapshot(llct1::Snapshot& out,llct1::FrameMailbox::Moment* at,llct1::FrameMailbox::Moment now){return mailbox.try_snapshot(out,now,at);}
};
int main(){
 auto frame=LLMPCommunityReadOnFoot();assert(frame&&frame->valid()&&frame->scene.player==0&&frame->scene.ped==9&&
    frame->scene.model==0x6f0783f5u&&frame->position.x==1&&frame->position.y==2&&frame->position.z==3);
 assert(LLMPCommunityStockModelAvailable());
 n::modelValid=false;assert(!LLMPCommunityStockModelAvailable());n::modelValid=true;
 n::modelPed=false;assert(!LLMPCommunityStockModelAvailable());n::modelPed=true;
 n::missing=0x4FB30DB6u;assert(!LLMPCommunityStockModelAvailable());n::missing=0;
 auto refuse=[&](bool& value,bool set){const auto old=value;value=set;assert(!LLMPCommunityReadOnFoot());value=old;};
 refuse(n::ready,false);refuse(n::playing,false);refuse(n::control,false);refuse(n::dead,true);
 refuse(n::pedExists,false);refuse(n::pedDead,true);refuse(n::ragdoll,true);refuse(n::gettingUp,true);
 refuse(n::mission,true);refuse(n::faded,true);refuse(n::car,true);refuse(n::positionKnown,false);
 n::loaded=true;n::finished=false;assert(!LLMPCommunityReadOnFoot());n::loaded=false;n::finished=true;
 n::interior=7;assert(!LLMPCommunityReadOnFoot());n::interior=0xffffffffu;assert(!LLMPCommunityReadOnFoot());n::interior=0;
 n::usingCar=4;assert(!LLMPCommunityReadOnFoot());n::usingCar=-1;assert(!LLMPCommunityReadOnFoot());n::usingCar=0;
 n::ped=-1;assert(!LLMPCommunityReadOnFoot());n::ped=9;
 n::model=0;assert(!LLMPCommunityReadOnFoot());n::model=0x6f0783f5u;
 n::changePedDuringRead=true;assert(!LLMPCommunityReadOnFoot());n::changePedDuringRead=false;n::ped=9;
 n::changeControlDuringRead=true;assert(!LLMPCommunityReadOnFoot());n::changeControlDuringRead=false;n::control=true;
 llmp_native::scene_camera_observation().scripted("main",true);assert(!LLMPCommunityReadOnFoot());llmp_native::scene_camera_observation().scripted("main",false);
 for(auto h:{0x30CD2F1Fu,0x028227F7u,0x1B067237u,0x2B5C06E6u,0x4A906237u}){
    n::missing=h;const auto before=n::native_reads;assert(!LLMPCommunityReadOnFoot()&&before==n::native_reads);
 }
 n::missing=0;assert(LLMPCommunityReadOnFoot());
 // Draw-only preview reader: a vehicle is allowed, every other unsafe scene is not.
 const char* why="";auto pose=[&]{return LLMPCommunityReadPose(&why);};
 assert(pose());n::car=true;n::usingCar=5;assert(pose()&&!LLMPCommunityReadOnFoot());n::car=false;n::usingCar=0;
 n::ragdoll=true;assert(pose());n::ragdoll=false;
 auto hold=[&](bool& value,bool set){const auto old=value;value=set;assert(!pose()&&*why);value=old;};
 hold(n::ready,false);hold(n::playing,false);hold(n::control,false);hold(n::dead,true);hold(n::pedExists,false);
 hold(n::pedDead,true);hold(n::mission,true);hold(n::faded,true);hold(n::positionKnown,false);
 n::loaded=true;n::finished=false;assert(!pose());n::loaded=false;n::finished=true;
 n::interior=7;assert(!pose());n::interior=0xffffffffu;assert(!pose());n::interior=0;
 n::changePedDuringRead=true;assert(!pose());n::changePedDuringRead=false;n::ped=9;
 llmp_native::scene_camera_observation().scripted("main",true);assert(!pose());llmp_native::scene_camera_observation().scripted("main",false);
 // Exact generated coherent pose sampler -> private observer -> real mailbox
 // -> native wire encoding. No entity creation, movement, domain or game writes.
 using namespace std::chrono_literals;using O=llct1::PrivatePoseObserver::Status;
 llct1::PrivatePoseObserver denied;StagePipe invalid;
 auto now=llct1::FrameMailbox::Clock::now();const auto before=n::native_reads;
 assert(LLMPCommunityPrivatePoseFrame(denied,&invalid,false,true,true,now)==O::Blocked&&invalid.stopped&&n::native_reads==before);
 llct1::PrivatePoseObserver observer;StagePipe pipe;
 for(unsigned i=0;i<119;++i){now+=16ms;assert(LLMPCommunityPrivatePoseFrame<StagePipe>(observer,nullptr,true,true,true,now)==O::Warming);}
 now+=16ms;assert(LLMPCommunityPrivatePoseFrame<StagePipe>(observer,nullptr,true,true,true,now)==O::Ready);
 now+=16ms;assert(LLMPCommunityPrivatePoseFrame(observer,&pipe,true,true,true,now)==O::PoseQueued);
 const auto capture=pipe.mailbox.take(now);assert(capture);
 std::array<uint8_t,13> wire{};assert(llct1::encode_pose(capture->position,wire)&&wire[0]=='P'&&
   llct1::get_u32(wire.data()+1)==std::bit_cast<uint32_t>(1.f)&&llct1::get_u32(wire.data()+5)==std::bit_cast<uint32_t>(2.f)&&
   llct1::get_u32(wire.data()+9)==std::bit_cast<uint32_t>(3.f));
 llct1::Snapshot snap{};snap.self.epoch[0]=1;snap.self.generation=7;
 assert(pipe.mailbox.publish(*capture,snap,now+1ms));now+=16ms;
 assert(LLMPCommunityPrivatePoseFrame(observer,&pipe,true,true,true,now)==O::SnapshotObserved&&observer.peer_count()==0);
 n::usingCar=5;now+=16ms;assert(LLMPCommunityPrivatePoseFrame(observer,&pipe,true,true,true,now)==O::Unsafe&&pipe.stopped);
 assert(!observer.peer_count()&&!pipe.mailbox.take(now));n::usingCar=0;
 std::puts("Actual generated Community coherent read-only on-foot sampler and stock ordinary local model preflight passed; production still blocked");
}
'''
    with tempfile.TemporaryDirectory(dir=os.environ.get("TMPDIR")) as d:
        q=Path(d);p=q/"fixture.cpp";exe=q/("fixture.exe" if os.name=="nt" else "fixture");p.write_text(cpp)
        if os.name=="nt" and os.environ.get("LLMP_TEST_MSVC")=="1":
            subprocess.run(["cl","/nologo","/std:c++20","/EHsc","/W4","/DWIN32_LEAN_AND_ME","/DNOMINMAX","/FIwinsock2.h",
                "/I"+str(ROOT/"game-adapters/liberty-pro-max"),"/I"+str(ROOT/"game-client"),
                str(p),"/Fe:"+str(exe),"/link","ws2_32.lib"],cwd=q,check=True)
        else:
            subprocess.run([os.environ.get("CXX","c++"),"-std=c++20","-Wall","-Wextra","-Werror",
                "-isystem",str(ROOT/"game-adapters/liberty-pro-max"),"-isystem",str(ROOT/"game-client"),str(p),"-o",str(exe)],cwd=q,check=True)
        subprocess.run([str(exe)],cwd=q,check=True)

if __name__=="__main__":main(Path(sys.argv[1]))
