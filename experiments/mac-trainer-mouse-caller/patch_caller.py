#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Generate a SEPARATE experimental trainer translation unit.
Production source and build targets remain untouched.
"""
import hashlib
from pathlib import Path
import sys

# Exact d57 production transform of reviewed LPM 9bc800e trainer.cpp.
PRODUCTION_SHA="277ab0f2344870f0a6bbe5f3b003ac64e7fc5650a7ba5a1cd34b1766c701fef9"
LPM_PIN="9bc800e54577fe1d6b11d122e1e016a362473b6e"
PROVIDER_PIN="81f4bd71c2bf61ebb39fc3ec361c2be406ad91e3"
def once(s,a,b):
    if s.count(a)!=1:raise ValueError(f"unsupported exact experimental trainer anchor {a!r}")
    return s.replace(a,b,1)

def transform(s):
    if hashlib.sha256(s.encode()).hexdigest()!=PRODUCTION_SHA:raise ValueError("requires exact generated d57 production trainer")
    s=once(s,'#include "llmp_trainer_ui.h"','#include "llmp_trainer_ui.h"\n#include "runtime/hle/llmp_mouse_experiment.h"\n// Exact pinned user32_window.h declaration; do not import a guessed SDL API.\nnamespace recomp { bool OnMainThread(); }')
    s=once(s,'void DrawMenu(int page, const std::vector<Item>& items, int cur) {',r'''// Experimental source-only caller. No provider is armed unless both
// independent explicit opt-ins and all live ownership checks succeed.
static std::atomic<uint32_t> mouse_main_frame{0};
static std::atomic<bool> mouse_off_thread{false};
extern uint32_t g_main_frame;
extern uint32_t g_ran_frame;
static uint64_t mouse_high_epoch=0,mouse_epoch=0,mouse_present_high=0,mouse_present_token=0;
static bool mouse_blocked=false,mouse_owned=false;
static llmp_native::Clock::time_point mouse_requested_at{};
static llmp_native::TrainerMouse mouse_input{};
struct MouseItemKey {
  std::string label,value;
  int page;
  llmp_native::TrainerPermissionKind permission;
  bool action,locked;
  bool operator==(const MouseItemKey&)const=default;
};
struct MousePresentation {
  int page=-1;
  llmp_native::TrainerUiLayout layout{};
  bool lan=false;
  uint16_t rights=0;
  uint32_t own_vehicle=0,ped=0;
  std::vector<MouseItemKey> items;
  bool same(const MousePresentation& b)const {
    return page==b.page&&layout.x==b.layout.x&&layout.y==b.layout.y&&layout.w==b.layout.w&&
      layout.h==b.layout.h&&layout.openness==b.layout.openness&&layout.count==b.layout.count&&
      layout.first==b.layout.first&&lan==b.lan&&rights==b.rights&&own_vehicle==b.own_vehicle&&ped==b.ped&&items==b.items;
  }
};
static MousePresentation mouse_present{};
bool MouseExperimentOptIn() {
  const char* caller=std::getenv("LLMP_MAC_TRAINER_MOUSE_CALLER");
  const char* runtime=std::getenv("LLMP_MAC_MOUSE_EXPERIMENT");
  return caller&&std::strcmp(caller,"1")==0&&runtime&&std::strcmp(runtime,"1")==0;
}
void MouseForgetPresentation() {
  mouse_input.reset();mouse_present_token=0;mouse_present={};
}
void MouseCancel(bool block) {
  // The exact provider API is host-main-thread-only. Off-thread interruption
  // MUST NOT dispatch or renew; the next main tick revokes, and the runtime
  // independently rejects focus loss/expired 250ms ownership.
  if(!recomp::OnMainThread()){mouse_off_thread=true;return;}
  if(mouse_epoch)recomp::TrainerMouseRequest(0);
  mouse_epoch=0;mouse_owned=false;mouse_requested_at={};
  mouse_blocked=block;MouseForgetPresentation();
}
void MouseMenuTransition(bool open,bool was_open) {
  if(!recomp::OnMainThread()){mouse_off_thread=true;return;}
  if(!open){MouseCancel(false);return;}
  if(!was_open){MouseCancel(false);return;}
  MouseForgetPresentation(); // new category; keep valid lease, never a held click
}
bool MouseSceneSafe() {
  if(!MouseExperimentOptIn()||!recomp::OnMainThread()||mouse_off_thread.load()||
      !mouse_main_frame.load()||mouse_main_frame.load()!=g_main_frame||g_ran_frame!=g_main_frame||
      !g.menu||!g_c||llmp_community::requested()||llmp_native::multiplayer_menu_open||
      llmp_native::minigame_menu_open||llmp_native::minigame_input_owned||!TrainerLocalFreeRoam())return false;
  // Exact LPM pad_feedback.cpp playing/control and current-vehicle natives.
  for(uint32_t h:{0x08274BA4u,uint32_t(IS_PLAYER_CONTROL_ON),uint32_t(IS_PAUSE_MENU_ACTIVE),uint32_t(IS_CHAR_IN_ANY_CAR)})
    if(!natives::Find(*g_c,h))return false;
  return B(0x08274BA4u,{g.player})&&B(IS_PLAYER_CONTROL_ON,{g.player})&&
    !B(IS_PAUSE_MENU_ACTIVE,{})&&!B(IS_CHAR_IN_ANY_CAR,{g.ped});
}
llmp_native::TrainerUiLayout MouseLayout(int page,size_t count,size_t cursor){
  // Stable visual/hit geometry once interactive; no click during animation.
  const float openness=trainer_open_amount>=.97f?1.f:trainer_open_amount;
  return llmp_native::TrainerUiLayout::make(count,cursor,trainer_first[page],openness);
}
MousePresentation MouseDescribe(int page,const std::vector<Item>& items,const llmp_native::TrainerUiLayout& layout) {
  using namespace llmp_native;
  MousePresentation p;p.page=page;p.layout=layout;p.lan=trainer_network_active;
  p.rights=trainer_session_rights;p.own_vehicle=trainer_local_vehicle;p.ped=g.ped;
  const bool free=!p.lan||TrainerLocalFreeRoam(),own=!p.lan||TrainerOwnVehicle()!=0;
  for(const auto& it:items) {
    const bool locked=it.page<0&&it.act&&!trainer_permission_allowed(p.lan,p.rights,it.permission,free,own);
    p.items.push_back({it.label,it.value,it.page,it.permission,bool(it.act),locked});
  }
  return p;
}
bool MouseSampleValid(const llmp_mouse_experiment::Snapshot& sample) {
  return sample.ready&&sample.epoch==mouse_epoch&&mouse_epoch&&std::isfinite(sample.x)&&std::isfinite(sample.y)&&
         sample.x>=.008f&&sample.x<=.982f&&sample.y>=.008f&&sample.y<=.982f;
}
llmp_mouse_experiment::Snapshot MouseReadOwned() {
  if(!mouse_epoch)return {};
  if(!MouseSceneSafe()){MouseCancel(true);return {};}
  if(!mouse_owned)return {};
  const auto p=recomp::TrainerMouseRead();
  if(!MouseSampleValid(p)){MouseCancel(true);return {};}
  return p;
}
llmp_mouse_experiment::Snapshot MouseRenew(bool stable) {
  using Clock=llmp_native::Clock;
  if(!recomp::OnMainThread()){mouse_off_thread=true;return {};}
  if(!MouseSceneSafe()){if(mouse_epoch)MouseCancel(true);return {};}
  if(mouse_blocked||!stable)return {};
  const auto now=Clock::now();
  if(!mouse_epoch) {
    if(mouse_high_epoch==UINT64_MAX){MouseCancel(true);return {};}
    mouse_epoch=++mouse_high_epoch;mouse_requested_at=now;mouse_owned=false;MouseForgetPresentation();
  }
  // Old provider has no pending/revoked status. Permit initial arming only
  // briefly; after one owned sample any non-ready/mismatch immediately stops.
  if(!mouse_owned&&(now<mouse_requested_at||now-mouse_requested_at>std::chrono::milliseconds(180))){
    MouseCancel(true);return {};
  }
  recomp::TrainerMouseRequest(mouse_epoch);
  const auto sample=recomp::TrainerMouseRead();
  if(MouseSampleValid(sample)){mouse_owned=true;return sample;}
  if(mouse_owned||sample.ready)MouseCancel(true);
  return {};
}
struct MouseIntent { llmp_native::TrainerHit hit{},hover{}; llmp_mouse_experiment::Snapshot sample{}; uint64_t token=0; };
MouseIntent MouseStep(int page,const std::vector<Item>& items,int cur,bool keyboard) {
  using namespace llmp_native;
  MouseIntent out;
  if(!recomp::OnMainThread()){mouse_off_thread=true;return out;}
  const auto layout=MouseLayout(page,items.size(),size_t(std::max(cur,0)));
  out.sample=MouseRenew(layout.openness>=.97f);
  if(!out.sample.ready||keyboard||!mouse_present_token||!mouse_present.same(MouseDescribe(page,items,layout))){
    mouse_input.reset();return out;
  }
  out.token=mouse_present_token;
  out.hover=mouse_present.layout.hit(out.sample.x,out.sample.y);
  out.hit=mouse_input.update(true,out.sample.down,out.sample.x,out.sample.y,mouse_present.layout,mouse_present_token);
  return out;
}
bool MouseIntentStillOwned(const MouseIntent& intent) {
  if(!intent.token||intent.token!=mouse_present_token||g.pages.empty()||g.pages.back()!=mouse_present.page)return false;
  const int page=g.pages.back();
  const auto items=PageItems(page);
  const auto layout=MouseLayout(page,items.size(),size_t(std::max(g.cursor[page],0)));
  if(!mouse_present.same(MouseDescribe(page,items,layout)))return false;
  const auto current=MouseReadOwned();
  return current.ready&&!current.down&&current.epoch==intent.sample.epoch&&
    current.x==intent.sample.x&&current.y==intent.sample.y&&intent.token==mouse_present_token;
}
void MouseRememberDraw(int page,const std::vector<Item>& items,const llmp_native::TrainerUiLayout& layout,
                       bool owned) {
  if(!recomp::OnMainThread()){mouse_off_thread=true;return;}
  if(!owned||layout.openness<.97f){MouseForgetPresentation();return;}
  auto current=MouseDescribe(page,items,layout);
  if(mouse_present_token&&mouse_present.same(current))return;
  MouseForgetPresentation();
  if(mouse_present_high==UINT64_MAX){MouseCancel(true);return;}
  mouse_present=std::move(current);mouse_present_token=++mouse_present_high;
}

void DrawMenu(int page, const std::vector<Item>& items, int cur) {''')
    s=once(s,'const auto layout=TrainerUiLayout::make(items.size(),selected,trainer_first[page],trainer_open_amount);','const auto layout=MouseLayout(page,items.size(),selected);')
    s=once(s,'''  // Pinned Mac runtime still delivers mouse buttons to gameplay. Keep the
  // visual shared with Windows, but never arm the pointer input provider.
  const auto notice=czech_ui()?"Mac: klavesnice; mys neni bezpecne oddelena":"Mac: keyboard only; mouse capture unavailable";
  TrainerUi::draw(Rect,Text,layout,PageTitle(page),mode,notice,rows,selected,g.menu,false);''','''  const auto sample=MouseReadOwned();
  const auto notice=sample.ready?(czech_ui()?"MYS: EXPERIMENT / PRAVA RELACE":"MOUSE: EXPERIMENT / SESSION RIGHTS"):(czech_ui()?"Mac: klavesnice; mys neni bezpecne oddelena":"Mac: keyboard only; mouse capture unavailable");
  TrainerUi::draw(Rect,Text,layout,PageTitle(page),mode,notice,rows,selected,g.menu,sample.ready,sample.x,sample.y);
  MouseRememberDraw(page,items,layout,sample.ready);''')
    s=once(s,'  TrainerBlockInput();\n  g.menu=open;','  MouseMenuTransition(open,g.menu);\n  TrainerBlockInput();\n  g.menu=open;')
    s=once(s,'  const bool up = Repeat(VK_UP), down = Repeat(VK_DOWN), left = Repeat(VK_LEFT),\n             right = Repeat(VK_RIGHT), enter = Pressed(VK_RETURN), back = Pressed(VK_BACK);','''  const bool up = Repeat(VK_UP), down = Repeat(VK_DOWN), left = Repeat(VK_LEFT),
             right = Repeat(VK_RIGHT);
  bool enter = Pressed(VK_RETURN), back = Pressed(VK_BACK);''')
    s=once(s,'  if (n == 0) return;\n  if (!toggle && up)','''  if (n == 0) {MouseCancel(true);return;}
  cur=std::clamp(cur,0,n-1);
  bool keyboard=toggle||up||down||left||right||enter||back;
  for(uint8_t vk:{uint8_t(VK_F4),uint8_t(VK_UP),uint8_t(VK_DOWN),uint8_t(VK_LEFT),uint8_t(VK_RIGHT),uint8_t(VK_RETURN),uint8_t(VK_BACK),uint8_t(0x72),uint8_t(0x79)})
    keyboard=keyboard||recomp::g_key_down[vk].load(std::memory_order_relaxed)!=0;
  const auto intent=MouseStep(page,items,cur,keyboard);
  using llmp_native::TrainerHitKind;
  if(!keyboard&&intent.sample.ready){
    if(intent.hover.kind==TrainerHitKind::Row&&intent.hover.index<size_t(n))cur=int(intent.hover.index);
    if(intent.hit.kind!=TrainerHitKind::None&&MouseIntentStillOwned(intent)){
      switch(intent.hit.kind){
        case TrainerHitKind::Row:
          if(intent.hit.index<size_t(n)){cur=int(intent.hit.index);enter=true;}
          break;
        case TrainerHitKind::Back: back=true;break;
        case TrainerHitKind::Close: OpenMenu(false);return;
        case TrainerHitKind::Up: cur=int(mouse_present.layout.first?mouse_present.layout.first-1:0);break;
        case TrainerHitKind::Down: cur=int(std::min(size_t(n-1),mouse_present.layout.first+mouse_present.layout.shown()));break;
        default:break;
      }
    }
  }
  if (!toggle && up)''')
    s=once(s,'void SuspendTrainerUI() {\n  TrainerBlockInput();','void SuspendTrainerUI() {\n  MouseCancel(true);\n  TrainerBlockInput();')
    s=once(s,'void RunTrainer(Ctx& c) {\n','void RunTrainer(Ctx& c) {\n  if(!recomp::OnMainThread())mouse_off_thread=true;\n')
    s=once(s,'  if (!On()) return;\n  if(g_ran_frame!=g_main_frame)SuspendTrainerUI();\n  if (++g_main_frame == 1) WarnF("gtaiv: trainer: on (F4 for the menu)\\n");','''  const bool on_main=recomp::OnMainThread();
  if(!on_main){mouse_main_frame=0;mouse_off_thread=true;}
  else if(mouse_off_thread.exchange(false))MouseCancel(true);
  if (!On()) {MouseCancel(true);mouse_main_frame=0;return;}
  if(g_ran_frame!=g_main_frame)SuspendTrainerUI();
  if (++g_main_frame == 1) WarnF("gtaiv: trainer: on (F4 for the menu)\\n");
  mouse_main_frame=on_main?g_main_frame:0;''')
    return s

if __name__=="__main__":
    if len(sys.argv)!=3:raise SystemExit("usage: patch_caller.py <exact generated d57 trainer.cpp> <NEW experimental trainer.cpp>")
    source=Path(sys.argv[1]);output=Path(sys.argv[2])
    if output.exists() or output.is_symlink():raise SystemExit("refuse replacing any existing source")
    output.write_text(transform(source.read_text()))
    print("Generated separate experimental trainer TU; no production target modified")
