#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Actual closed-roster Swift/C++ CWS2 inherited pipe with real Node/Go TLS.
On Linux Swift uses OpenSSL fixture transport; Apple uses Network/Security.
Never launches GTA or touches public accounts, profiles, saves or game assets.
"""
import argparse, contextlib, importlib.util, json, os, subprocess
from pathlib import Path
HERE=Path(__file__).resolve().parent
spec=importlib.util.spec_from_file_location('shared',HERE/'verify-private-stage.py')
shared=importlib.util.module_from_spec(spec);spec.loader.exec_module(shared)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('go',type=Path);parser.add_argument('swift',type=Path);parser.add_argument('native',type=Path)
    args=parser.parse_args()
    a,b=shared.module.free_port(),shared.module.free_port()
    while a==b:b=shared.module.free_port()
    with shared.module.stage(args.go.resolve(strict=True),a,b,qa_users=2,pose_only=True,scene_clock=True) as stage,contextlib.ExitStack() as stack:
        ap=shared.forward(stack,a);rp=shared.forward(stack,b)
        import ssl
        ctx=ssl.create_default_context(cafile=str(stage['pem']))
        accounts=[json.loads(p.read_bytes()) for p in stage['testers']]
        logins=[shared.api(ctx,ap,'/v1/login',x) for x in accounts]
        peers=[]
        try:
            for auth in logins:
                p=subprocess.Popen([str(args.swift.resolve(strict=True)),str(ap),str(rp),str(stage['der']),str(stage['pem']),str(args.native.resolve(strict=True)),'--scene'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE,encoding='utf-8')
                peers.append(p);p.stdin.write(auth['account']['id']+'\n'+auth['token']+'\n');p.stdin.close();p.stdin=None
            for p in peers:
                out,err=p.communicate(timeout=25)
                assert p.returncode==0 and out.strip()=='PASS Swift CWS2 inherited scene worker',(p.returncode,err[:200])
            print('PASS two Swift transports + exact inherited C++ scene children, reciprocal generation P/T and server W, closed roster (no GTA)')
        finally:
            for p in peers:
                if p.poll() is None:p.kill();p.wait(timeout=5)
            for auth in logins:shared.api(ctx,ap,'/v1/logout',{},auth['token'])

if __name__=='__main__':main()
