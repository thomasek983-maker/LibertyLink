#!/usr/bin/env python3
"""Apply LLMP to a clean checkout of the pinned, MIT-licensed DanOSG/iv-coop revision. Abort on source drift."""
from pathlib import Path
import sys, re, subprocess
from verify_upstream import verify
ROOT=Path(__file__).resolve().parents[1]
def once(text, old, new):
    if text.count(old)!=1: raise ValueError(f'Expected exactly one occurrence of {old!r}')
    return text.replace(old,new,1)
def region(text,start,end,replacement):
    if text.count(start)!=1: raise ValueError('Missing or ambiguous start '+start)
    a=text.index(start); b=text.index(end,a+len(start))
    return text[:a]+replacement+'\n'+text[b:]
def transform(r,m,p,h):
    r=once(r,'#include "sync/remote_players.h"','#include "sync/remote_players.h"\n#include "llmp_discovery_wire.h"')
    r=once(r,'#include <ws2tcpip.h>','#include <ws2tcpip.h>\n#include <fstream>\n#include "llmp_native_net.h"\n#include "llmp_menu.h"')
    r=once(r,'namespace n = natives;','namespace n = natives;\n'+(ROOT/'game-client/native_crossplay.inc').read_text())
    r=once(r,'void tick() {','bool native_mode_requested() { return llmp_native_config().requested; }\nvoid native_tick() { llmp_native_tick(); }\n\nvoid tick() {\n    if(native_mode_requested()) { native_tick(); return; }')
    h=once(h,'void tick();','void tick();\nbool native_mode_requested();\nvoid native_tick();')
    r=region(r,'void handle_hotkeys() {','// This PC\'s LAN IPv4', (ROOT/'game-client/lan_integration.inc').read_text())
    r=region(r,'void handle_phone() {','// Joiner during a replicated cutscene:', (ROOT/'game-client/phone_integration.inc').read_text())
    m=once(m,'if (!steam_tried) steam_tried = true, steam::init();','if (!steam_tried) steam_tried = true; // LibertyLink: no Steam networking')
    old_version = '  const GameVersion ver = query_game_version();\n  log::info("Host exe version {}", ver.str());\n  const bool version_ok = ver == kSupportedVersion;\n  if (!version_ok) log::warn("Untested game version (expected {}); expect breakage", kSupportedVersion.str());'
    m=once(m,old_version,'')
    m=once(m,'  instance::install_named_object_hooks(cfg.isolate_named_objects);', '  const GameVersion ver = query_game_version();\n  log::info("Host exe version {}", ver.str());\n  const bool version_ok = ver == kSupportedVersion;\n  if (!version_ok) { log::error("LibertyLink: unsupported executable; expected {}", kSupportedVersion.str()); return; }\n  instance::install_named_object_hooks(cfg.isolate_named_objects);')
    m=once(m,'  script::set_host_scripts(cfg.host_scripts);','  if (coop::native_mode_requested()) {\n    log::info("LibertyLink: native crossplay only; story and phone hooks disabled");\n    script::on_tick([] { if (script::current_script_name() == "main") coop::native_tick(); });\n    return;\n  }\n  script::set_host_scripts(cfg.host_scripts);')
    m=once(m,'  d3d9_hook::install();','  if (!coop::native_mode_requested()) d3d9_hook::install();')
    m=once(m,'  instance::install_named_object_hooks(cfg.isolate_named_objects);','  if (!coop::native_mode_requested()) instance::install_named_object_hooks(cfg.isolate_named_objects);')
    p=once(p,'kProtocolVersion = 6;','kProtocolVersion = 0x4c01;')
    return r,m,p,h

def patch(repo):
    head=verify(repo, 'windows')['commit']
    if not (repo/'LICENSE').read_text(encoding='utf-8').startswith('MIT License'):
        raise ValueError('Expected upstream MIT license')
    remote=repo/'src/sync/remote_players.cpp'; main=repo/'src/dllmain.cpp'; proto=repo/'src/net/protocol.h'; header=repo/'src/sync/remote_players.h'
    r,m,p,h=transform(*(path.read_text(encoding='utf-8') for path in (remote,main,proto,header)))
    for path,content in [(remote,r),(main,m),(proto,p),(header,h),(repo/'src/llmp_discovery_wire.h',(ROOT/'game-client/discovery_wire.h').read_text()),(repo/'src/llmp_native_net.h',(ROOT/'game-adapters/liberty-pro-max/llmp_native_net.h').read_text()),(repo/'src/llmp_menu.h',(ROOT/'game-adapters/liberty-pro-max/llmp_menu.h').read_text())]:
        path.write_text(content,encoding='utf-8')
    print('LibertyLink patch applied to',head)
if __name__=='__main__':
    if len(sys.argv)!=2: sys.exit('Usage: patch_engine.py <iv-coop checkout>')
    try: patch(Path(sys.argv[1]).resolve())
    except (OSError,ValueError,subprocess.CalledProcessError) as e: sys.exit(str(e))
