#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exercise exact generated caller with mocked provider ownership and real
shared layout/mouse state plus exact production permission dispatch.
No actual game/input/runtime loading.
"""
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from patch_caller import transform,LPM_PIN,PROVIDER_PIN
root=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(root/'tools'))
from patch_liberty_pro_max import transform as production
lpm=Path(sys.argv[1]).resolve();runtime=Path(sys.argv[2]).resolve()
for repo,pin in [(lpm,LPM_PIN),(runtime,PROVIDER_PIN)]:
    assert subprocess.check_output(['git','-C',str(repo),'rev-parse','HEAD'],text=True).strip()==pin
# This is the exact header installed by the separate 9179919 source experiment.
assert hashlib.sha256((runtime/'src/runtime/hle/llmp_mouse_experiment.h').read_bytes()).hexdigest()=="eec78e48a7bd0afb20c3caff0763c7fd27b738088341aeefb57b374251d96a4c"
mac=transform(production(subprocess.check_output(['git','-C',str(lpm),'show','HEAD:src/trainer.cpp'],text=True)))
assert 'TrainerUi::draw(Rect,Text,layout,PageTitle(page),mode,notice,rows,selected,g.menu,sample.ready,sample.x,sample.y)' in mac
assert 'if(TrainerMayAct(it.permission))it.act(0);' in mac
assert 'MouseCancel(true);\n  TrainerBlockInput();' in mac
assert 'if(!on_main){mouse_main_frame=0;mouse_off_thread=true;}' in mac
assert 'if(!recomp::OnMainThread())mouse_off_thread=true;' in mac
assert 'if(llmp_community::requested()){SuspendTrainerUI();LLMPCommunityFrame();return;}' in mac
assert 'if(g_ran_frame!=g_main_frame)SuspendTrainerUI();' in mac
assert 'MouseIntentStillOwned(intent)' in mac
def between(a,b):return a+mac.split(a,1)[1].split(b,1)[0]
keys=between('static bool trainer_blocked_keys[256]={};','// --- What the trainer keeps')
policy=between('uint32_t TrainerOwnVehicle() {','// --- Actions.')
drawing=between('float trainer_open_amount=0.f;','// --- The quick keys')
suspend=between('void SuspendTrainerUI() {','bool TrainerDrawReady()')
source=r'''
#include "llmp_trainer_ui.h"
#include "llmp_trainer_policy.h"
#include "runtime/hle/llmp_mouse_experiment.h"
#include <cassert>
#include <atomic>
#include <unordered_map>
#include <functional>
#include <climits>
using namespace llmp_native;
namespace recomp{
std::atomic<uint8_t> g_key_down[256]{};
bool main_thread=true,provider_ready=false,provider_down=false;
float px=.5f,py=.5f;
uint64_t request=0,last=0;
int starts=0,stops=0,reads=0,revoke_on_read=-1;
bool OnMainThread(){return main_thread;}
void TrainerMouseRequest(uint64_t epoch){
  assert(main_thread);
  if(!epoch){request=0;provider_ready=false;++stops;return;}
  if(epoch==request)return;
  assert(epoch>last);last=epoch;request=epoch;provider_ready=false;++starts;
}
llmp_mouse_experiment::Snapshot TrainerMouseRead(){
  assert(main_thread);++reads;if(reads==revoke_on_read)provider_ready=false;
  return {provider_ready&&request,provider_down,px,py,request};
}
}
namespace llmp_community {bool is_requested=false;bool requested(){return is_requested;}}
namespace llmp_native {bool minigame_menu_open=false,minigame_input_owned=false;}
enum : uint8_t {VK_BACK=8,VK_RETURN=13,VK_LEFT=37,VK_UP,VK_RIGHT,VK_DOWN,VK_F4=0x73,VK_F5,VK_F6,VK_F7,VK_F8,VK_F9};
constexpr uint32_t IS_CHAR_IN_ANY_CAR=0x71184DA3,GET_CAR_CHAR_IS_USING=0x1B067237,IS_PLAYER_CONTROL_ON=0x30CD2F1F,IS_PAUSE_MENU_ACTIVE=0x6C4568A7;
struct State{uint32_t ped=9,player=2;bool menu=false;std::vector<int> pages{0};std::unordered_map<int,int> cursor;}g;
static int context=0;static int* g_c=&context;
static uint32_t output=0,missing=0;
static bool mission=false,ped_exists=true,dead=false,fade=false,playing=true,control=true,paused=false,in_car=false;
namespace natives {bool Find(int&,uint32_t h){return h!=missing;}}
static uint32_t CurrentCar(){return 0;}
static bool B(uint32_t h,std::initializer_list<uint32_t>){
 switch(h){case 0x46531797:return ped_exists;case 0x2BC64736:return mission;case 0x6A6B4F18:return dead;case 0x59EE3A11:return fade;
 case 0x08274BA4:return playing;case IS_PLAYER_CONTROL_ON:return control;case IS_PAUSE_MENU_ACTIVE:return paused;case IS_CHAR_IN_ANY_CAR:return in_car;default:return false;}
}
static uint32_t Out(int){return 1;}static uint32_t OutVal(int){return output;}static void Wr32(uint32_t,uint32_t v){output=v;}
static void N(uint32_t,std::initializer_list<uint32_t>){}
''' + policy + r'''
struct Item {const char* label;std::string value;std::function<void(int)> act;int page=-1;TrainerPermissionKind permission=TrainerPermissionKind::OfflineOnly;};
static int actions=0,notices=0;
static std::string dynamicValue="A";
static void Say(const std::string&){++notices;}
static std::vector<Item> PageItems(int page){
  std::vector<Item> rows;
  if(page==0)rows.push_back({"Sub category","",{},1});
  else rows.push_back({"Heal first","",[](int){++actions;},-1,TrainerPermissionKind::Heal});
  rows.push_back({"Heal",dynamicValue,[](int){++actions;},-1,TrainerPermissionKind::Heal});
  for(int i=0;i<20;++i)rows.push_back({"Locked offline","",[](int){++actions;},-1,TrainerPermissionKind::OfflineOnly});
  return rows;
}
static int g_line=0,g_bank=0;
static std::vector<std::string> rendered;
static void Rect(float,float,float,float,unsigned,unsigned,unsigned,unsigned){}
static void Text(float,float,const std::string& s,float,unsigned,unsigned,unsigned){++g_line;rendered.push_back(s);}
static std::string PageTitle(int p){return p?"Sub category":"Trainer";}
uint32_t g_main_frame=1,g_ran_frame=1;
''' + keys + drawing + suspend + r'''
void frame(bool toggle=false,bool allow=true){rendered.clear();MenuFrame(toggle,allow);}
void physical(uint8_t key,bool down){recomp::g_key_down[key]=down;}
void point(TrainerUiBox b){recomp::px=b.x+b.w*.5f;recomp::py=b.y+b.h*.5f;}
void row(size_t index){point(mouse_present.layout.row(index));}
void press(){recomp::provider_down=true;frame();}
void release(){recomp::provider_down=false;frame();}
void click(){press();release();}
void open(){
  OpenMenu(false);g.pages={0};g.cursor.clear();OpenMenu(true);trainer_open_amount=1;mouse_main_frame=g_main_frame;
  frame();assert(recomp::request&&!mouse_owned); // initial pending must NOT be cancelled by draw
  recomp::provider_ready=true;recomp::provider_down=false;frame();assert(mouse_owned&&mouse_present_token);
  frame(); // observed release after first presentation
}
int main(){
  unsetenv("LLMP_MAC_MOUSE_EXPERIMENT");unsetenv("LLMP_MAC_TRAINER_MOUSE_CALLER");
  g.menu=true;trainer_open_amount=1;mouse_main_frame=g_main_frame;frame();
  assert(!recomp::request&&!mouse_owned&&recomp::starts==0);
  setenv("LLMP_MAC_MOUSE_EXPERIMENT","1",1);setenv("LLMP_MAC_TRAINER_MOUSE_CALLER","1",1);
  trainer_network_active=true;trainer_session_rights=1;
  // Initial capture cannot turn an already-held click into an action.
  OpenMenu(false);OpenMenu(true);trainer_open_amount=1;frame();assert(recomp::request&&!mouse_owned);
  recomp::provider_ready=true;recomp::provider_down=true;frame();assert(mouse_owned);
  row(1);frame();release();assert(actions==0);
  click();assert(actions==1); // fresh press/release through actual TrainerMayAct
  // A release on a different row is not the same presented control.
  row(1);press();row(2);release();assert(actions==1);
  // Locked LAN action uses existing central gate (no privilege).
  trainer_session_rights=0;frame();row(1);frame();click();assert(actions==1&&notices>=1);
  // Value/ACL changes while button held invalidate snapshot token.
  trainer_session_rights=1;frame();row(1);frame();press();dynamicValue="B";release();assert(actions==1);
  frame();row(1);press();trainer_session_rights=0;release();assert(actions==1);
  trainer_session_rights=1;frame();
  // Keyboard page change while pressed cannot replay click in new page.
  row(0);frame();press();physical(VK_RETURN,true);frame();physical(VK_RETURN,false);frame();
  assert(g.pages.size()==2&&actions==1);row(0);release();assert(actions==1);
  frame();row(0);click();assert(actions==2);
  // Navigation controls are local-only, and scroll page/cursor can change only.
  point(mouse_present.layout.down());click();assert(g.cursor[1]>=7&&actions==2);
  point(mouse_present.layout.up());click();assert(actions==2);
  point(mouse_present.layout.back());click();assert(g.pages.size()==1&&actions==2);
  // Simultaneous keyboard Enter and mouse release produce only ONE dispatch.
  row(1);frame();press();physical(VK_RETURN,true);release();physical(VK_RETURN,false);frame();
  assert(actions==3);
  // Provider ownership loss mid-press revokes immediately and stays blocked.
  row(1);frame();press();const int stop_before=recomp::stops;recomp::provider_ready=false;release();
  assert(actions==3&&mouse_blocked&&!recomp::request&&recomp::stops>stop_before);
  recomp::provider_ready=true;frame();assert(!recomp::request);
  open();row(1);frame();press();recomp::revoke_on_read=recomp::reads+2;release();
  assert(actions==3&&!recomp::request);recomp::revoke_on_read=-1;
  open();row(1);frame();press();mission=true;release();assert(actions==3&&!recomp::request&&mouse_blocked);
  mission=false;open();assert(!mouse_blocked);
  // Explicit close, F10/F3 ownership, missing native and unsafe main-frame
  // proof each revoke rather than drawing or forwarding a stale action.
  point(mouse_present.layout.close());click();assert(!g.menu&&!recomp::request&&actions==3);
  open();frame(false,false);assert(!g.menu&&!recomp::request);
  open();minigame_input_owned=true;frame();assert(!recomp::request);minigame_input_owned=false;
  open();missing=IS_PLAYER_CONTROL_ON;frame();assert(!recomp::request);missing=0;
  open();mouse_main_frame=0;frame();assert(!recomp::request);mouse_main_frame=g_main_frame;
  open();const auto epoch=mouse_epoch;recomp::main_thread=false;
  // No provider API on wrong thread; bounded lease + next main-frame cancellation.
  MouseCancel(true);assert(mouse_off_thread&&recomp::request==epoch);
  recomp::main_thread=true;MouseCancel(true);mouse_off_thread=false;assert(!recomp::request);
  open();SuspendTrainerUI();assert(!g.menu&&!recomp::request);
  std::puts("exact experimental Mac caller: owned pointer only; held/changed/revoked/locked/unsafe clicks and keyboard arbitration PASS");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    src=Path(tmp)/"fixture.cpp";exe=Path(tmp)/"fixture"
    src.write_text(source)
    subprocess.run([os.getenv("CXX","c++"),"-std=c++20","-Wall","-Wextra","-Werror","-pthread",
                    "-isystem",str(root/"game-adapters/liberty-pro-max"),"-isystem",str(runtime/"src"),str(src),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
