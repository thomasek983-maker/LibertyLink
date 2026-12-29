#!/usr/bin/env python3
"""Apply LLMP to a clean checkout of the pinned, MIT-licensed DanOSG/iv-coop revision. Abort on source drift."""
from pathlib import Path
import sys, re, subprocess

# Embeddable Python on Windows may omit the script directory from sys.path.
TOOLS_DIR=Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0,str(TOOLS_DIR))
from verify_upstream import verify
from upstream_world_vendor import install as install_upstream_world, verify_vendor
ROOT=TOOLS_DIR.parent
def once(text, old, new):
    if text.count(old)!=1: raise ValueError(f'Expected exactly one occurrence of {old!r}')
    return text.replace(old,new,1)
def region(text,start,end,replacement):
    if text.count(start)!=1: raise ValueError('Missing or ambiguous start '+start)
    a=text.index(start); b=text.index(end,a+len(start))
    return text[:a]+replacement+'\n'+text[b:]
def transform(r,m,p,h):
    r=once(r,'#include "sync/remote_players.h"','#include "sync/remote_players.h"\n#include "llmp_discovery_wire.h"')
    r=once(r,'#include <ws2tcpip.h>','#include <ws2tcpip.h>\n#include <fstream>\n#include "llmp_native_net.h"\n#include "llmp_host_world.h"\n#include "llmp_qa_flags.h"\n#include "llmp_host_car.h"\n#include <functional>\n#include "core/game_version.h"\n#include "llmp_menu.h"\n#include "llmp_zombie.h"\n#include "llmp_online_menu.h"\n#include "llmp_minigames.h"\n#include "llmp_local_driver.h"\n#include "llmp_trainer_policy.h"\n#include "llmp_trainer_ui.h"\n#include "community_preview_rendezvous.h"\n#include "community_frame_bridge.h"\n#include "community_replicas.h"\n#include "community_frame_driver.h"\n#include "llmp_community_scene_effect.h"')
    r=once(r,'namespace n = natives;','namespace n = natives;\n'+(ROOT/'game-client/native_crossplay.inc').read_text())
    r=once(r,'void tick() {','bool native_mode_requested() { return llmp_community_requested()||llmp_native_config().requested; }\nvoid native_tick() { llmp_native_tick(); }\n\nvoid tick() {\n    if(native_mode_requested()) { native_tick(); return; }')
    h=once(h,'void tick();','void tick();\nbool native_mode_requested();\nvoid native_tick();')
    r=region(r,'void handle_hotkeys() {','// This PC\'s LAN IPv4', (ROOT/'game-client/lan_integration.inc').read_text())
    r=region(r,'void handle_phone() {','// Joiner during a replicated cutscene:', (ROOT/'game-client/phone_integration.inc').read_text())
    m=once(m,'if (!steam_tried) steam_tried = true, steam::init();','if (!steam_tried) steam_tried = true; // LibertyLink: no Steam networking')
    old_version = '  const GameVersion ver = query_game_version();\n  log::info("Host exe version {}", ver.str());\n  const bool version_ok = ver == kSupportedVersion;\n  if (!version_ok) log::warn("Untested game version (expected {}); expect breakage", kSupportedVersion.str());'
    m=once(m,old_version,'')
    m=once(m,'  instance::install_named_object_hooks(cfg.isolate_named_objects);', '  const GameVersion ver = query_game_version();\n  log::info("Host exe version {}", ver.str());\n  const bool version_ok = ver == kSupportedVersion;\n  if (!version_ok) { log::error("LibertyLink: unsupported executable; expected {}", kSupportedVersion.str()); return; }\n  instance::install_named_object_hooks(cfg.isolate_named_objects);')
    # Native crossplay overlays the existing Liberty City instance. Do not clear areas,
    # suppress ambient population, seed a second world, or alter the user's story save.
    # The original game continues to run its own ambient and mission systems.
    m=once(m,'  script::set_host_scripts(cfg.host_scripts);','  if (coop::native_mode_requested()) {\n    log::info("LibertyLink: original GTA IV world retained; native crossplay overlay only");\n    script::on_tick([] { if (script::current_script_name() == "main") coop::native_tick(); });\n    return;\n  }\n  script::set_host_scripts(cfg.host_scripts);')
    m=once(m,'  d3d9_hook::install();','  if (!coop::native_mode_requested()) d3d9_hook::install();')
    m=once(m,'  instance::install_named_object_hooks(cfg.isolate_named_objects);','  if (!coop::native_mode_requested()) instance::install_named_object_hooks(cfg.isolate_named_objects);')
    # Start script hooks on a worker after process attach. The game-thread WAIT
    # callback waits for a stable playable player before touching gameplay.
    m=once(m,'// Runs inside DllMain, before the game\'s own startup:', '''DWORD WINAPI llmp_deferred_start(void*) {
  using namespace ivc;
  log::info("LLMP: automatic startup; gameplay natives remain gated until the story world is stable");
  const bool direct=true;
  crash::install();
  if(MH_Initialize()!=MH_OK||!game::resolve_addresses()){
    log::error("LLMP: deferred initialization failed");return 0;
  }
  // Crash signature in the original upstream draw path: do not spawn any
  // remote ped (or install gameplay hooks) unless the verified guard is live.
  if(!model_swap::install_native_draw_copy_guard()){
    log::error("LLMP: native draw-copy guard unavailable; multiplayer activation stopped");
    return 0;
  }
  coop::native_activate(direct);
  static unsigned long long frame=0, ran=0;
  static bool installed=false, reported=false;
  if(coop::native_save_event_audit_enabled()){
    native_hooks::on(0x09B85174u,"LLMP_SAVE_AUDIT_REQUEST",[](const native_hooks::Call& c){coop::native_save_event_observe(1,c.script,false);});
    native_hooks::on(0x601A5770u,"LLMP_SAVE_AUDIT_BUSY",[](const native_hooks::Call& c){if(c.ctx&&c.ctx->result)coop::native_save_event_observe(2,c.script,c.result<bool>());});
    native_hooks::on(0x5AA33E86u,"LLMP_SAVE_AUDIT_RESULT",[](const native_hooks::Call& c){if(c.ctx&&c.ctx->result)coop::native_save_event_observe(3,c.script,c.result<bool>());});
  }
  if(coop::native_mission_results_enabled()){
    native_hooks::on(0x5FBE5F52u,"LLMP_MISSION_PASS",[](const native_hooks::Call& c){coop::native_observe_mission_result(c.script,1);});
    native_hooks::on(0x50BB02F7u,"LLMP_MISSION_FAIL",[](const native_hooks::Call& c){coop::native_observe_mission_result(c.script,2);});
    native_hooks::on(0x60D94FA7u,"LLMP_MISSION_CANCEL",[](const native_hooks::Call& c){coop::native_observe_mission_result(c.script,3);});
  }
  if(coop::native_scene_camera_enabled()){
    native_hooks::on(0x43E42686,"LLMP_SCENE_CAM_ACTIVE",[](const native_hooks::Call& c){
      if(c.arg_count>=2)coop::native_observe_scene_camera(1,c.arg<uint32_t>(0),c.arg<bool>(1),c.script);
    });
    native_hooks::on(0x3EBE11B9,"LLMP_SCENE_CAM_SCRIPTED",[](const native_hooks::Call& c){
      if(c.arg_count>=2)coop::native_observe_scene_camera(2,0,c.arg<bool>(0),c.script);
    });
    native_hooks::on(0x14334EEE,"LLMP_SCENE_CAM_DESTROY",[](const native_hooks::Call& c){
      if(c.arg_count>=1)coop::native_observe_scene_camera(3,c.arg<uint32_t>(0),false,c.script);
    });
  }
  if(coop::native_host_story_guard_enabled()){
    for(const auto hash:{0x4E2260B9u,0x706707E6u}){
      native_hooks::on(hash,"LLMP_OBSERVE_MISSION_LAUNCH",[](const native_hooks::Call& c){
        if(c.arg_count<(c.hash==0x4E2260B9u?2:4)||!c.ctx||!c.ctx->result)return;
        if(!coop::native_is_main_script(c.script))return;
        const auto thread=c.result<uint32_t>();
        if(thread&&thread!=c.arg<uint32_t>(0))coop::native_observe_mission_launch(c.script,c.str(0),thread);
      });
    }

    native_hooks::on(0x02A235D0,"LLMP_GUEST_MISSION_GATE",[](const native_hooks::Call& call){
      if(call.ctx&&call.ctx->result&&call.arg_count>=1&&coop::native_block_mission_start(call.script))
        *reinterpret_cast<uint32_t*>(call.ctx->result)=0;
    });
  }
  if(coop::native_mission_actor_hooks_enabled()){
    native_hooks::on(0x19A64C5D,"LLMP_MISSION_ACTOR_PED",[](const native_hooks::Call& call){
      if(call.arg_count>=2&&call.arg<uint32_t>(0)&&call.arg<uint32_t*>(1))
        coop::native_observe_mission_actor(1,call.arg<uint32_t>(0),call.out<uint32_t>(1),call.script,uint32_t(script::current_thread_id()));
    });
    native_hooks::on(0x6D21564D,"LLMP_MISSION_ACTOR_CAR",[](const native_hooks::Call& call){
      if(call.arg_count>=2&&call.arg<uint32_t>(0)&&call.arg<uint32_t*>(1))
        coop::native_observe_mission_actor(2,call.arg<uint32_t>(0),call.out<uint32_t>(1),call.script,uint32_t(script::current_thread_id()));
    });
  }
  if(coop::native_mission_actor_hooks_enabled()||coop::native_mission_route_enabled()||coop::native_mission_coordinates_enabled()){
    native_hooks::on(0x7BBF3625,"LLMP_MISSION_BLIP_REMOVE",[](const native_hooks::Call& call){
      if(call.arg_count>=1)coop::native_forget_mission_actor(call.arg<uint32_t>(0));
    });
  }
  if(coop::native_mission_route_enabled()){
    native_hooks::on(0x7B8D68E7u,"LLMP_MISSION_ROUTE",[](const native_hooks::Call& call){
      if(call.arg_count>=2)coop::native_observe_mission_route(call.script,call.arg<uint32_t>(0),call.arg<uint32_t>(1)!=0,uint32_t(script::current_thread_id()));
    });
  }
  if(coop::native_mission_checkpoints_enabled()){
    native_hooks::on(0x29FC3E19u,"LLMP_MISSION_CHECKPOINT_DRAW",[](const native_hooks::Call& call){
      if(call.arg_count>=7)coop::native_observe_mission_checkpoint(call.script,call.arg<float>(0),call.arg<float>(1),call.arg<float>(2),call.arg<float>(3),call.arg<uint32_t>(4),call.arg<uint32_t>(5),call.arg<uint32_t>(6));
    });
  }
  if(coop::native_mission_coordinates_enabled()){
    native_hooks::on(0x3E7D3074u,"LLMP_MISSION_COORDINATE",[](const native_hooks::Call& call){
      if(call.arg_count>=4&&call.arg<uint32_t*>(3))coop::native_observe_mission_coordinate(call.script,call.out<uint32_t>(3),call.arg<float>(0),call.arg<float>(1),call.arg<float>(2),uint32_t(script::current_thread_id()));
    });
  }
  native_hooks::on(0x266716AC,"LLMP_WAIT",[](const native_hooks::Call& call){
    coop::native_observe_script(call.script);
    if(call.script!="main"||ran==frame)return;
    ran=frame;
    if(!reported){reported=true;log::info("LLMP: active inside main script WAIT");}
    if(natives::handler(0x6C4568A7)&&natives::invoke<bool>(0x6C4568A7)){coop::native_suspend_guest_visuals();return;}
    model_swap::report_native_draw_copy_guard();
    coop::native_tick();
  });
  script::on_frame_start([]{
    ++frame;
    if(!installed&&natives::handler(0x266716AC)){
      installed=true;
      if(!native_hooks::install())log::error("LLMP: WAIT hook installation failed");
      if(coop::native_save_event_audit_enabled())
        coop::native_save_event_audit_available(native_hooks::installed(0x09B85174u)&&native_hooks::installed(0x601A5770u)&&native_hooks::installed(0x5AA33E86u));
      if(coop::native_mission_results_enabled()){
        const bool ok=native_hooks::installed(0x5FBE5F52u)&&native_hooks::installed(0x50BB02F7u)&&native_hooks::installed(0x60D94FA7u);
        coop::native_mission_results_available(ok);
        if(!ok)log::warn("LLMP: actual mission result observer unavailable; not fabricating terminal state");
      }
      if(coop::native_mission_actor_hooks_enabled())
        coop::native_mission_actor_available(native_hooks::installed(0x19A64C5Du)&&native_hooks::installed(0x6D21564Du)&&native_hooks::installed(0x7BBF3625u));
      if(coop::native_mission_checkpoints_enabled())
        coop::native_mission_checkpoints_available(native_hooks::installed(0x29FC3E19u));
      if(coop::native_mission_coordinates_enabled())
        coop::native_mission_coordinates_available(native_hooks::installed(0x3E7D3074u)&&native_hooks::installed(0x7BBF3625u));
      if(coop::native_mission_route_enabled())
        coop::native_mission_route_available(native_hooks::installed(0x7B8D68E7u)&&native_hooks::installed(0x7BBF3625u));
      if(coop::native_scene_camera_enabled())
        coop::native_scene_camera_available(native_hooks::installed(0x43E42686)&&native_hooks::installed(0x3EBE11B9)&&native_hooks::installed(0x14334EEE));
      if(coop::native_host_story_guard_enabled()){
        const bool gate=native_hooks::installed(0x02A235D0u);
        coop::native_set_story_guard_available(gate);
        const bool launch=native_hooks::installed(0x4E2260B9u)&&native_hooks::installed(0x706707E6u);
        coop::native_set_launch_observer_available(launch);
        if(!launch)log::warn("LLMP: launch observation unavailable; guest story interactions disabled");

        if(!gate)log::error("LLMP: guest mission gate unavailable; objective combat guest disabled");
      }
    }
    if(frame%1800==0&&!reported)log::warn("LLMP: still waiting for main script WAIT; no multiplayer natives called");
  });
  if(!script::install()){log::error("LLMP: deferred script hook failed");return 0;}
  log::info("LLMP: deferred script hooks installed");
  return 0;
}

// Runs inside DllMain, before the game's own startup:''')
    m=once(m,'  log::init(dir / ("iv-coop" + instance::suffix() + ".log"));','''  log::init(dir / ("iv-coop" + instance::suffix() + ".log"));
  if(coop::native_mode_requested()){
    const auto version=query_game_version();
    log::info("LibertyLink deferred native client built " __DATE__ " " __TIME__);
    log::info("Host exe version {}",version.str());
    if(version!=kSupportedVersion){log::error("LLMP: unsupported executable");return;}
    HANDLE worker=CreateThread(nullptr,0,llmp_deferred_start,nullptr,0,nullptr);
    if(worker)CloseHandle(worker);else log::error("LLMP: could not start activation worker");
    return;
  }''')
    h=once(h,'void native_tick();','void native_tick();\nvoid native_suspend_guest_visuals();\nvoid native_activate(bool direct);\nvoid native_observe_script(const std::string& name);\nbool native_mission_actor_hooks_enabled();\nvoid native_mission_actor_available(bool available);\nvoid native_observe_mission_actor(uint8_t kind,uint32_t entity,uint32_t blip,const std::string& script,uint32_t caller_thread);\nvoid native_forget_mission_actor(uint32_t blip);\nbool native_mission_route_enabled();\nvoid native_mission_route_available(bool available);\nvoid native_observe_mission_route(const std::string& script,uint32_t handle,bool on,uint32_t caller_thread);\nbool native_mission_checkpoints_enabled();\nvoid native_mission_checkpoints_available(bool available);\nvoid native_observe_mission_checkpoint(const std::string& script,float x,float y,float z,float radius,uint32_t r,uint32_t g,uint32_t b);\nbool native_mission_coordinates_enabled();\nvoid native_mission_coordinates_available(bool available);\nvoid native_observe_mission_coordinate(const std::string& script,uint32_t handle,float x,float y,float z,uint32_t caller_thread);\nbool native_host_story_guard_enabled();\nbool native_block_mission_start(const std::string& script);\nvoid native_set_story_guard_available(bool available);\nvoid native_set_launch_observer_available(bool available);\nbool native_is_main_script(const std::string& script);\nvoid native_observe_mission_launch(const std::string& caller,const std::string& target,uint32_t thread);\nbool native_save_event_audit_enabled();\nvoid native_save_event_audit_available(bool available);\nvoid native_save_event_observe(unsigned op,const std::string& script,bool value);\nbool native_mission_results_enabled();\nvoid native_mission_results_available(bool available);\nvoid native_observe_mission_result(const std::string& script,uint8_t status);\nbool native_scene_camera_enabled();\nvoid native_scene_camera_available(bool available);\nvoid native_observe_scene_camera(unsigned op,uint32_t handle,bool active,const std::string& script);')
    r=once(r,'void native_tick() { llmp_native_tick(); }','void native_tick() { llmp_native_tick(); }\nvoid native_suspend_guest_visuals(){ llmp_native::guest_mission_visual_gate().suspend();llmp_native_keep_alive(); }\nvoid native_activate(bool direct) { llmp_activation = direct ? 2 : 1; }\nvoid native_observe_script(const std::string& name) { if(llmp_community_requested())return; llmp_native::mission_observation().observe(name,llmp_native::Clock::now()); }\nbool native_mission_actor_hooks_enabled(){ return !llmp_community_requested()&&llmp_native::mission_actors_enabled(); }\nvoid native_mission_actor_available(bool available){ llmp_native::mission_actor_observation().available(available); }\nvoid native_observe_mission_actor(uint8_t kind,uint32_t entity,uint32_t blip,const std::string& script,uint32_t caller_thread){ llmp_native::radar_native_observe_partial(kind==1?0x19A64C5Du:0x6D21564Du,blip);llmp_native::mission_actor_observation().observe(script,kind,entity,blip,llmp_native::Clock::now(),llmp_native::mission_observation().launch_witness(),caller_thread); }\nvoid native_forget_mission_actor(uint32_t blip){ llmp_native::radar_native_observe_partial(0x7BBF3625u,blip);llmp_native::mission_actor_observation().forget(blip);llmp_native::mission_route_observation().forget(blip); llmp_native::mission_coordinate_observation().forget(blip); }\nbool native_mission_route_enabled(){ return !llmp_community_requested()&&llmp_native::route_hints_enabled(); }\nvoid native_mission_route_available(bool available){ llmp_native::mission_route_observation().available(available); }\nvoid native_observe_mission_route(const std::string& script,uint32_t handle,bool on,uint32_t caller_thread){ llmp_native::mission_route_observation().observe(script,handle,on,llmp_native::Clock::now(),llmp_native::mission_observation().launch_witness(),caller_thread); }\nbool native_mission_checkpoints_enabled(){ return !llmp_community_requested()&&llmp_native::mission_checkpoints_enabled(); }\nvoid native_mission_checkpoints_available(bool available){ llmp_native::mission_checkpoint_observation().available(available); }\nvoid native_observe_mission_checkpoint(const std::string& script,float x,float y,float z,float radius,uint32_t r,uint32_t g,uint32_t b){ llmp_native::mission_checkpoint_observation().observe(script,{x,y,z,0},radius,r,g,b,llmp_native::Clock::now()); }\nbool native_mission_coordinates_enabled(){ return !llmp_community_requested()&&llmp_native::mission_coordinates_enabled(); }\nvoid native_mission_coordinates_available(bool available){ llmp_native::mission_coordinate_observation().available(available); }\nvoid native_observe_mission_coordinate(const std::string& script,uint32_t handle,float x,float y,float z,uint32_t caller_thread){ llmp_native::radar_native_observe_partial(0x3E7D3074u,handle);llmp_native::mission_coordinate_observation().observe(script,handle,{x,y,z,0},llmp_native::Clock::now(),llmp_native::mission_observation().launch_witness(),caller_thread); }\nbool native_host_story_guard_enabled(){ return !llmp_community_requested()&&llmp_native::host_story_guard_enabled(); }\nbool native_block_mission_start(const std::string& script){ return llmp_native::guest_mission_gate().block(script); }\nvoid native_set_story_guard_available(bool available){ llmp_native::guest_mission_gate().set_available(available); }\nvoid native_set_launch_observer_available(bool available){ llmp_native::guest_mission_gate().set_launch_available(available); }\nbool native_is_main_script(const std::string& script){ return llmp_native::script_name_equal(script,"main"); }\nvoid native_observe_mission_launch(const std::string& caller,const std::string& target,uint32_t thread){ llmp_native::observe_main_mission_launch(caller,target,thread,llmp_native::Clock::now()); }\nbool native_save_event_audit_enabled(){ return !llmp_community_requested()&&llmp_native::save_event_audit_enabled(); }\nvoid native_save_event_audit_available(bool available){ llmp_native::save_event_observation().available(available); }\nvoid native_save_event_observe(unsigned op,const std::string& script,bool value){ using namespace llmp_native;auto& observer=save_event_observation();const auto now=Clock::now();auto event=op==1?observer.request(script,now):op==2?observer.progress(script,value,now):observer.result(script,value,now);if(event.stage!=SaveAuditStage::None)log::info("LLMP save-audit event: role={} stage={}",save_audit_role(event.role),save_audit_stage(event.stage)); }\nbool native_mission_results_enabled(){ return !llmp_community_requested()&&llmp_native::mission_results_enabled(); }\nvoid native_mission_results_available(bool available){ llmp_native::mission_result_hooks_available()=available; }\nvoid native_observe_mission_result(const std::string& script,uint8_t status){ if(llmp_native::mission_result_hooks_available()){const auto now=llmp_native::Clock::now();llmp_native::mission_result_observation().observe(script,status,now,llmp_native::mission_observation().candidate(true,now));} }\nbool native_scene_camera_enabled(){ return !llmp_community_requested()&&llmp_native::scene_camera_enabled(); }\nvoid native_scene_camera_available(bool available){ llmp_native::scene_camera_observation().available(available); }\nvoid native_observe_scene_camera(unsigned op,uint32_t handle,bool active,const std::string& script){ auto& o=llmp_native::scene_camera_observation();if(op==1)o.active(script,handle,active);else if(op==2)o.scripted(script,active);else if(op==3)o.destroyed(handle); }')
    p=once(p,'kProtocolVersion = 6;','kProtocolVersion = 0x4c01;')
    return r,m,p,h

def transform_draw_copy_guard(source,header):
    # Reuse the pinned upstream's original bounded null-copy detour verbatim.
    # Only its single draw-list-copy target is needed in native interoperability
    # mode. Do not install the broader model-change/render callback detours.
    for anchor in ['constexpr std::uintptr_t kFnDrawListCopy = 0x8DC9E0;',
                   'void* __cdecl draw_list_copy_detour(',
                   'if (!src && size && size <= sizeof(g_zeros))',
                   'alignas(16) const std::uint8_t g_zeros[0x1000] = {};']:
        if source.count(anchor)!=1: raise ValueError('Missing or ambiguous verified draw-copy guard anchor: '+anchor)
    source=once(source,'#include "core/log.h"','#include "core/log.h"\n#include "core/game_version.h"')
    header=once(header,'void install();','void install();\n// Native overlay: only the verified draw-list null-copy guard. False prevents activation.\nbool install_native_draw_copy_guard();\nvoid report_native_draw_copy_guard();')
    source=once(source,'namespace {\n// What the player carries, kept across a model change:', '''bool install_native_draw_copy_guard() {
  // Fixed VA is audited only for the pinned Steam CE 1.2.0.59 build.
  if (query_game_version() != kSupportedVersion) {
    log::error("LLMP: draw-copy guard executable version mismatch");
    return false;
  }
  const auto module=GetModuleHandleW(nullptr);
  if (!module) return false;
  void* target=at_static<void*>(kFnDrawListCopy);
  MEMORY_BASIC_INFORMATION page{};
  if (!VirtualQuery(target,&page,sizeof(page)) || page.State!=MEM_COMMIT ||
      page.Type!=MEM_IMAGE || page.AllocationBase!=module || (page.Protect & PAGE_GUARD)) {
    log::error("LLMP: draw-copy guard target is not a trusted image page");
    return false;
  }
  const DWORD protect=page.Protect & 0xFF;
  if (protect!=PAGE_EXECUTE && protect!=PAGE_EXECUTE_READ &&
      protect!=PAGE_EXECUTE_READWRITE && protect!=PAGE_EXECUTE_WRITECOPY) {
    log::error("LLMP: draw-copy guard target is not executable");
    return false;
  }
  const auto created=MH_CreateHook(target,reinterpret_cast<void*>(&draw_list_copy_detour),
                                   reinterpret_cast<void**>(&g_copy_orig));
  if (created!=MH_OK) {
    log::error("LLMP: draw-copy guard creation failed: {}",MH_StatusToString(created));
    return false;
  }
  if (!g_copy_orig) {
    (void)MH_RemoveHook(target);
    log::error("LLMP: draw-copy guard has no original trampoline");
    return false;
  }
  const auto enabled=MH_EnableHook(target);
  if (enabled!=MH_OK) {
    if (MH_RemoveHook(target)==MH_OK) g_copy_orig=nullptr;
    log::error("LLMP: draw-copy guard enable failed: {}",MH_StatusToString(enabled));
    return false;
  }
  log::info("LLMP: verified 1.2.0.59 draw-list null-copy guard enabled");
  return true;
}

void report_native_draw_copy_guard() {
  static ULONGLONG last=0;
  const auto now=GetTickCount64();
  if (now-last<5000) return;
  last=now;
  const LONG count=InterlockedExchange(&g_null_copies,0);
  if (count) log::warn("LLMP: draw-copy guard substituted zero render data {} time(s)",count);
}

namespace {
// What the player carries, kept across a model change:''')
    return source,header

def transform_native_hook_status(source,header):
    # Existing install() intentionally permits partial success. Expose status
    # of this particular hook without changing legacy installation behavior.
    source=once(source,'  Handler orig = nullptr;','  Handler orig = nullptr;\n  bool enabled = false;')
    source=once(source,'    ++ok;','    s.enabled = true;\n    ++ok;')
    source=once(source,'bool install() {','bool installed(std::uint32_t hash) {\n  for(int i=0;i<g_count;++i)if(g_slots[i].hash==hash)return g_slots[i].enabled;\n  return false;\n}\n\nbool install() {')
    header=once(header,'bool install();','bool install();\n// True only if this exact native detour was successfully enabled.\nbool installed(std::uint32_t hash);')
    return source,header

def patch(repo):
    head=verify(repo, 'windows')['commit']
    verify_vendor()
    if not (repo/'LICENSE').read_text(encoding='utf-8').startswith('MIT License'):
        raise ValueError('Expected upstream MIT license')
    remote=repo/'src/sync/remote_players.cpp'; main=repo/'src/dllmain.cpp'; proto=repo/'src/net/protocol.h'; header=repo/'src/sync/remote_players.h'
    r,m,p,h=transform(*(path.read_text(encoding='utf-8') for path in (remote,main,proto,header)))
    model=repo/'src/game/model_swap.cpp'; model_header=repo/'src/game/model_swap.h'
    mc,mh=transform_draw_copy_guard(model.read_text(encoding='utf-8'),model_header.read_text(encoding='utf-8'))
    hooks=repo/'src/game/native_hooks.cpp'; hooks_header=repo/'src/game/native_hooks.h'
    hc,hh=transform_native_hook_status(hooks.read_text(encoding='utf-8'),hooks_header.read_text(encoding='utf-8'))
    for path,content in [(hooks,hc),(hooks_header,hh),(model,mc),(model_header,mh),(remote,r),(main,m),(proto,p),(header,h),(repo/'src/llmp_discovery_wire.h',(ROOT/'game-client/discovery_wire.h').read_text()),(repo/'src/community_pipe_client.h',(ROOT/'game-client/community_pipe_client.h').read_text()),(repo/'src/community_session_budget.h',(ROOT/'game-client/community_session_budget.h').read_text()),(repo/'src/community_preview_rendezvous.h',(ROOT/'game-client/community_preview_rendezvous.h').read_text()),(repo/'src/community_frame_bridge.h',(ROOT/'game-client/community_frame_bridge.h').read_text()),(repo/'src/community_replicas.h',(ROOT/'game-client/community_replicas.h').read_text()),(repo/'src/community_frame_driver.h',(ROOT/'game-client/community_frame_driver.h').read_text()),(repo/'src/llmp_community_scene_effect.h',(ROOT/'game-adapters/liberty-pro-max/llmp_community_scene_effect.h').read_text()),(repo/'src/llmp_native_net.h',(ROOT/'game-adapters/liberty-pro-max/llmp_native_net.h').read_text()),(repo/'src/llmp_traffic_passengers.h',(ROOT/'game-adapters/liberty-pro-max/llmp_traffic_passengers.h').read_text()),(repo/'src/llmp_entity_pool.h',(ROOT/'game-adapters/liberty-pro-max/llmp_entity_pool.h').read_text()),(repo/'src/llmp_host_world.h',(ROOT/'game-adapters/liberty-pro-max/llmp_host_world.h').read_text()),(repo/'src/llmp_qa_flags.h',(ROOT/'game-adapters/liberty-pro-max/llmp_qa_flags.h').read_text()),(repo/'src/llmp_host_car.h',(ROOT/'game-adapters/liberty-pro-max/llmp_host_car.h').read_text()),(repo/'src/llmp_chat.h',(ROOT/'game-adapters/liberty-pro-max/llmp_chat.h').read_text()),(repo/'src/llmp_social.h',(ROOT/'game-adapters/liberty-pro-max/llmp_social.h').read_text()),(repo/'src/llmp_menu.h',(ROOT/'game-adapters/liberty-pro-max/llmp_menu.h').read_text()),(repo/'src/llmp_zombie.h',(ROOT/'game-adapters/liberty-pro-max/llmp_zombie.h').read_text()),(repo/'src/llmp_online_menu.h',(ROOT/'game-adapters/liberty-pro-max/llmp_online_menu.h').read_text()),(repo/'src/llmp_minigames.h',(ROOT/'game-adapters/liberty-pro-max/llmp_minigames.h').read_text()),(repo/'src/llmp_local_driver.h',(ROOT/'game-adapters/liberty-pro-max/llmp_local_driver.h').read_text()),(repo/'src/llmp_trainer_policy.h',(ROOT/'game-adapters/liberty-pro-max/llmp_trainer_policy.h').read_text()),(repo/'src/llmp_trainer_ui.h',(ROOT/'game-adapters/liberty-pro-max/llmp_trainer_ui.h').read_text())]:
        path.write_text(content,encoding='utf-8')
    install_upstream_world(repo,'windows')
    print('LibertyLink patch applied to',head)
if __name__=='__main__':
    if len(sys.argv)!=2: sys.exit('Usage: patch_engine.py <iv-coop checkout>')
    try: patch(Path(sys.argv[1]).resolve())
    except (OSError,ValueError,subprocess.CalledProcessError) as e: sys.exit(str(e))
