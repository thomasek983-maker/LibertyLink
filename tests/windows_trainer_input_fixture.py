#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Test exact generated Windows trainer key ownership and transition handling."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import patch_engine


def main(repo):
    patch_engine.verify(repo, "windows")
    source, *_ = patch_engine.transform(*((repo / path).read_text(encoding="utf-8")
        for path in ("src/sync/remote_players.cpp", "src/dllmain.cpp",
                     "src/net/protocol.h", "src/sync/remote_players.h")))
    # The old source sampled only F4's initial held state and did not bind key
    # edges to a continuous foreground window. Reproduce it exactly before fix.
    begin = source.find("struct WindowsTrainerInput {")
    if begin >= 0:
        end = source.index("\n};", begin) + len("\n};")
        adapter = source[begin:end]
        sample = "trainer.sample(now, hwnd, [](int k){return physical[k];});return trainer.frame;"
    else:
        begin = source.index("  static bool keys[256]{},trainer_keys[256]{},mini_keys[256]{};")
        end = source.index("\n  MiniGameKeyFrame mini_input;", begin)
        adapter = ""
        sample = "bool direct_key=false;\n" + source[begin:end] + "\n return trainer_input;"
    cpp = r'''
#include "llmp_menu.h"
#include <cstdio>
using namespace llmp_native;
static bool physical[256]{};
constexpr int VK_F4=0x73,VK_F10=0x79,VK_F3=0x72;
static uintptr_t hwnd=1;
namespace input {
bool pressed(int k,bool& old){bool down=physical[k];bool edge=down&&!old&&hwnd!=0;old=down;return edge;}
}
''' + adapter + r'''
int main(){
 int failed=0;
 auto check=[&](bool result,const char* description){if(!result){++failed;std::fprintf(stderr,"FAILED %s\n",description);}};
 auto now=Clock::now();
''' + ("WindowsTrainerInput trainer;" if adapter else "") + r'''
 auto tick=[&](){
  now+=std::chrono::milliseconds(16);
''' + sample + r'''
 };
 physical[0x74]=true;check(!tick().pressed(0x74),"F5 already held on first playable frame");
 physical[0x74]=false;tick();
 physical[0x74]=true;check(tick().pressed(0x74),"fresh focused F5 event");
 check(!tick().pressed(0x74),"hold is not repeat");
 physical[0x74]=false;tick();
 hwnd=0;tick();
 hwnd=1;physical[0x78]=true;check(!tick().pressed(0x78),"F9 held while foreground returns");
 check(!tick().pressed(0x78),"held on refocus stays disarmed");
 physical[0x78]=false;tick();
 physical[0x78]=true;check(tick().pressed(0x78),"fresh F9 after release");
 physical[0x78]=false;tick();
 hwnd=2;physical[0x0d]=true;check(!tick().pressed(0x0d),"Enter on window identity change");
 physical[0x0d]=false;tick();
 physical[0x0d]=true;now+=std::chrono::seconds(2);check(!tick().pressed(0x0d),"Enter after invalid or stalled frame interval");
 return failed!=0;
}
'''
    if adapter:
        start=source.index("struct WindowsTrainer {")
        trainer=source[start:source.index("\n};",start)+len("\n};")]
        visual = r"""
#include "llmp_trainer_ui.h"
#include "llmp_trainer_policy.h"
#include <cassert>
#include <type_traits>
namespace n {
 using Ped=uint32_t;
 struct Vector3 {float x=0,y=0,z=0;};
 static bool mission=false;
 static uint32_t car=0;
 static std::vector<uint32_t> mutations;
 // Void natives in this ABI also return data through out-arguments. Only the
 // reviewed reads below are not mutations; every other void call still counts.
 static bool read_only(uint32_t h){return h==0x028227F7u||h==0x12AA6D71u||h==0x384B3876u||h==0x737F24F9u||h==0x571152F5u||h==0x16DD2D00u||h==0x4C1E75DBu;}
 bool handler(uint32_t){return true;}
 template<class T=void,class... A> T invoke(uint32_t hash,A...){
  if constexpr(std::is_same_v<T,bool>){return hash==0x2BC64736u&&mission;}
  else if constexpr(!std::is_void_v<T>){return T{};}
  else if(!read_only(hash))mutations.push_back(hash);
 }
 bool DoesCharExist(uint32_t p){return p==9;}
 bool IsCharDead(uint32_t){return false;}
 bool IsCharInAnyCar(uint32_t){return car!=0;}
 uint32_t StoreCarCharIsInNoSave(uint32_t){return car;}
 bool DoesVehicleExist(uint32_t h){return h&&h==car;}
 uint32_t GetCarModel(uint32_t){return 123;}
 uint32_t GetDriverOfCar(uint32_t){return 9;}
 bool IsModelInCdimage(uint32_t){return true;}
 void RequestModel(uint32_t){}
 bool HasModelLoaded(uint32_t){return true;}
 float GetCharHeading(uint32_t){return 0;}
 uint32_t CreateCar(uint32_t,Vector3){return car;}
 void WarpCharIntoCar(uint32_t,uint32_t){}
 void MarkModelAsNoLongerNeeded(uint32_t){}
 bool IsPedRagdoll(uint32_t){return false;}
 uint32_t GetPlayerChar(uint32_t){return 9;}
 uint32_t GetCharModel(uint32_t){return 123;}
 bool IsThisModelAPed(uint32_t){return true;}
 template<class C> void GetCarColours(uint32_t,C& a,C& b){a=b=0;}
 void ChangeCarColour(uint32_t,uint32_t,uint32_t){mutations.push_back(0x06441EAFu);}
}
static bool llmp_community_requested(){return false;}
static bool minigame_active(){return false;}
""" + trainer + r"""
using namespace llmp_native;
int main(){
 WindowsTrainer t;
 Client client; Menu menu;menu.init("127.0.0.1",27890,true,DiscoveryScope::LoopbackOnly);
 auto now=Clock::now();std::vector<std::string> labels;
 auto render=[&](int key,int extra=0){
  now+=std::chrono::milliseconds(100);labels.clear();
  t.frame(client,menu,9,1,now,[&](int vk){return vk==key||vk==extra;},
  [&](float x,float y,float w,float h,unsigned r,unsigned g,unsigned b,unsigned a){
   assert(x>=0&&y>=0&&w>0&&h>0&&x+w<=1.001f&&y+h<=1.001f&&r<=255&&g<=255&&b<=255&&a<=255);},
  [&](float x,float y,const std::string& value,float scale,unsigned r,unsigned g,unsigned b){
    assert(x>=0&&y>=0&&x<1&&y<1&&scale>0&&r<=255&&g<=255&&b<=255&&value.size()<128);
    labels.push_back(value);});
  assert(labels.size()<=TrainerUiLayout::text_budget);
 };
 auto has=[&](const std::string& name){return std::find(labels.begin(),labels.end(),name)!=labels.end();};
 render(0x73);assert(t.shown&&t.page==WindowsTrainer::Home);
 assert(has("KEYBOARD / MOUSE UNVERIFIED")||has("KLAVESNICE / MYS NEOVERENA"));
 render(0x28,0x0d);assert(t.page==WindowsTrainer::Home&&t.cursor==1);
 render(0x26);assert(t.cursor==0);
 render(0x25,0x27);assert(t.page==WindowsTrainer::Home);
 render(0x0d);assert(t.page==WindowsTrainer::Player&&has("God mode"));
 // One-shot/toggle effects require unambiguous Enter, not directional keys.
 n::mutations.clear();render(0x25,0x0d);assert(!t.god&&n::mutations.empty());
 render(0x25);assert(!t.god&&n::mutations.empty());
 render(0x28,0x0d);assert(t.cursor==1&&!t.never_wanted&&n::mutations.empty());
 render(0x26);assert(t.cursor==0);
 render(0x0d);assert(t.god&&!n::mutations.empty());render(0x0d);assert(!t.god);
 render(0x08);assert(t.page==WindowsTrainer::Home);
 // A genuine adjustable row must still respond to one horizontal edge.
 render(0x28);render(0x28);render(0x0d);assert(t.page==WindowsTrainer::Wanted);
 n::mutations.clear();render(0x27);assert(!n::mutations.empty());
 n::mutations.clear();render(0x25,0x27);assert(n::mutations.empty());
 render(0x08);assert(t.page==WindowsTrainer::Home);
 for(int k=0;k<5;k++)render(0x28);
 render(0x0d);assert(t.page==WindowsTrainer::Weapons);
 for(int k=0;k<13;k++)render(0x28);
 assert(t.first_rows[size_t(WindowsTrainer::Weapons)]>0);
 render(0x08);assert(t.page==WindowsTrainer::Home&&t.cursor==0);
 t.suspend_ui();assert(!t.shown&&t.cursor==0&&t.page==WindowsTrainer::Home);
 for(const auto first:t.first_rows)assert(first==0);
 menu.join_configured(client);assert(menu.active()&&!client.connected(now));
 trainer_session_rights=0;n::mutations.clear();
 render(0x73);render(0x0d);
 assert(t.shown&&t.page==WindowsTrainer::Player&&has("God mode"));
 assert(has("LOCKED")||has("ZAMCENO"));
 render(0x0d);assert(n::mutations.empty());
 // A visible locked row cannot reach a native effect through Enter.
 render(0x25);assert(n::mutations.empty());
 render(0x08);render(0x08);assert(!t.shown);
 std::puts("Windows native F4 presentation, scroll, keyboard and locked action integration passed");
}
"""
    else:
        visual = None
    with tempfile.TemporaryDirectory() as td:
        p=Path(td)/"trainer.cpp"; exe=Path(td)/"trainer"
        p.write_text(cpp,encoding="utf-8")
        subprocess.run([os.environ.get("CXX","c++"),"-std=c++20","-I"+str(ROOT/"game-adapters/liberty-pro-max"),str(p),"-o",str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
        if visual:
            p=Path(td)/"visual.cpp";exe=Path(td)/"visual"
            p.write_text(visual,encoding="utf-8")
            subprocess.run([os.environ.get("CXX","c++"),"-std=c++20","-I"+str(ROOT/"game-adapters/liberty-pro-max"),str(p),"-o",str(exe)],check=True)
            subprocess.run([str(exe)],check=True)
    print("Generated Windows trainer input transition cases passed")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
