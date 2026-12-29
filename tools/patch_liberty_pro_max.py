#!/usr/bin/env python3
"""Opt-in native port. Apply to separate clean GPL-3.0 source checkout only."""
from pathlib import Path
import subprocess,sys,re

TOOLS_DIR=Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0,str(TOOLS_DIR))
from verify_upstream import verify
from upstream_world_vendor import install as install_upstream_world, verify_vendor
from patch_mac_draw_guard import transform as transform_mac_draw_guard
from patch_trainer_permissions import transform as transform_trainer_permissions
ROOT=TOOLS_DIR.parent
ADAPTER=ROOT/'game-adapters/liberty-pro-max'
def once(s,a,b):
    if s.count(a)!=1: raise ValueError(f'Unsupported trainer source: expected one {a!r}')
    return s.replace(a,b,1)
def transform(s):
    for anchor in ['namespace recomp::gen {','uint32_t N(uint32_t hash, std::initializer_list<uint32_t> args)', 'uint32_t Out(int i)', 'void RunTrainer(Ctx& c)', 'void GtaivTrainerFrame(Ctx&)', 'if (!B(IS_PAUSE_MENU_ACTIVE, {})) Frame();']:
        if anchor not in s: raise ValueError('Missing hook/ABI: '+anchor)
    s=once(s,'#include "script_natives.h"','#include "script_natives.h"\n#include "llmp_native_net.h"\n#include "llmp_host_world.h"\n#include "llmp_host_car.h"\n#include <functional>\n#include "llmp_menu.h"\n#include "llmp_trainer_ui.h"\n#include "llmp_zombie.h"\n#include "llmp_online_menu.h"\n#include "llmp_minigames.h"')
    s=once(s,'return on;','return on || llmp_native::enabled();')
    s=once(s,'#include "script_natives.h"','#include "script_natives.h"\n#if defined(LLMP_PRIVATE_MAC_BIRTH_READINESS) && LLMP_PRIVATE_MAC_BIRTH_READINESS == 1\n#include "llmp_mac_birth_readiness_config.h"\n#endif')
    s=once(s,'bool On() {','''bool On() {
#if defined(LLMP_PRIVATE_MAC_BIRTH_READINESS) && LLMP_PRIVATE_MAC_BIRTH_READINESS == 1
  if(llmp_mac_birth_readiness::requested())return false; // disable normal trainer hooks in QA only
#endif''')

    # Pinned 1.0.8.0 high_fps_fixes.cpp documents scrThread name at +0x70 (24 bytes).
    # Observe the current WAIT thread, never mutate its state or inspect scripts.
    s=once(s,'  f_00625750_lifted(c);\n','''  f_00625750_lifted(c);
  if (llmp_native::enabled()) {
    const uint32_t thread=Rd32(kCurrentThread);
    if (thread) {
      const char* name=reinterpret_cast<const char*>(GPtr(thread+0x70));
      llmp_native::mission_observation().observe(std::string_view(name,strnlen(name,24)),llmp_native::Clock::now());
    }
  }
''')
    s=once(s,'void f_00625750_lifted(Ctx& c);','void f_00B57FC0_lifted(Ctx& c);\nvoid f_00625750_lifted(Ctx& c);')
    # Mission result handlers are verified in the pinned 1.0.8.0 registration.
    # Preserve the original native exactly; read only the calling script name.
    for address,status in [('00B1ACE0',1),('00B1ADC0',2),('00B1ADE0',3)]:
        decl='void f_00625750_lifted(Ctx& c);'
        s=once(s,decl,f'void f_{address}_lifted(Ctx& c);\n'+decl)
        hook=f'''void f_{address}(Ctx& c) {{
  std::string script;
  if(llmp_native::enabled()&&llmp_native::mission_results_enabled()&&!g_c){{
    const uint32_t thread=Rd32(kCurrentThread);
    if(thread) {{
      const char* name=reinterpret_cast<const char*>(GPtr(thread+0x70));
      script.assign(name,strnlen(name,24));
    }}
  }}
  f_{address}_lifted(c);
  if(!script.empty()){{const auto now=llmp_native::Clock::now();llmp_native::mission_result_observation().observe(script,{status},now,llmp_native::mission_observation().candidate(true,now));}}
}}
'''
        s=once(s,'void f_00625750(Ctx& c) {',hook+'void f_00625750(Ctx& c) {')
    # Script-issued entity blips identify actual objective actors. Read the
    # native's output pointer only after the exact original handler returns.
    for address,kind,radar_hash in [('00B59CC0',1,'0x19A64C5Du'),('00B59CA0',2,'0x6D21564Du')]:
        decl='void f_00625750_lifted(Ctx& c);'
        s=once(s,decl,f'void f_{address}_lifted(Ctx& c);\n'+decl)
        hook=f'''void f_{address}(Ctx& c) {{
  const auto radar_probe=LLMPRadarHookBegin(c,{radar_hash});
  uint32_t entity=0,out=0,caller_thread=0;std::string script;
  if(llmp_native::enabled()&&llmp_native::mission_actors_enabled()&&!g_c){{
    const uint32_t thread=Rd32(kCurrentThread),ctx=Rd32(c.esp+4);
    if(thread&&ctx&&Rd32(ctx+4)>=2){{
      const uint32_t args=Rd32(ctx+8);
      if(args){{entity=Rd32(args);out=Rd32(args+4);caller_thread=Rd32(thread+4);
        const char* name=reinterpret_cast<const char*>(GPtr(thread+0x70));script.assign(name,strnlen(name,24));}}
    }}
  }}
  f_{address}_lifted(c);
  LLMPRadarHookEnd(radar_probe);
  if(entity&&out&&!script.empty())llmp_native::mission_actor_observation().observe(script,{kind},entity,Rd32(out),llmp_native::Clock::now(),llmp_native::mission_observation().launch_witness(),caller_thread);
}}
'''
        s=once(s,'void f_00625750(Ctx& c) {',hook+'void f_00625750(Ctx& c) {')
    # Pinned 1.0.8.0 coordinate blip handler (ADD_BLIP_FOR_COORD and its
    # same-handler alias, both [x,y,z,out]); input coordinates are a local readback witness only.
    s=once(s,'void f_00625750_lifted(Ctx& c);','void f_00B59D20_lifted(Ctx& c);\nvoid f_00625750_lifted(Ctx& c);')
    s=once(s,'void f_00625750(Ctx& c) {','''void f_00B59D20(Ctx& c) {
  const auto radar_probe=LLMPRadarHookBegin(c,0x3E7D3074u); // same-handler coordinate alias, same out ABI
  uint32_t out=0,caller_thread=0;llmp_native::Pose expected{};std::string script;
  if(llmp_native::enabled()&&llmp_native::mission_coordinates_enabled()&&!g_c){
    const uint32_t thread=Rd32(kCurrentThread),ctx=Rd32(c.esp+4);
    if(thread&&ctx&&Rd32(ctx+4)>=4){const uint32_t args=Rd32(ctx+8);if(args){out=Rd32(args+12);caller_thread=Rd32(thread+4);expected={llmp_native::unbits(Rd32(args)),llmp_native::unbits(Rd32(args+4)),llmp_native::unbits(Rd32(args+8)),0};
      const char* name=reinterpret_cast<const char*>(GPtr(thread+0x70));script.assign(name,strnlen(name,24));}}
  }
  f_00B59D20_lifted(c);
  LLMPRadarHookEnd(radar_probe);
  if(out&&!script.empty())llmp_native::mission_coordinate_observation().observe(script,Rd32(out),expected,llmp_native::Clock::now(),llmp_native::mission_observation().launch_witness(),caller_thread);
}
void f_00625750(Ctx& c) {''')
    s=once(s,'void f_00625750_lifted(Ctx& c);','void f_00B58850_lifted(Ctx& c);\nvoid f_00625750_lifted(Ctx& c);')
    s=once(s,'void f_00625750(Ctx& c) {','''void f_00B58850(Ctx& c) {
  const auto radar_probe=LLMPRadarHookBegin(c,0x7BBF3625u);
  uint32_t blip=0;
  if(llmp_native::enabled()&&(llmp_native::mission_actors_enabled()||llmp_native::route_hints_enabled())&&!g_c){
    const uint32_t ctx=Rd32(c.esp+4);
    if(ctx&&Rd32(ctx+4)>=1){const uint32_t args=Rd32(ctx+8);if(args)blip=Rd32(args);}
  }
  f_00B58850_lifted(c);
  LLMPRadarHookEnd(radar_probe);
  if(blip){llmp_native::mission_actor_observation().forget(blip);llmp_native::mission_route_observation().forget(blip);llmp_native::mission_coordinate_observation().forget(blip);}
}
void f_00625750(Ctx& c) {''')
    # Pinned 1.0.8.0 registration 00B08EC0 for DRAW_CHECKPOINT, seven scalar args.
    s=once(s,'void f_00625750_lifted(Ctx& c);','void f_00B08EC0_lifted(Ctx& c);\nvoid f_00625750_lifted(Ctx& c);')
    s=once(s,'void f_00625750(Ctx& c) {','''void f_00B08EC0(Ctx& c) {
  std::array<uint32_t,7> value{};std::string script;bool observed=false;
  if(llmp_native::enabled()&&llmp_native::mission_checkpoints_enabled()&&!g_c){
    const uint32_t thread=Rd32(kCurrentThread),ctx=Rd32(c.esp+4);
    if(thread&&ctx&&Rd32(ctx+4)>=7){const uint32_t args=Rd32(ctx+8);if(args){
      for(size_t i=0;i<value.size();++i)value[i]=Rd32(args+uint32_t(i)*4);
      const char* name=reinterpret_cast<const char*>(GPtr(thread+0x70));script.assign(name,strnlen(name,24));observed=true;}}
  }
  f_00B08EC0_lifted(c);
  if(observed)llmp_native::mission_checkpoint_observation().observe(script,{llmp_native::unbits(value[0]),llmp_native::unbits(value[1]),llmp_native::unbits(value[2]),0},llmp_native::unbits(value[3]),value[4],value[5],value[6],llmp_native::Clock::now());
}
void f_00625750(Ctx& c) {''')
    # Pinned 1.0.8.0 camera registrations: native contexts expose scalar
    # arguments only. Never invoke game functions from these observation hooks.
    for address,argc,call in [
        ("00B5D730",2,"active(script,arg0,arg1!=0)"),
        ("00B5DF80",2,"scripted(script,arg0!=0)"),
        ("00B5E240",1,"destroyed(arg0)")]:
        decl='void f_00625750_lifted(Ctx& c);'
        s=once(s,decl,f'void f_{address}_lifted(Ctx& c);\n'+decl)
        hook=f'''void f_{address}(Ctx& c) {{
  uint32_t arg0=0,arg1=0;bool observed=false;std::string script;
  if(llmp_native::enabled()&&llmp_native::scene_camera_enabled()&&!g_c){{
    const uint32_t thread=Rd32(kCurrentThread),ctx=Rd32(c.esp+4);
    if(thread&&ctx&&Rd32(ctx+4)>={argc}){{
      const uint32_t args=Rd32(ctx+8);if(args){{
        arg0=Rd32(args);if({argc}>1)arg1=Rd32(args+4);
        const char* name=reinterpret_cast<const char*>(GPtr(thread+0x70));script.assign(name,strnlen(name,24));observed=true;
      }}
    }}
  }}
  f_{address}_lifted(c);
  if(observed)llmp_native::scene_camera_observation().{call};
}}
'''
        s=once(s,'void f_00625750(Ctx& c) {',hook+'void f_00625750(Ctx& c) {')
    # Actual registered autosave request and query natives: no forced save,
    # no modified result, only local redacted diagnostic state.
    for address,op in [('00B4FCA0','request'),('00B51040','progress'),('00B51430','result')]:
        decl='void f_00625750_lifted(Ctx& c);'
        s=once(s,decl,f'void f_{address}_lifted(Ctx& c);\n'+decl)
        hook=f'''void f_{address}(Ctx& c) {{
  uint32_t result=0;std::string script;bool observed=false;
  if(llmp_native::enabled()&&llmp_native::save_event_audit_enabled()&&!g_c){{
    const uint32_t thread=Rd32(kCurrentThread),ctx=Rd32(c.esp+4);
    if(thread&&ctx){{
      const char* name=reinterpret_cast<const char*>(GPtr(thread+0x70));script.assign(name,strnlen(name,24));
      result=Rd32(ctx);observed=true;
    }}
  }}
  f_{address}_lifted(c);
  if(observed){{
    const auto now=llmp_native::Clock::now();
    const auto event={'llmp_native::save_event_observation().request(script,now)' if op=='request' else 'result?llmp_native::save_event_observation().'+op+'(script,Rd32(result)!=0,now):llmp_native::SaveAuditEvent{}'};
    if(event.stage!=llmp_native::SaveAuditStage::None)WarnF("LLMP save-audit event: role=%s stage=%s\\n",llmp_native::save_audit_role(event.role),llmp_native::save_audit_stage(event.stage));
  }}
}}
'''
        s=once(s,'void f_00625750(Ctx& c) {',hook+'void f_00625750(Ctx& c) {')
    # Actual script start wrappers preserve the engine's original launch
    # and its failure/yield semantics. Never skip or manufacture a thread.
    for address,argc in [('00625880',2),('00625900',4)]:
        decl='void f_00625750_lifted(Ctx& c);'
        s=once(s,decl,f'void f_{address}_lifted(Ctx& c);\n'+decl)
        hook=f'''void f_{address}(Ctx& c) {{
  uint32_t result=0,before=0;std::string target,caller;
  if(llmp_native::enabled()&&llmp_native::host_story_guard_enabled()&&!g_c){{
    const uint32_t thread=Rd32(kCurrentThread),ctx=Rd32(c.esp+4);
    if(thread&&ctx&&Rd32(ctx+4)>={argc}){{
      const char* name=reinterpret_cast<const char*>(GPtr(thread+0x70));caller.assign(name,strnlen(name,24));
      if(llmp_native::script_name_equal(caller,"main")){{
        const uint32_t args=Rd32(ctx+8);result=Rd32(ctx);
        if(args&&result&&Rd32(args)){{
          const char* requested=reinterpret_cast<const char*>(GPtr(Rd32(args)));
          target.assign(requested,strnlen(requested,24));before=Rd32(result);
        }}
      }}
    }}
  }}
  f_{address}_lifted(c);
  if(result&&!target.empty()){{const uint32_t thread=Rd32(result);
    if(thread&&thread!=before)llmp_native::observe_main_mission_launch(caller,target,thread,llmp_native::Clock::now());}}
}}
'''
        s=once(s,'void f_00625750(Ctx& c) {',hook+'void f_00625750(Ctx& c) {')
    # CAN_PLAYER_START_MISSION is the actual game eligibility check. The
    # audited 1.0.8.0 wrapper stores its boolean into ctx->result (32 bits).
    s=once(s,'void f_00625750_lifted(Ctx& c);','void f_00B37220_lifted(Ctx& c);\nvoid f_00625750_lifted(Ctx& c);')
    s=once(s,'void f_00625750(Ctx& c) {','''void f_00B37220(Ctx& c) {
  uint32_t result=0;
  if(llmp_native::enabled()&&llmp_native::host_story_guard_enabled()&&!g_c){
    const uint32_t thread=Rd32(kCurrentThread),ctx=Rd32(c.esp+4);
    if(thread&&ctx&&Rd32(ctx+4)>=1){
      const char* name=reinterpret_cast<const char*>(GPtr(thread+0x70));
      if(llmp_native::guest_mission_gate().block(std::string_view(name,strnlen(name,24))))result=Rd32(ctx);
    }
  }
  f_00B37220_lifted(c);
  if(result)Wr32(result,0);
}
void f_00625750(Ctx& c) {''')
    s=once(s,'void f_00625750(Ctx& c) {','''void f_00B57FC0(Ctx& c) {
  // 1.0.8.0 SET_ROUTE handler: context+8 points to [blip, enabled].
  uint32_t handle=0,caller_thread=0;bool enabled=false;std::string script;
  if(llmp_native::enabled()&&llmp_native::route_hints_enabled()&&!g_c){
    const uint32_t thread=Rd32(kCurrentThread),ctx=Rd32(c.esp+4);
    if(thread&&ctx&&Rd32(ctx+4)>=2){
      const uint32_t args=Rd32(ctx+8);
      if(args){handle=Rd32(args);enabled=Rd32(args+4)!=0;caller_thread=Rd32(thread+4);
        const char* name=reinterpret_cast<const char*>(GPtr(thread+0x70));script.assign(name,strnlen(name,24));}
    }
  }
  f_00B57FC0_lifted(c);
  if(handle)llmp_native::mission_route_observation().observe(script,handle,enabled,llmp_native::Clock::now(),llmp_native::mission_observation().launch_witness(),caller_thread);
}
void f_00625750(Ctx& c) {''')
    s=once(s,'void Frame() {','#include "llmp_native_frame.inc"\n\nvoid Frame() {')
    # Read trainer and quick-key edges even when the multiplayer menu owns input.
    s=once(s,'void MenuFrame() {\n  if (Pressed(VK_F4)) OpenMenu(!g.menu);','void MenuFrame(bool toggle, bool allow) {\n  if (allow && toggle) OpenMenu(!g.menu);')
    s=once(s,'  if (!g.menu) return;\n\n  const int page','  if (!allow || !g.menu) return;\n\n  const int page')
    s=once(s,'  if (up) cur = (cur + n - 1) % n;','  if (!toggle && up) cur = (cur + n - 1) % n;')
    s=once(s,'  if (down) cur = (cur + 1) % n;','  if (!toggle && down) cur = (cur + 1) % n;')
    s=once(s,'  if (enter) {\n    if (it.page','  if (!toggle && enter) {\n    if (it.page')
    s=once(s,'  } else if ((left || right) && it.act) {','  } else if (!toggle && (left || right) && it.act) {')
    s=once(s,'  } else if (back) {\n    if (g.pages.size()','  } else if (!toggle && back) {\n    if (g.pages.size()')
    s=once(s,'void QuickKeys() {\n  if (Pressed(VK_F5)) {','void QuickKeys(bool allow) {\n  const bool f5=Pressed(VK_F5),f6=Pressed(VK_F6),f7=Pressed(VK_F7),f8=Pressed(VK_F8),f9=Pressed(VK_F9);\n  if (!allow) return;\n  if (f5) {')
    for key in ['F6','F7','F8','F9']:
        s=once(s,'if (Pressed(VK_'+key+'))','if ('+key.lower()+')')
    s=once(s,'if (!g.ped) return;\n  MenuFrame();\n  if (!g.menu) QuickKeys();','if (!g.ped) { LLMPEnvironmentSuspend(); llmp_native::suspend_minigames(); return; }\n  const bool trainer_toggle=Pressed(VK_F4);\n  bool multiplayer_open=false;\n  if (llmp_native::enabled()) { LLMPNativeFrame(trainer_toggle,phone_network); multiplayer_open=llmp_native::multiplayer_menu_open; } else { llmp_native::trainer_network_active=false; LLMPMiniGamesOfflineFrame(trainer_toggle); }\n  multiplayer_open=multiplayer_open||llmp_native::minigame_menu_open||llmp_native::minigame_input_owned;\n  MenuFrame(trainer_toggle,!multiplayer_open);\n  QuickKeys(!g.menu&&!multiplayer_open&&!trainer_toggle);\n  if (multiplayer_open) return;')
    s=once(s,'if (!CallGuest(c, kFindPlayerPed, {})) return;','if (!CallGuest(c, kFindPlayerPed, {})) { LLMPEnvironmentSuspend(); llmp_native::suspend_minigames(); return; }')
    s=once(s,'if (CallGuest(c, natives::kCutsceneRunning, {}) & 0xFF) return;','if (CallGuest(c, natives::kCutsceneRunning, {}) & 0xFF) { LLMPEnvironmentSuspend(); LLMPCutsceneKeepAlive(c); llmp_native::suspend_minigames(); return; }')
    s=once(s,'if (!Strings()) return;','if (!Strings()) { LLMPEnvironmentSuspend(); return; }')
    s=once(s,'if (!B(IS_PAUSE_MENU_ACTIVE, {})) Frame();','if (!B(IS_PAUSE_MENU_ACTIVE, {})) Frame(); else LLMPEnvironmentSuspend();')
    s=once(s,'PutString(at, s, kLineSize);','PutString(at, llmp_native::ui_text(s), kLineSize);')
    # Mac action notices use the same LibertyLink translator as menu/HUD text.
    # Keep English diagnostic logging unchanged; only the displayed toast differs.
    s=once(s,'const uint32_t msg = PutString(g_strings + 16, text, kMessageSize);','const uint32_t msg = PutString(g_strings + 16, llmp_native::ui_text(text), kMessageSize);')
    # Avatar choice is cosmetic on other peers; never replace the actual story ped.
    s=once(s,'kVehicleGroup0 = 100','kAvatar, kVehicleGroup0 = 100')
    s=once(s,'case kMain: return "TRAINER";','case kMain: return "TRAINER";\n    case kAvatar: return "Avatar";')
    s=once(s,'Sub("Player", kPlayer), Sub("Wanted level", kWanted),','Sub("Player", kPlayer), Sub("Avatar", kAvatar), Sub("Wanted level", kWanted),')
    s=once(s,'    case kPlayer:\n      v.push_back','''    case kAvatar:
      for(size_t i=0;i<std::size(llmp_native::avatar_choices);++i){
        v.push_back({llmp_native::avatar_choices[i].label,llmp_native::avatar_preference.selected==i?"Selected":"", [i](int dir){if(!dir&&llmp_native::avatar_preference.choose(i))Say("Avatar selected for peers");}});
      }
      break;
    case kPlayer:
      v.push_back''')
    s=once(s,'    case kVehicleOptions:\n      v.push_back','''    case kVehicleOptions:
      v.push_back(Action("Stop vehicle", [] {
        if(llmp_native::trainer_network_active||!natives::Find(*g_c,0x2BC64736u)||B(0x2BC64736u,{})){Say("Offline free roam only");return;}
        if(const uint32_t car=CurrentCar())N(SET_CAR_FORWARD_SPEED,{car,Bits(0.f)});
      }));
      v.push_back''')
    s=once(s,'    case kWeapons:\n      v.push_back','''    case kWeapons:
      v.push_back(Action("Equip unarmed", [] {
        if(llmp_native::trainer_network_active||!natives::Find(*g_c,0x2BC64736u)||B(0x2BC64736u,{})){Say("Offline free roam only");return;}
        if(natives::Find(*g_c,0x6CF44DD6u))N(0x6CF44DD6u,{g.ped,0,1});
      }));
      v.push_back''')
    s=once(s,'    case kWorld: {\n      Wr32','''    case kWorld: {
      auto safe=[](){if(llmp_native::trainer_network_active||!natives::Find(*g_c,0x2BC64736u)||B(0x2BC64736u,{})){Say("Offline free roam only");return false;}return true;};
      v.push_back(Action("Set noon", [safe]{if(safe())N(SET_TIME_OF_DAY,{12,0});}));
      v.push_back(Action("Set midnight", [safe]{if(safe())N(SET_TIME_OF_DAY,{0,0});}));
      v.push_back(Action("Set normal time", [safe]{if(safe()){g.slow_mo=false;N(SET_TIME_SCALE,{Bits(1.f)});}}));
      Wr32''')
    s=once(s,'constexpr float kX = 0.04f, kY = 0.12f, kW = 0.30f, kRowH = 0.034f;\nconstexpr int kVisible = 14;','''float trainer_open_amount=0.f;
static llmp_native::Clock::time_point trainer_last_draw{};
static std::unordered_map<int,size_t> trainer_first;''')
    a=s.index('void DrawMenu(int page,')
    b=s.index('\nvoid OpenMenu(bool open)',a)
    s=s[:a]+'''void DrawMenu(int page, const std::vector<Item>& items, int cur) {
  using namespace llmp_native;
  g_bank^=1;g_line=0;
  const size_t selected=items.empty()?0:size_t(std::clamp(cur,0,int(items.size())-1));
  const auto layout=TrainerUiLayout::make(items.size(),selected,trainer_first[page],trainer_open_amount);
  if(g.menu)trainer_first[page]=layout.first;
  std::vector<TrainerUiRow> rows;
  const auto mode=llmp_native::trainer_network_active?"Avatar changes are visual for peers":"LOCAL CHEATS / F4";
  for(const auto& it:items) {
    const bool locked=false;
    const auto detail=it.value.empty()?(it.page>=0?(czech_ui()?"Otevrit kategorii":"Open category"):(czech_ui()?"Vybrat akci":"Select action")):it.value;
    rows.push_back({it.label,detail,locked});
  }
  // Pinned Mac runtime still delivers mouse buttons to gameplay. Keep the
  // visual shared with Windows, but never arm the pointer input provider.
  const auto notice=czech_ui()?"Mac: klavesnice; mys neni bezpecne oddelena":"Mac: keyboard only; mouse capture unavailable";
  TrainerUi::draw(Rect,Text,layout,PageTitle(page),mode,notice,rows,selected,g.menu,false);
}
''' + s[b:]
    s=once(s,'  if (!allow || !g.menu) return;','''  auto tick=llmp_native::Clock::now();
  float dt=.016f;if(trainer_last_draw!=llmp_native::Clock::time_point{})dt=std::clamp(std::chrono::duration<float>(tick-trainer_last_draw).count(),0.f,.10f);
  trainer_last_draw=tick;
  trainer_open_amount+=((allow&&g.menu?1.f:0.f)-trainer_open_amount)*(1.f-std::exp(-dt*14.f));
  if(!allow)return;
  if(!g.menu){if(trainer_open_amount>.004f)DrawMenu(0,{},0);else trainer_open_amount=0.f;return;}''')
    return transform_trainer_input_safety(transform_community_frame(transform_trainer_permissions(s)))
def transform_trainer_input_safety(s):
    # The pinned runtime emits mouse input through raw DirectInput, key state,
    # and window messages before the trainer sees it. Do not treat native
    # mouse coordinates or g_key_down mouse buttons as an exclusive UI input.
    s=once(s,'// --- Keys.\nbool Pressed(uint8_t vk) {','''// --- Keys.
static bool trainer_blocked_keys[256]={};
void TrainerBlockInput() {
  for(uint8_t vk:{uint8_t(VK_F4),uint8_t(VK_F5),uint8_t(VK_F6),uint8_t(VK_F7),
                 uint8_t(VK_F8),uint8_t(VK_F9),uint8_t(VK_UP),uint8_t(VK_DOWN),
                 uint8_t(VK_LEFT),uint8_t(VK_RIGHT),uint8_t(VK_RETURN),uint8_t(VK_BACK)})
    trainer_blocked_keys[vk]=true;
}
bool TrainerKeyBlocked(uint8_t vk,bool down) {
  const bool blocked=trainer_blocked_keys[vk];
  if(!down)trainer_blocked_keys[vk]=false;
  return blocked;
}
bool Pressed(uint8_t vk) {''')
    s=once(s,'  const bool hit = down && !was[vk];','  const bool hit = !TrainerKeyBlocked(vk,down) && down && !was[vk];')
    s=once(s,'  if (!down) {\n    held[vk] = 0;','  if (TrainerKeyBlocked(vk,down)||!down) {\n    held[vk] = 0;')
    s=once(s,'  g.menu = open;','''  TrainerBlockInput();
  g.menu=open;''')
    s=once(s,'    if (it.page >= 0) g.pages.push_back(it.page);','    if (it.page >= 0) {g.pages.push_back(it.page);OpenMenu(true);}')
    s=once(s,'    if (g.pages.size() > 1) g.pages.pop_back();','    if (g.pages.size() > 1) {g.pages.pop_back();OpenMenu(true);}')
    # Do not activate a different row in the same frame that changes selection.
    s=once(s,'  if (!toggle && enter) {','  if (!toggle && !up && !down && !back && !left && !right && enter) {')
    s=once(s,'  } else if (!toggle && (left || right) && it.act) {','  } else if (!toggle && !up && !down && !back && !enter && left!=right && it.act) {')
    s=once(s,'  if(!allow)return;\n  if(!g.menu){if(trainer_open_amount>.004f)','''  if(!allow){if(g.menu)OpenMenu(false);trainer_open_amount=0.f;return;}
  if(!g.menu){if(trainer_open_amount>.004f)''')
    s=once(s,'void Frame() {\n  if(llmp_community::requested()){LLMPCommunityFrame();return;}','''void SuspendTrainerUI() {
  TrainerBlockInput();
  g.menu=false;
  trainer_open_amount=0.f;
  trainer_last_draw={};
}
bool TrainerDrawReady() {
  for(uint32_t h:{DRAW_RECT,SET_TEXT_FONT,SET_TEXT_PROPORTIONAL,SET_TEXT_SCALE,
                 SET_TEXT_COLOUR,SET_TEXT_DROPSHADOW,DISPLAY_TEXT_WITH_LITERAL_STRING})
    if(!natives::Find(*g_c,h))return false;
  return true;
}
void Frame() {
  if(llmp_community::requested()){SuspendTrainerUI();LLMPCommunityFrame();return;}''')
    s=once(s,'if (!g.ped) { LLMPEnvironmentSuspend();','if (!g.ped) { SuspendTrainerUI(); LLMPEnvironmentSuspend();')
    s=once(s,'  const bool trainer_toggle=Pressed(VK_F4);','''  const bool trainer_draw_ready=TrainerDrawReady();
  if(!trainer_draw_ready)SuspendTrainerUI();
  const bool physical_trainer_toggle=Pressed(VK_F4);
  const auto phone_shortcut=llmp_native::minigames_menu().take_shortcut(trainer_draw_ready);
  const bool network_key_down=llmp_native::enabled()&&recomp::g_key_down[0x79].load(std::memory_order_relaxed)!=0;
  const bool trainer_toggle=(physical_trainer_toggle||(!network_key_down&&phone_shortcut==llmp_native::PhoneMenuShortcut::Trainer))&&trainer_draw_ready;
  const bool phone_network=phone_shortcut==llmp_native::PhoneMenuShortcut::Multiplayer&&!physical_trainer_toggle;''')
    s=once(s,'  MenuFrame(trainer_toggle,!multiplayer_open);','  MenuFrame(trainer_toggle,!multiplayer_open&&trainer_draw_ready);')
    s=once(s,'  QuickKeys(!g.menu&&!multiplayer_open&&!trainer_toggle);','  QuickKeys(!g.menu&&!multiplayer_open&&!trainer_toggle&&trainer_draw_ready);')
    for condition in ['if (!CallGuest(c, kFindPlayerPed, {})) {','if (CallGuest(c, natives::kCutsceneRunning, {}) & 0xFF) {','if (!Strings()) {']:
        s=once(s,condition,condition+' SuspendTrainerUI();')
    s=once(s,'if (!B(IS_PAUSE_MENU_ACTIVE, {})) Frame(); else {','if (!B(IS_PAUSE_MENU_ACTIVE, {})) Frame(); else { SuspendTrainerUI();')
    s=once(s,'  if (++g_main_frame == 1) WarnF','''  if(g_ran_frame!=g_main_frame)SuspendTrainerUI();
  if (++g_main_frame == 1) WarnF''')
    # Explicit offline QA branch before the original WAIT On()/RunTrainer,
    # leaving ordinary generated source identical when the QA macro is off.
    s=once(s,'void RunTrainer(Ctx& c) {','''#if defined(LLMP_PRIVATE_MAC_BIRTH_READINESS) && LLMP_PRIVATE_MAC_BIRTH_READINESS == 1
void LLMPMacBirthReadinessWait(Ctx& c) {
  // begin checked guest stack context, using the existing RunTrainer ABI;
  // no Strings(), no raw-thread diagnostic, no normal Frame or cleanup.
  if(!LLMPMacBirthProfileFlags()||!g_proc||g_c||c.esp<kSize+0x40+16)return;
  const auto read_thread=[]()->std::optional<uint32_t>{
    uint8_t b[4]{};if(!LLMPGuestRead(kCurrentThread,b,4))return std::nullopt;
    return uint32_t(b[0])|uint32_t(b[1])<<8|uint32_t(b[2])<<16|uint32_t(b[3])<<24;
  };
  const auto thread=read_thread();if(!thread||!*thread)return;
  const uint32_t eax=c.eax,ebx=c.ebx,ecx=c.ecx,edx=c.edx,esi=c.esi,edi=c.edi,ebp=c.ebp,esp=c.esp,prior_base=g_base;
  const uint32_t base=(esp-(kSize+0x40))&~0xFu;
  if(!base||base>0xffffffffu-kSize)return;
  for(uint64_t page=base&~0xfffull;page<uint64_t(base)+kSize;page+=0x1000)
    if(!g_proc->mem.IsCommitted(uint32_t(page))||(uint8_t(g_proc->mem.QueryProt(uint32_t(page)))&uint8_t(Prot::RW))!=uint8_t(Prot::RW))return;
  c.esp=base;g_c=&c;g_base=base;
  LLMPMacBirthReadinessFrame(read_thread,[&]()->std::optional<std::pair<uint32_t,uint32_t>>{
    if(read_thread()!=thread||!CallGuest(c,kFindPlayerPed,{})||(CallGuest(c,natives::kCutsceneRunning,{})&0xff))return std::nullopt;
    for(uint32_t h:{GET_PLAYER_ID,CONVERT_INT_TO_PLAYERINDEX,GET_PLAYER_CHAR})if(!natives::Find(c,h))return std::nullopt;
    const auto player=N(CONVERT_INT_TO_PLAYERINDEX,{N(GET_PLAYER_ID,{})});
    Wr32(Out(6),0xffffffffu);N(GET_PLAYER_CHAR,{player,Out(6)});const auto ped=OutVal(6);
    if(!ped||ped==0xffffffffu||read_thread()!=thread)return std::nullopt;
    return std::pair{player,ped};
  });
  g_c=nullptr;g_base=prior_base;
  c.eax=eax;c.ebx=ebx;c.ecx=ecx;c.edx=edx;c.esi=esi;c.edi=edi;c.ebp=ebp;c.esp=esp;
}
#endif
void RunTrainer(Ctx& c) {''')
    s=once(s,'  f_00625750_lifted(c);\n','''  f_00625750_lifted(c);
#if defined(LLMP_PRIVATE_MAC_BIRTH_READINESS) && LLMP_PRIVATE_MAC_BIRTH_READINESS == 1
  if(LLMPMacBirthReadinessFlag()) {
    if(g_ran_frame!=g_main_frame){g_ran_frame=g_main_frame;LLMPMacBirthReadinessWait(c);}
    return; // even mixed/invalid QA configuration cannot fall through
  }
#endif
''')
    return s
def transform_community_frame(source):
    source=once(source,'#include "llmp_native_net.h"','#include "llmp_native_net.h"\n#include "llmp_community_profile.h"\n#include "llmp_community_frame.h"\n#include "llmp_community_scene_effect.h"')
    source=once(source,'return on || llmp_native::enabled();','if(llmp_community::requested())return llmp_community::mailbox().admitted();\n  return on || llmp_native::enabled();')
    source=once(source,'void Frame() {','#include "llmp_community_frame.inc"\n\nvoid Frame() {\n  if(llmp_community::requested()){LLMPCommunityFrame();return;}')
    source=once(source,'if (!CallGuest(c, kFindPlayerPed, {})) {','if (!CallGuest(c, kFindPlayerPed, {})) { if(llmp_community::requested()){llmp_community::mailbox().suspend();return;}')
    source=once(source,'if (CallGuest(c, natives::kCutsceneRunning, {}) & 0xFF) {','if (CallGuest(c, natives::kCutsceneRunning, {}) & 0xFF) { if(llmp_community::requested()){llmp_community::mailbox().suspend();return;}')
    source=once(source,'if (!Strings()) {','if (!Strings()) { if(llmp_community::requested()){llmp_community::mailbox().suspend();return;}')
    source=once(source,'else LLMPEnvironmentSuspend();','else { if(llmp_community::requested())llmp_community::mailbox().suspend();else { LLMPEnvironmentSuspend();LLMPSessionKeepAlive(); } }')
    source=once(source,"if (On() && g.menu) Wr32(Rd32(ctx), 0);","if (!llmp_community::requested() && On() && g.menu) Wr32(Rd32(ctx), 0);")
    return source

def transform_community_startup(source):
    source=once(source,'#include "game_args.h"','#include "game_args.h"\n#include "llmp_community_profile.h"')
    source=once(source,'#include "llmp_community_profile.h"','#include "llmp_community_profile.h"\n#if defined(LLMP_PRIVATE_MAC_BIRTH_READINESS) && LLMP_PRIVATE_MAC_BIRTH_READINESS == 1\n#include "llmp_mac_birth_readiness_config.h"\n#endif')
    return once(source,'int main(int argc, char** argv) {','int main(int argc, char** argv) {\n#if defined(LLMP_PRIVATE_MAC_BIRTH_READINESS) && LLMP_PRIVATE_MAC_BIRTH_READINESS == 1\n  if(llmp_mac_birth_readiness::requested()&&!llmp_mac_birth_readiness::valid_process_flags()){std::fprintf(stderr,"LibertyLink: private offline QA configuration refused.\\n");return 2;}\n#endif\n  // A Community profile request never falls through to the normal story/LAN start.\n  switch(llmp_community::startup(argc,argv)) {\n    case llmp_community::Startup::ProbePassed:\n      std::fprintf(stderr,"LibertyLink: empty private Community profile probe passed; game not started.\\n");\n      return 0;\n    case llmp_community::Startup::Refused:\n      std::fprintf(stderr,"LibertyLink: Community profile refused; game not started.\\n");\n      return 2;\n    case llmp_community::Startup::Normal: break;\n  }')
def patch(repo,commit):
    if not re.fullmatch('[a-f0-9]{40}',commit):raise ValueError('Supply exact 40-character audited upstream commit')
    entry=verify(repo, 'macos')
    verify_vendor()
    if commit!=entry['commit']:raise ValueError('Commit must match the reviewed lock')
    if 'GNU GENERAL PUBLIC LICENSE' not in (repo/'LICENSE').read_text():raise ValueError('Expected upstream GPL license')
    path=repo/'src/trainer.cpp'; source=transform(path.read_text());cm=(repo/'CMakeLists.txt').read_text()
    main=repo/'src/main.cpp'; main_source=transform_community_startup(main.read_text())
    crt=repo/'src/crt_math.cpp'; crt_source=transform_mac_draw_guard(crt.read_bytes())
    if (repo/'src/llmp_draw_guard.h').exists() or 'src/crt_math.cpp' not in cm:
        raise ValueError('Unsupported Mac CRT draw-copy adapter layout')
    if 'src/trainer.cpp' not in cm:raise ValueError('Trainer not linked by this upstream build')
    for name in ['llmp_native_net.h','llmp_entity_pool.h','llmp_traffic_passengers.h','llmp_host_world.h','llmp_host_car.h','llmp_chat.h','llmp_social.h','llmp_menu.h','llmp_zombie.h','llmp_online_menu.h','llmp_minigames.h','llmp_trainer_ui.h','llmp_trainer_policy.h','llmp_native_frame.inc','llmp_community_profile.h','llmp_community_frame.h','llmp_community_frame.inc','llmp_community_mailbox_pump.h','llmp_community_scene_effect.h','llmp_mac_birth_readiness_config.h']:
        if (repo/'src'/name).exists():raise ValueError('Adapter already exists')
    for name in ['llmp_native_net.h','llmp_entity_pool.h','llmp_traffic_passengers.h','llmp_host_world.h','llmp_host_car.h','llmp_chat.h','llmp_social.h','llmp_menu.h','llmp_zombie.h','llmp_online_menu.h','llmp_minigames.h','llmp_trainer_ui.h','llmp_trainer_policy.h','llmp_native_frame.inc','llmp_community_profile.h','llmp_community_frame.h','llmp_community_frame.inc','llmp_community_mailbox_pump.h','llmp_community_scene_effect.h','llmp_mac_birth_readiness_config.h']:
        (repo/'src'/name).write_text((ADAPTER/name).read_text())
    manifest=repo/'manifest/gtaiv.manifest'
    data=manifest.read_text()
    if re.search(r'^replace\s+0*B57FC0\b',data,re.M|re.I):raise ValueError('SET_ROUTE already replaced')
    data=once(data,'replace 00625750 Native_Wait','replace 00B57FC0 Native_SetRouteObservation\nreplace 00625750 Native_Wait')
    for address, label in [('B1ACE0','Pass'),('B1ADC0','Fail'),('B1ADE0','Cancel')]:
        if re.search(r'^replace\s+0*'+address+r'\b',data,re.M|re.I):raise ValueError('Mission result native already replaced')
        data=once(data,'replace 00625750 Native_Wait',f'replace 00{address} Native_MissionResult{label}\nreplace 00625750 Native_Wait')
    for address,label in [('B59CC0','Ped'),('B59CA0','Car'),('B58850','Remove'),('B59D20','Coordinate')]:
        if re.search(r'^replace\s+0*'+address+r'\b',data,re.M|re.I):raise ValueError('Mission actor native already replaced')
        data=once(data,'replace 00625750 Native_Wait',f'replace 00{address} Native_MissionActor{label}\nreplace 00625750 Native_Wait')
    if re.search(r'^replace\s+0*B37220\b',data,re.M|re.I):raise ValueError('Mission start gate already replaced')
    data=once(data,'replace 00625750 Native_Wait','replace 00B37220 Native_GuestMissionGate\nreplace 00625750 Native_Wait')
    if re.search(r'^replace\s+0*B08EC0\b',data,re.M|re.I):raise ValueError('Mission checkpoint draw native already replaced')
    data=once(data,'replace 00625750 Native_Wait','replace 00B08EC0 Native_MissionCheckpointDraw\nreplace 00625750 Native_Wait')
    for address,label in [('B5D730','Active'),('B5DF80','Scripted'),('B5E240','Destroy')]:
        if re.search(r'^replace\s+0*'+address+r'\b',data,re.M|re.I):raise ValueError('Scene camera native already replaced')
        data=once(data,'replace 00625750 Native_Wait',f'replace 00{address} Native_SceneCam{label}\nreplace 00625750 Native_Wait')
    for address,label in [('625880','NoArgs'),('625900','WithArgs')]:
        if re.search(r'^replace\s+0*'+address+r'\b',data,re.M|re.I):raise ValueError('Script launch native already replaced')
        data=once(data,'replace 00625750 Native_Wait',f'replace 00{address} Native_MissionLaunch{label}\nreplace 00625750 Native_Wait')
    for address,label in [('B4FCA0','Request'),('B51040','Busy'),('B51430','Result')]:
        if re.search(r'^replace\s+0*'+address+r'\b',data,re.M|re.I):raise ValueError('Save audit native already replaced')
        data=once(data,'replace 00625750 Native_Wait',f'replace 00{address} Native_SaveAudit{label}\nreplace 00625750 Native_Wait')
    manifest.write_text(data)
    (repo/'src/llmp_draw_guard.h').write_text((ADAPTER/'llmp_draw_guard.h').read_text())
    crt.write_text(crt_source)
    path.write_text(source); main.write_text(main_source)
    install_upstream_world(repo,'macos')
    print('Applied native adapter to',commit,'; not gameplay verified')
if __name__=='__main__':
    if len(sys.argv)!=3:sys.exit('Usage: patch_liberty_pro_max.py <clean source checkout> <full commit SHA>')
    try:patch(Path(sys.argv[1]).resolve(),sys.argv[2])
    except (OSError,ValueError,subprocess.CalledProcessError) as e:sys.exit(str(e))
