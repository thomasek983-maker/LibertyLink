#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Disposable simultaneous real managed/Swift B/T transport acceptance.
Linux Swift uses the fixture-only verified OpenSSL TLS channel; this is not
Windows/macOS process/game/device verification. All endpoints are loopback.
"""
import contextlib
import importlib.util
import os
from pathlib import Path
import secrets
import select
import socket
import ssl
import subprocess
import sys
import tempfile
import threading
import time
import http.server
import http.client
import re
from verify_domain import HOST, ROOT, ISSUER, free_port, start, post, join, command, closed

# Reuse the existing exact temporary HTTPS edge and certificate setup.
spec=importlib.util.spec_from_file_location("mac_fixture_edge",ROOT/"verify-macos-swift-domain.py")
edge_module=importlib.util.module_from_spec(spec)
spec.loader.exec_module(edge_module)

class CrossProxy(edge_module.Proxy):
    # Swift writes fixed Content-Length; HttpClient may use chunked framing.
    # Accept both bounded, unambiguous bodies for only these fixture routes.
    def setup(self):
        super().setup();self.connection.settimeout(5)
    def exchange(self):
        if (self.command,self.path) not in (("GET","/v1/me"),("POST","/v1/entry")):
            self.send_error(404);return
        auth=self.headers.get_all("Authorization",[])
        if len(auth)!=1 or not re.fullmatch(r"Bearer [A-Za-z0-9_-]{43}",auth[0]):
            self.send_error(403);return
        lengths=self.headers.get_all("Content-Length",[])
        transfer=self.headers.get_all("Transfer-Encoding",[])
        try:
            if transfer:
                if len(transfer)!=1 or transfer[0].lower()!="chunked" or lengths or self.command!="POST":
                    raise ValueError("ambiguous framing")
                payload=bytearray()
                while True:
                    header=self.rfile.readline(32)
                    if not re.fullmatch(rb"[0-9a-fA-F]{1,8}\r\n",header):
                        raise ValueError("chunk framing")
                    size=int(header,16)
                    if len(payload)+size>4096:
                        raise ValueError("body limit")
                    if not size:
                        if self.rfile.read(2)!=b"\r\n":
                            raise ValueError("trailer")
                        break
                    chunk=self.rfile.read(size)
                    if len(chunk)!=size or self.rfile.read(2)!=b"\r\n":
                        raise ValueError("short chunk")
                    payload.extend(chunk)
                body=bytes(payload)
            else:
                if len(lengths)>1 or (lengths and not re.fullmatch(r"[0-9]{1,4}",lengths[0])):
                    raise ValueError("length framing")
                size=int(lengths[0]) if lengths else 0
                if size>4096 or (self.command=="GET" and size):
                    raise ValueError("body limit")
                body=self.rfile.read(size)
                if len(body)!=size:raise ValueError("short body")
        except (ValueError,OSError):
            self.send_error(400);return
        if self.command=="POST" and not body:
            self.send_error(400);return
        with contextlib.closing(http.client.HTTPConnection(HOST,self.server.issuer,timeout=5)) as client:
            client.request(self.command,self.path,body if body else None,
                {"Authorization":auth[0],"Content-Type":"application/json"})
            response=client.getresponse()
            data=response.read(4097)
            if len(data)>4096:
                self.send_error(503);return
            self.send_response(response.status)
            self.send_header("Content-Type","application/json")
            self.send_header("Content-Length",str(len(data)))
            self.send_header("Connection","close")
            self.end_headers();self.wfile.write(data)
            self.close_connection=True

class Peer:
    def __init__(self,stack,args,env,credentials):
        self.proc=subprocess.Popen(args,env=env,stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
        self.buf=bytearray();self.secrets=[s.encode() for s in credentials]
        self.last_pose=0.;self.last_domain=0.;self.sequence=0;self.key=None
        stack.callback(self.cleanup)
        self.proc.stdin.write(("\n".join(credentials)+"\n").encode());self.proc.stdin.flush()
        self.ready(self.read())
    def cleanup(self):
        if self.proc.poll() is None:
            self.proc.terminate()
            try:self.proc.wait(timeout=3)
            except subprocess.TimeoutExpired:self.proc.kill();self.proc.wait(timeout=3)
        for f in (self.proc.stdin,self.proc.stdout,self.proc.stderr):
            if f:f.close()
    def read(self):
        deadline=time.monotonic()+12
        while b"\n" not in self.buf:
            remaining=deadline-time.monotonic()
            assert remaining>0,"fixture response timeout"
            assert select.select([self.proc.stdout],[],[],remaining)[0],"fixture response timeout"
            chunk=os.read(self.proc.stdout.fileno(),4096)
            if not chunk:
                self.proc.wait(timeout=3)
                err=self.proc.stderr.read(4097)
                assert len(err)<=4096 and all(s not in err for s in self.secrets),"fixture stderr must remain bounded and private"
                raise AssertionError("fixture ended without response; "+err.decode("utf-8",errors="replace"))
            self.buf.extend(chunk)
            assert len(self.buf)<=8192,"fixture response exceeds bound"
        line,_,tail=self.buf.partition(b"\n");self.buf=bytearray(tail)
        assert all(s not in line for s in self.secrets),"fixture must not disclose credentials"
        return line.decode("ascii").split()
    def request(self,command_line):
        assert self.proc.poll() is None,"fixture stopped"
        self.proc.stdin.write((command_line+"\n").encode("ascii"));self.proc.stdin.flush()
        return self.read()
    def ready(self,r):
        assert len(r)==3 and r[0]=="READY","expected generation admission"
        raw=bytes.fromhex(r[1]);gen=int(r[2])
        assert len(raw)==16 and any(raw) and gen>0
        self.key=(r[1],gen);self.sequence=0;self.last_pose=0
        return self.key
    def pose(self,x):
        wait=.145-(time.monotonic()-self.last_pose)
        if wait>0:time.sleep(wait)
        r=self.request(f"POSE {x} 0 0")
        assert len(r)>=2 and r[0]=="SAMPLES","expected real T"
        count=int(r[1]);assert 0<=count<=3 and len(r)==2+count*6
        rows={}
        for n in range(count):
            epoch,gen,seq,x,y,z=r[2+n*6:8+n*6]
            identity=(epoch,int(gen))
            assert identity!=self.key and identity[0]==self.key[0] and identity not in rows
            rows[identity]=(int(seq),float(x),float(y),float(z))
        self.last_pose=time.monotonic();self.sequence+=1
        return rows
    def domain(self,cmd):
        wait=.31-(time.monotonic()-self.last_domain)
        if wait>0:time.sleep(wait)
        r=self.request(cmd);self.last_domain=time.monotonic();return r
    def reconnect(self):
        old=self.key
        new=self.ready(self.request("RECONNECT"))
        assert new[0]==old[0] and new[1]>old[1]
        return old,new
    def quit(self):
        assert self.request("QUIT")==["QUIT"]
        self.proc.stdin.close();assert self.proc.wait(timeout=6)==0
        err=self.proc.stderr.read(8193);assert len(err)<=8192 and all(s not in err for s in self.secrets)

def main():
    if not __debug__ or len(sys.argv)!=4 or sys.platform!="linux":
        raise SystemExit("Usage (disposable Linux): verify-cross-runtime.py <Go LCT1> <C# Fixture.dll> <Swift peer>")
    go,managed,swift=map(lambda p:str(Path(p).resolve(strict=True)),sys.argv[1:])
    with tempfile.TemporaryDirectory(prefix="ll-cross-runtime-") as work,contextlib.ExitStack() as stack:
        tmp=Path(work);cert,key,der=edge_module.cert_pair(tmp,"cross")
        ports=[]
        while len(ports)<3:
            p=free_port()
            if p not in ports:ports.append(p)
        api,relay,https=ports
        env=dict(PATH=os.environ["PATH"],LL_COMMUNITY_ENTRY_KEY=secrets.token_urlsafe(32),
            LL_COMMUNITY_DOMAIN_KEY=secrets.token_urlsafe(32),LL_COMMUNITY_ADMIN_KEY=secrets.token_urlsafe(32),
            FIXTURE_DB=str(tmp/"cross.sqlite"),FIXTURE_NATIVE="1",FIXTURE_API=str(api))
        start(stack,["node","--input-type=module","-e",ISSUER],env,cwd=ROOT.parent)
        start(stack,[go,"-api",str(api),"-port",str(relay),"-cert",str(cert),"-key",str(key),"-domain"],env)
        proxy=http.server.ThreadingHTTPServer((HOST,https),CrossProxy);proxy.issuer=api
        secure=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER);secure.minimum_version=ssl.TLSVersion.TLSv1_3
        secure.maximum_version=ssl.TLSVersion.TLSv1_3;secure.load_cert_chain(cert,key)
        proxy.socket=secure.wrap_socket(proxy.socket,server_side=True)
        thread=threading.Thread(target=proxy.serve_forever,daemon=True);thread.start()
        def stop_proxy():
            proxy.shutdown();proxy.server_close();thread.join(timeout=5)
        stack.callback(stop_proxy)
        accounts=[post(api,"/v1/accounts",{"username":name,"password":secrets.token_urlsafe(24)},status=201)
                  for name in ("cross-win","cross-mac")]
        assert accounts[0]["account"]["id"]!=accounts[1]["account"]["id"],"distinct fixture accounts"
        a,b=accounts
        managed_env=dict(PATH=os.environ["PATH"],SSL_CERT_FILE=str(cert),NO_PROXY=HOST,no_proxy=HOST,
            LL_COMMUNITY_ORIGIN=f"https://{HOST}:{https}",DOTNET_CLI_TELEMETRY_OPTOUT="1",DOTNET_SKIP_FIRST_TIME_EXPERIENCE="1")
        win=Peer(stack,["dotnet",managed,str(relay)],managed_env,[a["token"]])
        mac=Peer(stack,[swift,str(https),str(relay),str(cert),str(der)],{"PATH":os.environ["PATH"]},
            [b["account"]["id"],b["token"]])
        assert win.key[0]==mac.key[0] and win.key!=mac.key
        # The two actual runtimes observe each other's exact wire identities,
        # not an inferred reusable slot or process-local ID.
        assert win.pose(1)=={}
        assert mac.pose(7)=={win.key:(1,1.,0.,0.)}
        assert win.pose(1)=={mac.key:(1,7.,0.,0.)}
        assert mac.pose(7)=={win.key:(2,1.,0.,0.)}
        old,new=mac.reconnect()
        assert win.pose(1)=={},"old generation or stale sample survived reconnect"
        assert mac.pose(7)=={win.key:(3,1.,0.,0.)}
        assert win.pose(1)=={new:(1,7.,0.,0.)} and old!=new
        assert mac.pose(7)=={win.key:(4,1.,0.,0.)}
        def exchange(peer,cmd,expected):
            # Keep both real visual observation streams fresh while operating
            # the shared domain sequentially; never fabricate trusted evidence.
            win.pose(1);mac.pose(7)
            r=peer.domain(cmd)
            assert r==expected,(cmd,r,expected)
        exchange(win,"PROPERTIES",["PROPERTIES","200","0","-","-","0"])
        exchange(win,"CATALOG",["CATALOG","200","2","2"])
        exchange(win,"CLAIM 0 unit-a",["PROPERTIES","200","1","unit-a","-","0"])
        exchange(mac,"PROPERTIES",["PROPERTIES","200","0","-","-","0"])
        exchange(mac,"CATALOG",["CATALOG","200","2","2"])
        exchange(mac,"CLAIM 0 unit-b",["PROPERTIES","200","1","unit-b","-","0"])
        exchange(win,"PROPERTIES",["PROPERTIES","200","1","unit-a","-","0"])
        exchange(mac,"PROPERTIES",["PROPERTIES","200","1","unit-b","-","0"])
        for peer in (win,mac):
            exchange(peer,"ROUTES",["ROUTES","200","1"])
            exchange(peer,"ACTIVITY",["ACTIVITY","200","0"])
            exchange(peer,"START test-taxi",["ACTIVITY","409","0"])
            exchange(peer,"PROFILE",["PROFILE","200","0","0"])
        # The managed fixture pins its exact pipe-generation claim and cannot
        # reconnect in place. End that admission deliberately, then create a
        # fresh explicit shared session for the same authenticated account.
        old_win=win.key
        win.quit()
        assert mac.pose(7)=={},"departed managed generation survived"
        time.sleep(.25)
        win=Peer(stack,["dotnet",managed,str(relay)],managed_env,[a["token"]])
        assert win.key[0]==old_win[0] and win.key[1]>old_win[1]
        assert mac.pose(7)=={},"fresh managed admission inherited stale position"
        assert win.pose(1)=={mac.key:(mac.sequence,7.,0.,0.)}
        assert mac.pose(7)=={win.key:(1,1.,0.,0.)}
        exchange(win,"PROPERTIES",["PROPERTIES","200","1","unit-a","-","0"])
        # Swift quit is observed by the still-connected replacement managed
        # peer; neither runtime leaves a stale replica in the next snapshot.
        mac.quit();assert win.pose(1)=={}
        win.quit()
        # Verify real durable account-owned records independently through each
        # authenticated account, after both runtime processes are gone.
        time.sleep(.3)
        trust=ssl.create_default_context(cafile=str(cert))
        for created,apartment in ((a,"unit-a"),(b,"unit-b")):
            peer,_,_=join(stack,trust,api,relay,created["token"])
            stored=command(peer,1)
            assert stored["revision"]==1 and stored["apartment"]["id"]==apartment and stored["garage"] is None and stored["nativeEffects"] is False
            assert command(peer,9)=={"points":0,"completions":0,"best":[]}
            closed(peer,b"Q")
        print("PASS simultaneous C#/Swift actual B/T TLS: two account identities, reciprocal observations, generation rotation/removal, isolated durable apartments, zero raw-pose rewards")
if __name__=="__main__":main()
