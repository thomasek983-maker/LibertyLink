#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Disposable C++/managed IPC -> generation TLS tests.
Linux uses verified Unix peer credentials (or explicit TCP fixture).
Windows named-pipe test is restricted to ephemeral GitHub-hosted runners.
No GTA or normal user certificate stores/accounts are touched.
"""
import contextlib
import os
from pathlib import Path
import secrets
import socket
import subprocess
import tempfile
import sys
import time
from verify_domain import ROOT, ISSUER, free_port

mode=sys.argv[4] if len(sys.argv)==5 else ''
windows=sys.platform=='win32' and mode=='--windows-pipe'
linux=sys.platform.startswith('linux') and mode in ('','--tcp')
if not __debug__ or len(sys.argv) not in (4,5) or not (windows or linux):
    raise RuntimeError('Run assertions-enabled: verify-native-domain-ipc.py <lct1> <fixture.dll> <native-child> [--tcp|--windows-pipe]')
if windows and (os.environ.get('GITHUB_ACTIONS')!='true' or os.environ.get('RUNNER_ENVIRONMENT')!='github-hosted'):
    raise RuntimeError('Windows certificate fixture requires an ephemeral GitHub-hosted runner')

# Only normal runtime paths and platform necessities are inherited. Fixture keys
# go to Node and Go only; the native child gets neither credentials nor trust keys.
keys=('PATH','SystemRoot','SYSTEMROOT','windir','WINDIR','TEMP','TMP','COMSPEC',
      'PATHEXT','USERPROFILE','LOCALAPPDATA','APPDATA','HOMEDRIVE','HOMEPATH')
baseenv={k:os.environ[k] for k in keys if k in os.environ}

def start_port(stack,args,env,port,cwd=None):
    p=subprocess.Popen([str(x) for x in args],env=env,cwd=cwd,stdout=subprocess.DEVNULL)
    stack.callback(p.wait,timeout=5)
    stack.callback(p.terminate)
    for _ in range(160):
        if p.poll() is not None:raise RuntimeError('Disposable service stopped')
        try:
            with socket.create_connection(('127.0.0.1',port),timeout=.2):return p
        except OSError:time.sleep(.05)
    raise RuntimeError('Disposable service not ready')

# The managed shared-generation domain deadline is intentionally 500ms.
# Windows hosted storage can stall an otherwise valid SQLite transaction.
# First require the real file-backed relay/issuer persistence and restart
# suite; then isolate the PID-bound timing/identity fixture from disk flushes.
# No retry, deadline or production durability setting is changed.
if windows:
    subprocess.run([sys.executable,str(ROOT/'verify_domain.py'),sys.argv[1]],
                   env=baseenv,check=True,timeout=180)
    print('PASS mandatory file-backed TLS domain before PID-bound memory fixture',flush=True)

with tempfile.TemporaryDirectory(prefix='llcid2-') as work, contextlib.ExitStack() as stack:
    tmp=Path(work);cert=tmp/'cert.pem';key=tmp/'key.pem'
    subprocess.run(['openssl','req','-x509','-newkey','rsa:2048','-nodes','-subj','/CN=fixture',
         '-addext','subjectAltName=IP:127.0.0.1','-days','1','-keyout',str(key),'-out',str(cert)],
        check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    if windows:
        line=subprocess.check_output(['openssl','x509','-in',str(cert),'-noout','-fingerprint','-sha1'],text=True).strip()
        fingerprint=line.split('=',1)[1].replace(':','')
        assert len(fingerprint)==40 and all(c in '0123456789ABCDEFabcdef' for c in fingerprint)
        # Same isolated trust path as the existing hosted Windows TLS fixture.
        # Register cleanup before installing, and refuse any normal workstation.
        stack.callback(subprocess.run,['certutil','-delstore','Root',fingerprint],check=True,
                       stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        subprocess.run(['certutil','-f','-addstore','Root',str(cert)],check=True,
                       stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    api,port=free_port(),free_port()
    while port==api:port=free_port()
    env=dict(baseenv,LL_COMMUNITY_ENTRY_KEY=secrets.token_urlsafe(32),
        LL_COMMUNITY_DOMAIN_KEY=secrets.token_urlsafe(32),LL_COMMUNITY_ADMIN_KEY=secrets.token_urlsafe(32),
        FIXTURE_DB=':memory:' if windows else str(tmp/'fixture.sqlite'),FIXTURE_NATIVE='1',FIXTURE_API=str(api))
    start_port(stack,['node','--input-type=module','-e',ISSUER],env,api,cwd=ROOT.parent)
    start_port(stack,[sys.argv[1],'-api',str(api),'-port',str(port),'-cert',cert,'-key',key,'-domain'],env,port)
    dotnetenv=dict(baseenv,SSL_CERT_FILE=str(cert),DOTNET_CLI_TELEMETRY_OPTOUT='1',DOTNET_SKIP_FIRST_TIME_EXPERIENCE='1')
    subprocess.run(['dotnet',sys.argv[2],str(api),str(port),sys.argv[3],work]+([mode] if mode else []),
        env=dotnetenv,check=True,timeout=110)
