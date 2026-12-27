#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compile actual generated Mac trainer keyboard, pages and shared rendering.
Uses a pinned upstream source checkout (HEAD, not its modified worktree).
No guest data, game execution, or speculative mouse acquisition.

Audit boundary: LPM 9bc800e54577fe1d6b11d122e1e016a362473b6e
trainer.cpp OpenMenu explicitly keeps game movement; NoInputWhileMenu only
masks script-native results. widescreen.cpp f_00B4D880 GET_MOUSE_POSITION
normalizes the guest pointer, including web-frame transform, but proves
neither physical pointer focus nor exclusive ownership. x86recomp
81f4bd71c2bf61ebb39fc3ec361c2be406ad91e3 user32_window.cpp
HandleSdlEvent emits RawInput before SetKey and window mouse messages;
dinput8.cpp OnRawInput buffers acquired-device mouse states. FreePointer,
focus loss, relative mode and virtual recentering further complicate a
safe coordinate mapping. A future host-side scoped interceptor must prove
all guest mouse ingress is suppressed, drain prior DI state, observe focus
and capture epochs, require released buttons before arming, and release
without replay. This fixture intentionally fails if the Mac render enables
mouse input; live capture and GTA IV behavior are not verified.
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'tools'))
from patch_liberty_pro_max import transform
upstream=Path(sys.argv[1])
assert subprocess.check_output(['git','-C',str(upstream),'rev-parse','HEAD'],text=True).strip()=='9bc800e54577fe1d6b11d122e1e016a362473b6e'
mac=transform(subprocess.check_output(['git','-C',str(upstream),'show','HEAD:src/trainer.cpp'],text=True))
def between(a,b):
    return a+mac.split(a,1)[1].split(b,1)[0]
assert 'TrainerUi::draw(Rect,Text,layout,PageTitle(page),mode,notice,rows,selected,g.menu,false)' in mac
assert 'GET_MOUSE_POSITION' not in mac and 'TrainerMouse' not in mac
assert 'if(llmp_community::requested()){SuspendTrainerUI();LLMPCommunityFrame();return;}' in mac
assert 'if(g_ran_frame!=g_main_frame)SuspendTrainerUI();' in mac
assert 'else { SuspendTrainerUI();' in mac
assert 'MenuFrame(trainer_toggle,!multiplayer_open&&trainer_draw_ready)' in mac
assert 'if(!trainer_draw_ready)SuspendTrainerUI();' in mac
keys=between('static bool trainer_blocked_keys[256]={};','// --- What the trainer keeps')
drawing=between('float trainer_open_amount=0.f;','// --- The quick keys')
suspend=between('void SuspendTrainerUI() {','bool TrainerDrawReady()')
source=r'''
#include "llmp_trainer_ui.h"
#include "llmp_trainer_policy.h"
#include <cassert>
#include <atomic>
#include <unordered_map>
#include <functional>
using namespace llmp_native;
namespace recomp{std::atomic<uint8_t> g_key_down[256]{};}
enum : uint8_t { VK_BACK=8,VK_RETURN=13,VK_LEFT=37,VK_UP,VK_RIGHT,VK_DOWN,VK_F4=0x73,VK_F5,VK_F6,VK_F7,VK_F8,VK_F9 };
struct State{bool menu=false;std::vector<int> pages{0};std::unordered_map<int,int> cursor;}g;
struct Item {const char* label;std::string value;std::function<void(int)> act;int page=-1;TrainerPermissionKind permission=TrainerPermissionKind::OfflineOnly;};
static int actions=0,lastDir=99,notices=0;
static bool TrainerLocalFreeRoam(){return true;}
static bool TrainerAvatarFreeRoam(){return true;}
static uint32_t TrainerOwnVehicle(){return 0;}
static bool TrainerMayAct(TrainerPermissionKind p){return trainer_permission_allowed(trainer_network_active,trainer_session_rights,p,true,false);}
static void Say(const std::string&){++notices;}
static std::vector<Item> PageItems(int page){
    std::vector<Item> rows;
    if(!page)rows.push_back({"Sub category","",{},1});
    else rows.push_back({"Heal","",[](int d){++actions;lastDir=d;},-1,TrainerPermissionKind::Heal});
    for(int i=0;i<20;++i)rows.push_back({"Action","value",[](int d){++actions;lastDir=d;},-1,TrainerPermissionKind::OfflineOnly});
    return rows;
}
static int g_line=0,g_bank=0;
static std::vector<std::string> rendered;
static bool invalidRect=false;
static void Rect(float x,float y,float w,float h,unsigned,unsigned,unsigned,unsigned){
    invalidRect|=x<0||y<0||x+w>1||y+h>1||w<0||h<0;
}
static void Text(float,float,const std::string& value,float,unsigned,unsigned,unsigned){++g_line;rendered.push_back(value);}
static std::string PageTitle(int page){return page?"Sub category":"Trainer";}
''' + keys + drawing + suspend + r'''
void physical(uint8_t key,bool down){recomp::g_key_down[key]=down;}
void frame(bool toggle=false,bool allow=true){MenuFrame(toggle,allow);}
int main(){
    // Start while Enter and Left are held from gameplay. Opening cannot act.
    physical(VK_RETURN,true);physical(VK_LEFT,true);physical(VK_F4,true);
    frame(Pressed(VK_F4));assert(g.menu);physical(VK_F4,false);assert(!Pressed(VK_F4));
    for(int i=0;i<32;++i)frame();
    assert(actions==0&&g.pages.size()==1&&g.cursor[0]==0);
    physical(VK_RETURN,false);physical(VK_LEFT,false);frame();
    physical(VK_RETURN,true);frame();assert(g.pages.back()==1&&actions==0);
    // Held Enter cannot act on the new submenu. Releasing then clicking (keyboard)
    // only goes through the existing permission-gated action.
    for(int i=0;i<32;++i)frame();
    assert(actions==0);physical(VK_RETURN,false);frame();
    trainer_network_active=true;trainer_session_rights=0;
    physical(VK_RETURN,true);frame();assert(actions==0&&notices==1);
    physical(VK_RETURN,false);frame();
    trainer_session_rights=1;
    physical(VK_RETURN,true);physical(VK_LEFT,true);frame();assert(actions==0);
    physical(VK_RETURN,false);physical(VK_LEFT,false);frame();
    physical(VK_RETURN,true);frame();assert(actions==1&&lastDir==0);
    // Losing menu ownership or the safe frame closes the overlay and blocks
    // held keys until release; quick cheats cannot execute through stale edges.
    physical(VK_F5,true);frame(false,false);assert(!g.menu);
    assert(!Pressed(VK_F5));SuspendTrainerUI();assert(!Pressed(VK_F5));
    physical(VK_F5,false);assert(!Pressed(VK_F5));physical(VK_F5,true);assert(Pressed(VK_F5));
    // Real shared draw path is compact, retains scroll by page and visibly locks
    // LAN actions; no pointer/provider is armed even if mouse buttons are held.
    trainer_session_rights=0;OpenMenu(true);trainer_open_amount=1;
    physical(1,true);rendered.clear();invalidRect=false;
    DrawMenu(1,PageItems(1),20);
    assert(trainer_first[1]==14&&!invalidRect&&size_t(g_line)<=TrainerUiLayout::text_budget);
    bool lock=false,keyboard=false;
    for(const auto& label:rendered){if(label=="LOCKED")lock=true;if(label.find("KEYBOARD")!=std::string::npos||label.find("keyboard")!=std::string::npos)keyboard=true;}
    assert(lock&&keyboard);
    DrawMenu(1,PageItems(1),19);assert(trainer_first[1]==14);
    DrawMenu(1,PageItems(1),0);assert(trainer_first[1]==0);
    SuspendTrainerUI();assert(!g.menu&&trainer_open_amount==0);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    src=Path(tmp)/'mac_trainer_ui.cpp';exe=Path(tmp)/'mac_trainer_ui'
    src.write_text(source)
    subprocess.run([os.getenv('CXX','c++'),'-std=c++20','-Wall','-Wextra','-Werror','-pthread',
                    '-isystem',str(root/'game-adapters/liberty-pro-max'),str(src),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('Mac actual trainer keyboard barriers, permission dispatch, scroll and shared keyboard-only drawing PASS')
