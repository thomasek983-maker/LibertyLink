#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Build the fake-GTA process around the shipped Community client code."""
import os, pathlib, subprocess, sys, tempfile
here=pathlib.Path(__file__).resolve().parent;root=here.parents[1]
def function(source,signature):
    start=source.index(signature);at=source.index('(',start);depth=0
    while True:
        depth+=(source[at]=='(')-(source[at]==')');at+=1
        if not depth:break
    at=source.index('{',at);depth=0
    while True:
        depth+=(source[at]=='{')-(source[at]=='}');at+=1
        if not depth:return source[start:at]+'\n'
platform,output,*flags=sys.argv[1:]
common=[os.environ.get('CXX','clang++'),'-std=c++20','-O1','-pthread',*flags]
with tempfile.TemporaryDirectory() as tmp:
    if platform=='windows':
        source=(root/'game-client/native_crossplay.inc').read_text()
        (pathlib.Path(tmp)/'tick.inc').write_text(function(source,'static std::optional<llct1::LocalFrame> LLMPCommunityReadPose(')+
            function(source,'static void LLMPCommunityPublicPreviewTick('))
        subprocess.run([*common,'-w',f'-I{here/"shim"}',f'-I{root/"game-client"}',f'-I{tmp}',str(here/'main.cpp'),'-o',output],check=True)
    else:
        subprocess.run([*common,'-Wall','-Wextra','-Werror',f'-I{root/"game-client"}',f'-I{root/"game-adapters/liberty-pro-max"}',str(here/('mac_join.cpp' if platform=='mac-join' else 'mac.cpp')),'-o',output],check=True)
