#!/usr/bin/env python3
"""Opt-in native port. Apply to separate clean GPL-3.0 source checkout only."""
from pathlib import Path
import subprocess,sys,re

TOOLS_DIR=Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0,str(TOOLS_DIR))
from verify_upstream import verify
ROOT=TOOLS_DIR.parent
ADAPTER=ROOT/'game-adapters/liberty-pro-max'
def once(s,a,b):
    if s.count(a)!=1: raise ValueError(f'Unsupported trainer source: expected one {a!r}')
    return s.replace(a,b,1)
def transform(s):
    for anchor in ['namespace recomp::gen {','uint32_t N(uint32_t hash, std::initializer_list<uint32_t> args)', 'uint32_t Out(int i)', 'void RunTrainer(Ctx& c)', 'void GtaivTrainerFrame(Ctx&)', 'if (!B(IS_PAUSE_MENU_ACTIVE, {})) Frame();']:
        if anchor not in s: raise ValueError('Missing hook/ABI: '+anchor)
    s=once(s,'#include "script_natives.h"','#include "script_natives.h"\n#include "llmp_native_net.h"\n#include "llmp_menu.h"')
    s=once(s,'return on;','return on || llmp_native::enabled();')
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
  if(!script.empty())llmp_native::mission_result_observation().observe(script,{status},llmp_native::Clock::now());
}}
'''
        s=once(s,'void f_00625750(Ctx& c) {',hook+'void f_00625750(Ctx& c) {')
    s=once(s,'void f_00625750(Ctx& c) {','''void f_00B57FC0(Ctx& c) {
  // 1.0.8.0 SET_ROUTE handler: context+8 points to [blip, enabled].
  uint32_t handle=0;bool enabled=false;std::string script;
  if(llmp_native::enabled()&&llmp_native::route_hints_enabled()&&!g_c){
    const uint32_t thread=Rd32(kCurrentThread),ctx=Rd32(c.esp+4);
    if(thread&&ctx&&Rd32(ctx+4)>=2){
      const uint32_t args=Rd32(ctx+8);
      if(args){handle=Rd32(args);enabled=Rd32(args+4)!=0;
        const char* name=reinterpret_cast<const char*>(GPtr(thread+0x70));script.assign(name,strnlen(name,24));}
    }
  }
  f_00B57FC0_lifted(c);
  if(handle)llmp_native::mission_route_observation().observe(script,handle,enabled);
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
    s=once(s,'if (!g.ped) return;\n  MenuFrame();\n  if (!g.menu) QuickKeys();','if (!g.ped) return;\n  const bool trainer_toggle=Pressed(VK_F4);\n  bool multiplayer_open=false;\n  if (llmp_native::enabled()) { LLMPNativeFrame(trainer_toggle); multiplayer_open=llmp_native::multiplayer_menu_open; }\n  MenuFrame(trainer_toggle,!multiplayer_open);\n  QuickKeys(!g.menu&&!multiplayer_open&&!trainer_toggle);\n  if (multiplayer_open) return;')
    s=once(s,'PutString(at, s, kLineSize);','PutString(at, llmp_native::ui_text(s), kLineSize);')
    s=once(s,"Rect(kX, kY, kW, 0.055f, 200, 40, 40, 230);","Rect(kX, kY, kW, 0.055f, 36, 38, 41, 250);\n  Rect(kX, kY, 0.004f, 0.055f, 250, 189, 64, 255);")
    s=once(s,"Text(kX + 0.012f, kY + 0.008f, PageTitle(page), 0.55f, 255, 255, 255);","Text(kX + 0.012f, kY + 0.008f, std::string(\"LL / \") + PageTitle(page), 0.46f, 250, 189, 64);")
    s=once(s,"Rect(kX, y, kW, kRowH * float(shown) + 0.006f, 10, 10, 10, 200);","Rect(kX, y, kW, kRowH * float(shown) + 0.006f, 22, 23, 25, 246);")
    s=once(s,"if (sel) Rect(kX, y, kW, kRowH, 240, 240, 240, 235);","if (sel) { Rect(kX, y, kW, kRowH, 84, 62, 27, 255); Rect(kX, y, 0.004f, kRowH, 250, 189, 64, 255); }")
    s=once(s,"const uint32_t c = sel ? 20 : 235;","const uint32_t c = sel ? 250 : 235;")
    s=once(s,"sel ? 170 : 255, sel ? 20 : 200, sel ? 20 : 80);","250, 189, 64);")
    s=once(s,"Rect(kX, y, kW, 0.03f, 200, 40, 40, 230);","Rect(kX, y, kW, 0.03f, 36, 38, 41, 250);")
    return s
def patch(repo,commit):
    if not re.fullmatch('[a-f0-9]{40}',commit):raise ValueError('Supply exact 40-character audited upstream commit')
    entry=verify(repo, 'macos')
    if commit!=entry['commit']:raise ValueError('Commit must match the reviewed lock')
    if 'GNU GENERAL PUBLIC LICENSE' not in (repo/'LICENSE').read_text():raise ValueError('Expected upstream GPL license')
    path=repo/'src/trainer.cpp'; source=transform(path.read_text());cm=(repo/'CMakeLists.txt').read_text()
    if 'src/trainer.cpp' not in cm:raise ValueError('Trainer not linked by this upstream build')
    for name in ['llmp_native_net.h','llmp_menu.h','llmp_native_frame.inc']:
        if (repo/'src'/name).exists():raise ValueError('Adapter already exists')
    for name in ['llmp_native_net.h','llmp_menu.h','llmp_native_frame.inc']:
        (repo/'src'/name).write_text((ADAPTER/name).read_text())
    manifest=repo/'manifest/gtaiv.manifest'
    data=manifest.read_text()
    if re.search(r'^replace\s+0*B57FC0\b',data,re.M|re.I):raise ValueError('SET_ROUTE already replaced')
    data=once(data,'replace 00625750 Native_Wait','replace 00B57FC0 Native_SetRouteObservation\nreplace 00625750 Native_Wait')
    for address, label in [('B1ACE0','Pass'),('B1ADC0','Fail'),('B1ADE0','Cancel')]:
        if re.search(r'^replace\s+0*'+address+r'\b',data,re.M|re.I):raise ValueError('Mission result native already replaced')
        data=once(data,'replace 00625750 Native_Wait',f'replace 00{address} Native_MissionResult{label}\nreplace 00625750 Native_Wait')
    manifest.write_text(data)
    path.write_text(source)
    print('Applied native adapter to',commit,'; not gameplay verified')
if __name__=='__main__':
    if len(sys.argv)!=3:sys.exit('Usage: patch_liberty_pro_max.py <clean source checkout> <full commit SHA>')
    try:patch(Path(sys.argv[1]).resolve(),sys.argv[2])
    except (OSError,ValueError,subprocess.CalledProcessError) as e:sys.exit(str(e))
