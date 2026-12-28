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
# 0 connected with fresh poses, 1 disconnected. Real scene changes must still end it.
expected={'smooth':0,'untouched':0,'hitch-admission':0,'hitch-live':0,'slow-reply':0,'pause2s':0,
          'pause7s':1,'car-admission':1,'car-live':1}
with tempfile.TemporaryDirectory() as tmp:
    tmp=pathlib.Path(tmp)
    (tmp/'tick.inc').write_text(function('static std::optional<llct1::LocalFrame> LLMPCommunityReadOnFoot(')+
                                function('static void LLMPCommunityPublicPreviewTick('))
    subprocess.run([os.environ.get('CXX','clang++'),'-std=c++20','-O1','-w','-pthread',*sys.argv[1:],
        f'-I{fixture/"shim"}',f'-I{root/"game-client"}',f'-I{tmp}',str(fixture/'main.cpp'),'-o',str(tmp/'t')],check=True)
    bad=[m for m,want in expected.items() if subprocess.run([str(tmp/'t'),m],timeout=60).returncode!=want]
print('FAILED: '+', '.join(bad) if bad else 'Community preview session: hitch, late reply, short pause and scene exits passed')
sys.exit(bool(bad))
