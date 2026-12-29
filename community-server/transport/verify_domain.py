#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Actual loopback LCT1/TLS + Node Entry and domain service integration.
Only disposable generated credentials and temporary database, never live service.
"""
import contextlib
import http.client
import json
import os
from pathlib import Path
import secrets
import queue
import socket
import ssl
import struct
import subprocess
import sys
import tempfile
import threading
import time

if not __debug__:
    raise RuntimeError("Run with assertions enabled")
HOST = "127.0.0.1"
ROOT = Path(__file__).resolve().parent
SCOPE = dict(version=1, server="official-community", context="Community", mode="Freeroam")
ISSUER = """
import { createCommunity } from './server.mjs';
const catalog = {apartments:[{id:'unit-a',label:'Fixture apartment A'},{id:'unit-b',label:'Fixture apartment B'}],
 garages:[{id:'garage-a', label:'Fixture garage A',capacity:2},{id:'garage-b',label:'Fixture garage B',capacity:2}],vehicleModels:[]};
const routes = [{id:'test-taxi',kind:'Taxi',checkpoints:[[0,0,0],[60,0,0]],radiusM:5,timeLimitMs:30000,points:25}];
const domainConfig = {key:process.env.LL_COMMUNITY_DOMAIN_KEY,catalog,routes,verifiedNativeAdapter:process.env.FIXTURE_NATIVE==='1'};
const server=createCommunity({database:process.env.FIXTURE_DB,adminKey:process.env.LL_COMMUNITY_ADMIN_KEY,
 entryKey:process.env.LL_COMMUNITY_ENTRY_KEY,domainConfig});
// Deliberately drop one committed transfer's HTTP receipt, only in the
// independently enabled disposable fixture. The action has already returned
// from its SQLite transaction when this response body is produced.
if(process.env.FIXTURE_LOST_TRANSFER==='1'){
 let dropped=false;
 server.prependListener('request',(req,res)=>{
   if(req.url!=='/internal/v1/domain')return;
   const end=res.end;
   res.end=function(body,...args){
     if(!dropped && res.statusCode===200 && typeof body==='string'){
       let value;try{value=JSON.parse(body);}catch{}
       if(value?.revision===4 && value?.garage?.id==='garage-a' && value?.nativeEffects===false){
         dropped=true;res.destroy();return res;
       }
     }
     return end.call(this,body,...args);
   };
 });
}
server.listen(Number(process.env.FIXTURE_API),'127.0.0.1',()=>console.log('fixture ready'));
"""

def free_port():
    with socket.socket() as s:
        s.bind((HOST,0))
        return s.getsockname()[1]

def start(stack,args,env,cwd=None):
    p=subprocess.Popen(args,env=env,cwd=cwd,stdout=subprocess.PIPE)
    stack.callback(p.wait,timeout=5)
    stack.callback(p.terminate)
    # Windows select() cannot wait on subprocess pipes. Read the one
    # readiness line in a daemon thread; preserve the bounded readiness gate.
    lines=queue.Queue(maxsize=1)
    threading.Thread(target=lambda:lines.put(p.stdout.readline()),daemon=True).start()
    try:line=lines.get(timeout=10)
    except queue.Empty:raise RuntimeError('fixture startup timeout') from None
    if not line or p.poll() is not None:raise RuntimeError('fixture process stopped')
    assert b'fixture ready' in line or b'loopback' in line,line
    return p

def post(api,path,payload,token=None,status=200):
    c=http.client.HTTPConnection(HOST,api,timeout=5)
    try:
        h={"Content-Type":"application/json"}
        if token:h["Authorization"]="Bearer "+token
        c.request("POST",path,json.dumps(payload),h)
        r=c.getresponse()
        assert r.status==status,(path,r.status,status)
        return json.loads(r.read())
    finally:c.close()

def exact(s,n):
    b=b""
    while len(b)<n:
        chunk=s.recv(n-len(b))
        assert chunk,"unexpected EOF"
        b+=chunk
    return b

def closed(s,payload=b""):
    try:
        if payload:s.sendall(payload)
        assert s.recv(1)==b""
    except (BrokenPipeError,ConnectionResetError,ssl.SSLEOFError):pass

def join(stack,ctx,api,port,token,previous=None,legacy=False):
    raw=stack.enter_context(socket.create_connection((HOST,port),timeout=6))
    s=stack.enter_context(ctx.wrap_socket(raw,server_hostname=HOST))
    assert s.version()=="TLSv1.3" and exact(s,4)==b"LCT1"
    challenge=exact(s,43).decode()
    ticket=post(api,"/v1/entry",dict(SCOPE,challenge=challenge,previous=previous),token)["ticket"]
    code=("R" if previous else "J") if legacy else ("r" if previous else "j")
    s.sendall((code+(previous or "")+ticket).encode())
    assert exact(s,1)==(b"A" if legacy else b"B")
    key=exact(s,1 if legacy else 24)
    return s,key,exact(s,43).decode()

def frame(action,tail=b""):
    b=bytes([action])+tail
    return b"D"+struct.pack("!H",len(b))+b

def command(s,action,tail=b"",status=200):
    # The transport independently enforces this budget in monotonic time.
    time.sleep(.28)
    s.sendall(frame(action,tail))
    assert exact(s,1)==b"d"
    code,length=struct.unpack("!HI",exact(s,6))
    assert code==status,(action,code,status)
    assert length<=256*1024
    if status!=200:
        assert length==0,"service errors must not leak"
        return None
    return json.loads(exact(s,length))

def claim(s,action,revision,id,status=200):
    return command(s,action,struct.pack("!Q",revision)+id.encode(),status)

def transfer(s,revision,ownership,target,status=200):
    return command(s,12,struct.pack("!Q",revision)+ownership.encode()+target.encode(),status)


def pose(s,n,x,y,z):
    s.sendall(b"P"+struct.pack("!Ifff",n,x,y,z))
    assert exact(s,1)==b"T"
    count=exact(s,1)[0]
    assert count<=3
    exact(s,count*40)

def main():
    executable=sys.argv[1:] or ["./community-transport"]
    with tempfile.TemporaryDirectory() as work:
        tmp=Path(work); cert=tmp/'cert.pem';key=tmp/'key.pem'
        subprocess.run(["openssl","req","-x509","-newkey","rsa:2048","-nodes","-subj","/CN=fixture",
                        "-addext","subjectAltName=IP:127.0.0.1","-days","1","-keyout",key,"-out",cert],
                       check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        ctx=ssl.create_default_context(cafile=str(cert))
        secret=secrets.token_urlsafe(32);domain=secrets.token_urlsafe(32);admin=secrets.token_urlsafe(32)
        keys=("PATH","SystemRoot","SYSTEMROOT","windir","WINDIR","TEMP","TMP","COMSPEC",
              "PATHEXT","USERPROFILE","LOCALAPPDATA","APPDATA","HOMEDRIVE","HOMEPATH")
        baseenv={k:os.environ[k] for k in keys if k in os.environ}
        env=dict(baseenv,LL_COMMUNITY_ENTRY_KEY=secret,LL_COMMUNITY_DOMAIN_KEY=domain,
                 LL_COMMUNITY_ADMIN_KEY=admin,FIXTURE_DB=str(tmp/'fixture.sqlite'),FIXTURE_NATIVE='0')
        def services(stack,enabled=True,native=False,wrong_key=False,lost_transfer=False):
            api,port=free_port(),free_port()
            while port==api:port=free_port()
            start(stack,["node","--input-type=module","-e",ISSUER],
                  dict(env,FIXTURE_API=str(api),FIXTURE_NATIVE='1' if native else '0',FIXTURE_LOST_TRANSFER='1' if lost_transfer else '0'),cwd=ROOT.parent)
            args=executable+["-api",str(api),"-port",str(port),"-cert",str(cert),"-key",str(key)]
            # Explicit opt-in with missing/same entry key refuses startup.
            for bad in ("",secret):
                p=subprocess.run(args+["-domain"],env=dict(env,LL_COMMUNITY_DOMAIN_KEY=bad),
                     capture_output=True,timeout=5)
                assert p.returncode==2
                assert bad=="" or bad.encode() not in p.stderr
            start(stack,args+(["-domain"] if enabled else []),
                  dict(env,LL_COMMUNITY_DOMAIN_KEY=secrets.token_urlsafe(32) if wrong_key else domain))
            return api,port
        password=secrets.token_urlsafe(24)
        with contextlib.ExitStack() as stack:
            api,port=services(stack,enabled=False)
            a=post(api,"/v1/accounts",dict(username="fixture-a",password=password),status=201)["token"]
            s,_,_=join(stack,ctx,api,port,a)
            command(s,1,status=503)  # key present alone doesn't opt in
            closed(s,b"Q")
        with contextlib.ExitStack() as stack:
            api,port=services(stack,wrong_key=True)
            a=post(api,"/v1/login",dict(username="fixture-a",password=password))["token"]
            s,_,_=join(stack,ctx,api,port,a)
            command(s,1,status=403)
            closed(s,b"Q")
        with contextlib.ExitStack() as stack:
            api,port=services(stack,lost_transfer=True)
            a=post(api,"/v1/login",dict(username="fixture-a",password=password))["token"]
            b=post(api,"/v1/accounts",dict(username="fixture-b",password=password),status=201)["token"]
            left,first,prior=join(stack,ctx,api,port,a)
            right,second,_=join(stack,ctx,api,port,b)
            assert first!=second and first[:16]==second[:16]
            assert command(left,1)=={"revision":0,"apartment":None,"garage":None,"vehicles":[],"nativeEffects":False}
            catalog=command(left,2)
            assert all(x["available"] for x in catalog["apartments"]+catalog["garages"])
            owned=claim(left,3,0,"unit-a")
            apartment=owned["apartment"]["ownershipId"];assert owned["revision"]==1 and not owned["nativeEffects"]
            assert command(right,1)["apartment"] is None
            claim(right,3,0,"unit-a",409)
            claim(right,5,0,apartment,403)  # foreign ownership token never authorizes
            assert claim(right,3,0,"unit-b")["revision"]==1
            owned=claim(left,4,1,"garage-a");garage=owned["garage"]["ownershipId"]
            assert owned["revision"]==2
            claim(left,6,1,garage,409) # stale revision rejected
            claim(right,6,1,garage,403) # cross-account garage release denied
            claim(right,4,1,"garage-a",409)
            occupied=claim(right,4,1,"garage-b")
            transfer(left,2,garage,"garage-b",409)
            transfer(right,2,garage,"garage-a",403)
            transfer(left,1,garage,"garage-b",409)
            transfer(left,2,garage,"garage-a",409)
            command(left,12,struct.pack("!Q",2)+garage.encode()+b"../garage",400)
            command(left,12,struct.pack("!Q",2)+garage.encode(),400)
            command(left,12,struct.pack("!Q",2)+b"A"*32+b"garage-b",400)
            command(left,4,struct.pack("!Q",2)+b"x"*49,400) # old opcode retains its ID bound
            assert command(left,1)==owned
            claim(right,6,2,occupied["garage"]["ownershipId"])
            moved=transfer(left,2,garage,"garage-b")
            assert moved["revision"]==3 and moved["garage"]["id"]=="garage-b"
            assert moved["garage"]["ownershipId"]!=garage and moved["vehicles"]==owned["vehicles"]
            assert moved["apartment"]==owned["apartment"] and not moved["nativeEffects"]
            transfer(left,2,garage,"garage-a",409)
            transfer(left,3,garage,"garage-a",403)
            # Real Node commit -> deliberately lost issuer HTTP receipt -> Go
            # returns no success. Reconnect and read, never repeat the mutation.
            moved_token=moved["garage"]["ownershipId"]
            transfer(left,3,moved_token,"garage-a",503)
            next_socket,new_generation,next_binding=join(stack,ctx,api,port,a,prior)
            closed(left)
            left=next_socket;first=new_generation;prior=next_binding
            owned=command(left,1);garage=owned["garage"]["ownershipId"]
            assert owned["revision"]==4 and owned["garage"]["id"]=="garage-a" and garage!=moved_token
            assert owned["vehicles"]==moved["vehicles"] and owned["apartment"]==moved["apartment"]
            transfer(left,3,moved_token,"garage-b",409)
            command(left,1,b'forged-account-id',400)
            command(left,13,status=400) # still no observe/award/native/privilege opcodes
            command(left,7,status=503);command(left,10,b"test-taxi",503)
            # Reconnect rotates the seat generation; old socket cannot issue domain commands.
            new,rotated,new_binding=join(stack,ctx,api,port,a,prior)
            assert new_binding!=prior and rotated[:16]==first[:16] and rotated!=first
            closed(left) # former socket must be closed before any domain command
            account = post(api,"/v1/entry",dict(SCOPE,challenge=secrets.token_urlsafe(32),previous=prior),a,status=403)
            assert "error" in account
            assert command(new,1)==owned
            # A rapid command is a protocol violation and closes the socket
            # without forwarding another request to the issuer.
            closed(new,frame(1))
            newer,_,_=join(stack,ctx,api,port,a,new_binding)
            assert command(newer,1)==owned
            post(api,"/v1/logout",{},a)
            time.sleep(.28) # must fail issuer revocation, not command interval
            closed(newer,frame(1))
            closed(right,b"Q")
            # Legacy peers never get domain access.
            b=post(api,"/v1/login",dict(username="fixture-b",password=password))["token"]
            old,_,_=join(stack,ctx,api,port,b,legacy=True)
            closed(old,frame(1))
        # Same disposable SQLite file, freshly created issuer/transport.
        # This pass enables only the fixture's independent synthetic native
        # adapter to inspect the empty reward ledger; raw P is NOT evidence.
        with contextlib.ExitStack() as stack:
            api,port=services(stack,native=True)
            a=post(api,"/v1/login",dict(username="fixture-a",password=password))["token"]
            s,_,_=join(stack,ctx,api,port,a)
            assert command(s,1)==owned
            assert command(s,7)[0]["id"]=="test-taxi"
            pose(s,1,0.,0.,0.)
            command(s,10,b"test-taxi",409)
            time.sleep(.13);pose(s,2,1.,0.,0.)
            assert command(s,9)=={"points":0,"completions":0,"best":[]}
            assert command(s,8)=={"active":None,"lastResult":None}
            assert command(s,11)=={"active":None,"lastResult":None}
            assert claim(s,6,4,garage)["revision"]==5
            after=claim(s,5,5,apartment)
            assert after["revision"]==6 and after["apartment"] is None and after["garage"] is None
            closed(s,b"D\xff\xff")  # bounded frame length
        print("PASS real TLS domain: opt-in, separate key, virtual claims and transfers, lost committed receipt, isolation, revision, reconnect/revoke, persistence, no sample rewards")
if __name__=="__main__":main()
