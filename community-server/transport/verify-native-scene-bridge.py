#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Actual Win32 child PID + C# named-pipe + Node/Go TLS closed-roster CWS2 test.
No GTA process, game saves, public account or native game effects."""
import argparse, contextlib, importlib.util, json, os, subprocess, time
from pathlib import Path
HERE=Path(__file__).resolve().parent
spec=importlib.util.spec_from_file_location('shared',HERE/'verify-private-stage.py')
shared=importlib.util.module_from_spec(spec);spec.loader.exec_module(shared)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('go',type=Path);parser.add_argument('managed',type=Path);parser.add_argument('native',type=Path)
    args=parser.parse_args()
    if os.name!='nt':raise SystemExit('actual Windows pipe required')
    binary=args.go.resolve(strict=True)
    a,b=shared.module.free_port(),shared.module.free_port()
    while a==b:b=shared.module.free_port()
    with shared.module.stage(binary,a,b,qa_users=2,pose_only=True,scene_clock=True) as stage,contextlib.ExitStack() as stack:
        ap=shared.forward(stack,a);rp=shared.forward(stack,b)
        accounts=[json.loads(p.read_bytes()) for p in stage['testers']]
        clients=[]
        try:
            for account in accounts:
                cmd=['dotnet',str(args.managed.resolve(strict=True)),str(ap),str(rp),str(stage['der']),stage['sha256'],'--native-scene',str(args.native.resolve(strict=True))]
                p=subprocess.Popen(cmd,stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE,encoding='utf-8')
                clients.append(p)
                p.stdin.write(account['username']+'\n'+account['password']+'\n');p.stdin.close()
                p.stdin=None
            for p in clients:
                out,err=p.communicate(timeout=25)
                assert p.returncode==0 and out.strip()=='NATIVE SCENE PIPE PASSED', (p.returncode,err[:200])
            print('PASS two real Win32 native children, PID-verified CWS2 pipes, reciprocal generation P/T and server W scene, no native gameplay')
        finally:
            for p in clients:
                if p.poll() is None:p.kill();p.wait(timeout=5)

if __name__=='__main__':main()
