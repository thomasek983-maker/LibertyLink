#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Actual disposable C++/managed PID-pinned Unix socket -> generation TLS tests.
Does not claim Windows pipe identity or real GTA/native acceptance.
"""
import contextlib
import os
from pathlib import Path
import secrets
import subprocess
import tempfile
import sys
from verify_domain import ROOT, ISSUER, free_port, start
if not __debug__ or not (len(sys.argv)==4 or len(sys.argv)==5 and sys.argv[4]=="--tcp") or not sys.platform.startswith("linux"):
    raise RuntimeError("Run assertions-enabled: verify-native-domain-ipc.py <lct1> <fixture.dll> <native-child> [--tcp]")
with tempfile.TemporaryDirectory(prefix="llcid2-") as work, contextlib.ExitStack() as stack:
    tmp=Path(work);cert=tmp/"cert.pem";key=tmp/"key.pem"
    subprocess.run(["openssl","req","-x509","-newkey","rsa:2048","-nodes","-subj","/CN=fixture",
         "-addext","subjectAltName=IP:127.0.0.1","-days","1","-keyout",key,"-out",cert],
        check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    api,port=free_port(),free_port()
    while port==api:port=free_port()
    env=dict(PATH=os.environ["PATH"],LL_COMMUNITY_ENTRY_KEY=secrets.token_urlsafe(32),
        LL_COMMUNITY_DOMAIN_KEY=secrets.token_urlsafe(32),LL_COMMUNITY_ADMIN_KEY=secrets.token_urlsafe(32),
        FIXTURE_DB=str(tmp/"fixture.sqlite"),FIXTURE_NATIVE="1",FIXTURE_API=str(api))
    start(stack,["node","--input-type=module","-e",ISSUER],env,cwd=ROOT.parent)
    start(stack,[sys.argv[1],"-api",str(api),"-port",str(port),"-cert",str(cert),"-key",str(key),"-domain"],env)
    # Only the managed process gets test trust. No credentials are needed from
    # this Python parent, it registers independent disposable accounts itself.
    # The actual native child receives only routing args and no environment.
    dotnetenv=dict(PATH=os.environ["PATH"],SSL_CERT_FILE=str(cert),
        DOTNET_CLI_TELEMETRY_OPTOUT="1",DOTNET_SKIP_FIRST_TIME_EXPERIENCE="1")
    subprocess.run(["dotnet",sys.argv[2],str(api),str(port),sys.argv[3],work]+sys.argv[4:],
        env=dotnetenv,check=True,timeout=110)
