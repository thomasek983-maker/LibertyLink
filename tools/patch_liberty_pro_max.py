#!/usr/bin/env python3
"""Opt-in native port. Apply to separate clean GPL-3.0 source checkout only."""
from pathlib import Path
import subprocess,sys,re
from verify_upstream import verify
ROOT=Path(__file__).resolve().parents[1]
ADAPTER=ROOT/'game-adapters/liberty-pro-max'
def once(s,a,b):
    if s.count(a)!=1: raise ValueError(f'Unsupported trainer source: expected one {a!r}')
    return s.replace(a,b,1)
def transform(s):
    for anchor in ['namespace recomp::gen {','uint32_t N(uint32_t hash, std::initializer_list<uint32_t> args)', 'uint32_t Out(int i)', 'void RunTrainer(Ctx& c)', 'void GtaivTrainerFrame(Ctx&)', 'if (!B(IS_PAUSE_MENU_ACTIVE, {})) Frame();']:
        if anchor not in s: raise ValueError('Missing hook/ABI: '+anchor)
    s=once(s,'#include "script_natives.h"','#include "script_natives.h"\n#include "llmp_native_net.h"\n#include "llmp_menu.h"')
    s=once(s,'return on;','return on || llmp_native::enabled();')
    s=once(s,'void Frame() {','#include "llmp_native_frame.inc"\n\nvoid Frame() {')
    s=once(s,'if (!g.ped) return;','if (!g.ped) return;\n    if (llmp_native::enabled()) { LLMPNativeFrame(); if (llmp_native::multiplayer_menu_open) return; }')
    s=once(s,'PutString(at, s, kLineSize);','PutString(at, llmp_native::ui_text(s), kLineSize);')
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
    path.write_text(source)
    print('Applied native adapter to',commit,'; not gameplay verified')
if __name__=='__main__':
    if len(sys.argv)!=3:sys.exit('Usage: patch_liberty_pro_max.py <clean source checkout> <full commit SHA>')
    try:patch(Path(sys.argv[1]).resolve(),sys.argv[2])
    except (OSError,ValueError,subprocess.CalledProcessError) as e:sys.exit(str(e))
