#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Actual disposable Node/SQLite operator CLI fixture."""
import importlib.util
import os
from pathlib import Path
import secrets
import socket
import subprocess
import tempfile
import time

root=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('operator_cli',root/'deploy/community-ctl.py')
ctl=importlib.util.module_from_spec(spec);spec.loader.exec_module(ctl)

def refused(fn):
    try:fn()
    except ctl.ControlError:return
    raise AssertionError("Expected refusal")

with tempfile.TemporaryDirectory() as work:
    tmp=Path(work)
    with socket.socket() as sock:
        sock.bind(('127.0.0.1',0));port=sock.getsockname()[1]
    key=secrets.token_urlsafe(32)
    env=tmp/'community.env'
    env.write_text(f'LL_COMMUNITY_ADMIN_KEY={key}\nLL_COMMUNITY_PORT={port}\n',encoding='utf-8')
    env.chmod(0o600)
    assert ctl.config(env,owner_uid=os.getuid())==(key,port)
    env.chmod(0o644);refused(lambda:ctl.config(env,owner_uid=os.getuid()))
    env.chmod(0o600)
    duplicate=tmp/'duplicate'
    duplicate.write_text(f'LL_COMMUNITY_ADMIN_KEY={key}\nLL_COMMUNITY_ADMIN_KEY={key}\n');duplicate.chmod(0o600)
    refused(lambda:ctl.config(duplicate,owner_uid=os.getuid()))
    link=tmp/'link';link.symlink_to(env);refused(lambda:ctl.config(link,owner_uid=os.getuid()))
    hard=tmp/'hard';os.link(env,hard);refused(lambda:ctl.config(env,owner_uid=os.getuid()));hard.unlink()
    process=subprocess.Popen(['node',str(root/'server.mjs')],cwd=root,
        env={**{k:v for k,v in os.environ.items() if not k.startswith('LL_COMMUNITY_')},
            'LL_COMMUNITY_ADMIN_KEY':key,'LL_COMMUNITY_PORT':str(port),
            'LL_COMMUNITY_DATABASE':str(tmp/'accounts.sqlite'),'LL_TRUST_LOCAL_PROXY':'1'},
        stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    try:
        for i in range(100):
            try:before=ctl.status(key,port);break
            except ctl.ControlError:
                assert process.poll() is None
                time.sleep(.05)
        else:raise RuntimeError('Fixture did not start.')
        assert before['gameplay']=='notVerified' and before['settings']['allowRegistration'] is False
        assert before['playerCount'] is None and not before['playerAdmin'] and not before['trainer']
        after=ctl.change(key,port,{'name':'Private fixture city','description':'Disposable world','maxPlayers':3})
        assert after['settings']['maxPlayers']==3 and after['settings']['name']=='Private fixture city'
        assert after['settings']['mode']=='Freeroam' and not after['settings']['allowRegistration']
        assert ctl.change(key,port,{'allowRegistration':False})==after
        refused(lambda:ctl.change(key,port,{'allowRegistration':True}))
        refused(lambda:ctl.change(key,port,{'mode':'Story'}))
        refused(lambda:ctl.change(key,port,{'maxPlayers':5}))
        refused(lambda:ctl.change(key,port,{'admin':True}))
        refused(lambda:ctl.status('x'*43,port))
        assert ctl.status(key,port)==after
        assert key not in str(after)
        print('PASS local real Node settings, exact directory, closed registration, wrong key and unsafe config refusal')
    finally:
        process.terminate();process.wait(timeout=5)
