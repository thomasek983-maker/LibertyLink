#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Runs the shipped preview tick/bridge/pipe client. No GTA, network or Windows."""
import os, pathlib, subprocess, sys, tempfile
root=pathlib.Path(__file__).resolve().parent.parent
fixture=root/'tests/community_preview_session_fixture'
source=(root/'game-client/native_crossplay.inc').read_text()
def function(signature):
    start=source.index(signature);at=source.index('(',start);depth=0
    while True:
        depth+=(source[at]=='(')-(source[at]==')');at+=1
        if not depth:break
    at=source.index('{',at);depth=0
    while True:
        depth+=(source[at]=='{')-(source[at]=='}');at+=1
        if not depth:return source[start:at]+'\n'
# 0: same admission kept. 1: left cleanly and rejoined. 2: asks for the launcher.
# Any server-side drop other than the forced one fails the case.
expected={'smooth':0,'untouched':0,'hitch-admission':0,'hitch-live':0,'hitch-1s':0,'slow-reply':0,'car-admission':0,'car':0,
          'pause2s':1,'pause20s':1,'mission':1,'interior':1,'respawn':1,'teleport':1,'server-cut':1,'launcher-closed':2}
with tempfile.TemporaryDirectory() as tmp:
    tmp=pathlib.Path(tmp)
    (tmp/'tick.inc').write_text(function('static std::optional<llct1::LocalFrame> LLMPCommunityReadPose(')+
                                function('static void LLMPCommunityPublicPreviewTick('))
    subprocess.run([os.environ.get('CXX','clang++'),'-std=c++20','-O1','-w','-pthread',*sys.argv[1:],
        f'-I{fixture/"shim"}',f'-I{root/"game-client"}',f'-I{tmp}',str(fixture/'main.cpp'),'-o',str(tmp/'t')],check=True)
    runs={m:subprocess.Popen([str(tmp/'t'),m]) for m in expected}
    bad=[m for m,p in runs.items() if p.wait(timeout=120)!=expected[m]]
print('FAILED: '+', '.join(bad) if bad else 'Community preview session: vehicle, hitch, pause, scene exits and rejoin passed')
sys.exit(bool(bad))
