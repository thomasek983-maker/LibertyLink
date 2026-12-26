#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Disposable account recovery integrated with actual Go LCT1 TLS/Entry."""
import contextlib
import os
from pathlib import Path
import secrets
import socket
import ssl
import struct
import subprocess
import sys
import tempfile
import time

from verify_domain import HOST, ROOT, SCOPE, free_port, start, post, exact, join, closed

if not __debug__:
    raise RuntimeError('Run with assertions enabled')

ISSUER = """
import { createCommunity } from './server.mjs';
const server=createCommunity({database:process.env.FIXTURE_DB,adminKey:process.env.LL_COMMUNITY_ADMIN_KEY,
 entryKey:process.env.LL_COMMUNITY_ENTRY_KEY,recoveryEnabled:true});
server.listen(Number(process.env.FIXTURE_API),'127.0.0.1',()=>console.log('fixture ready'));
"""

def pose(sock, sequence, x, y):
    sock.sendall(b'P'+struct.pack('!Ifff',sequence,x,y,0.))
    assert exact(sock,1)==b'T'
    count=exact(sock,1)[0]
    assert count<=1
    result={}
    for _ in range(count):
        peer=exact(sock,24)
        assert peer not in result
        result[peer]=exact(sock,16)
    return result

def main():
    executable=sys.argv[1:] or ['./community-transport']
    with tempfile.TemporaryDirectory(prefix='ll-recovery-tls-') as temp,contextlib.ExitStack() as stack:
        work=Path(temp); cert=work/'cert.pem'; key=work/'key.pem'
        subprocess.run(['openssl','req','-x509','-newkey','rsa:2048','-nodes','-subj','/CN=fixture',
            '-addext','subjectAltName=IP:127.0.0.1','-days','1','-keyout',key,'-out',cert],
            check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        ctx=ssl.create_default_context(cafile=str(cert))
        api,port=free_port(),free_port()
        while api==port:port=free_port()
        entry,admin=(secrets.token_urlsafe(32) for _ in range(2))
        env=dict(PATH=os.environ['PATH'],LL_COMMUNITY_ENTRY_KEY=entry,LL_COMMUNITY_ADMIN_KEY=admin,
                 FIXTURE_DB=str(work/'test.sqlite'),FIXTURE_API=str(api))
        start(stack,['node','--input-type=module','-e',ISSUER],env,cwd=ROOT.parent)
        start(stack,executable+['-api',str(api),'-port',str(port),'-cert',str(cert),'-key',str(key)],env)
        original,next_pw,other=(secrets.token_urlsafe(24) for _ in range(3))
        a=post(api,'/v1/accounts',dict(username='fixture-recover',password=original),status=201)
        b=post(api,'/v1/accounts',dict(username='fixture-other',password=other),status=201)
        code=post(api,'/v1/recovery/generate',dict(currentPassword=original),a['token'])['recoveryCode']
        assert len(code)==43
        left,old,binding=join(stack,ctx,api,port,a['token'])
        right,peer,other_binding=join(stack,ctx,api,port,b['token'])
        assert old!=peer and old[:16]==peer[:16]
        scope=dict(SCOPE,accountId=a['account']['id'],binding=binding)
        prior=post(api,'/internal/v1/inspect',scope,entry)
        assert pose(left,1,1,0)=={}
        assert pose(right,1,2,10)=={old:struct.pack('!Ifff',1,1,0,0)}
        raw=stack.enter_context(socket.create_connection((HOST,port),timeout=6))
        waiting=stack.enter_context(ctx.wrap_socket(raw,server_hostname=HOST))
        assert exact(waiting,4)==b'LCT1'
        challenge=exact(waiting,43).decode()
        ticket=post(api,'/v1/entry',dict(SCOPE,challenge=challenge,previous=binding),a['token'])['ticket']
        # Password reset revokes both the active grant and the pending
        # reconnect ticket without disturbing the other account's identity.
        assert post(api,'/v1/recovery/reset',dict(username='FIXTURE-RECOVER',recoveryCode=code,newPassword=next_pw))=={'signedOut':True}
        assert post(api,'/v1/recovery/reset',dict(username='fixture-recover',recoveryCode=code,newPassword=next_pw),status=403)=={'error':'Invalid recovery credentials'}
        post(api,'/internal/v1/inspect',scope,entry,status=403)
        post(api,'/v1/entry',dict(SCOPE,challenge=secrets.token_urlsafe(32),previous=None),a['token'],401)
        closed(waiting,('r'+binding+ticket).encode())
        time.sleep(.13)
        assert pose(right,2,3,10)=={}
        closed(left)
        fresh=post(api,'/v1/login',dict(username='fixture-recover',password=next_pw))
        assert fresh['account']==a['account']
        new,rotated,new_binding=join(stack,ctx,api,port,fresh['token'])
        assert rotated[:16]==old[:16] and rotated not in (old,peer) and new_binding!=binding
        assert post(api,'/internal/v1/inspect',dict(scope,binding=new_binding),entry)['profile']==prior['profile']
        assert post(api,'/internal/v1/inspect',dict(SCOPE,accountId=b['account']['id'],binding=other_binding),entry)['accountId']==b['account']['id']
        assert pose(new,1,5,0)=={peer:struct.pack('!Ifff',2,3,10,0)}
        time.sleep(.13)
        assert pose(right,3,4,10)=={rotated:struct.pack('!Ifff',1,5,0,0)}
        closed(new,b'Q');closed(right,b'Q')
    print('PASS real TLS recovery reset: old generation/socket/ticket gone, surviving peer unchanged, same private profile on fresh admission')

if __name__=='__main__':main()
