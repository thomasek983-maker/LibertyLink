#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Real Node/Go private-stage QA via two independent loopback TCP forwards.

This exercises the same byte-forwarding topology as two SSH local forwards,
not an actual SSH daemon, public VPS, GTA game or native world. An optional
managed client and Apple Swift peer are real separately compiled executables.
"""
import argparse, contextlib, hashlib, http.client, importlib.util, json, os, queue
from pathlib import Path
import secrets, select, socket, socketserver, ssl, struct, subprocess, sys, tempfile, threading, time
HERE=Path(__file__).resolve().parent
spec=importlib.util.spec_from_file_location('private_stage',HERE/'private-stage.py');module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
from verify_domain import exact, command, closed, SCOPE
HOST=module.HOST
class Forward(socketserver.ThreadingTCPServer):
    def handle_error(self,*_):pass
    daemon_threads=True
    allow_reuse_address=True
class Handler(socketserver.BaseRequestHandler):
    def handle(self):
        with socket.create_connection((HOST,self.server.target),timeout=5) as upstream:
            sockets=[self.request,upstream]
            for s in sockets:s.settimeout(8)
            while sockets:
                readable,_,_=select.select(sockets,[],[],8)
                if not readable:return
                for src in readable:
                    dest=upstream if src is self.request else self.request
                    data=src.recv(65536)
                    if not data:
                        sockets.remove(src)
                        try:dest.shutdown(socket.SHUT_WR)
                        except OSError:pass
                    else:dest.sendall(data)
def forward(stack,target):
    server=Forward((HOST,0),Handler);server.target=target
    thread=threading.Thread(target=server.serve_forever,daemon=True);thread.start()
    def stop():server.shutdown();server.server_close();thread.join(timeout=3)
    stack.callback(stop);return server.server_address[1]
def api(ctx,port,path,body=None,bearer=None,expected=200):
    with contextlib.closing(http.client.HTTPSConnection(HOST,port,context=ctx,timeout=5)) as c:
        h={'Accept':'application/json'}
        if bearer:h['Authorization']='Bearer '+bearer
        if body is not None:h['Content-Type']='application/json'
        c.request('GET' if body is None else 'POST',path,json.dumps(body) if body is not None else None,h)
        r=c.getresponse();data=r.read(65537);assert r.status==expected,(path,r.status,expected)
        return json.loads(data) if r.headers.get('Content-Type','').startswith('application/json') else None

def join(stack,ctx,api_port,relay_port,token,previous=None):
    s=stack.enter_context(ctx.wrap_socket(socket.create_connection((HOST,relay_port),timeout=5),server_hostname=HOST))
    assert s.version()=='TLSv1.3' and exact(s,4)==b'LCT1';challenge=exact(s,43).decode()
    ticket=api(ctx,api_port,'/v1/entry',dict(SCOPE,challenge=challenge,previous=previous),token)['ticket']
    s.sendall((('r' if previous else 'j')+(previous or '')+ticket).encode())
    assert exact(s,1)==b'B';return s,exact(s,24),exact(s,43).decode()
def pose(s,seq,x):
    s.sendall(b'P'+struct.pack('!Ifff',seq,x,0.,0.));header=exact(s,2);assert header[0]==ord('T') and header[1]<=3
    return {row[:24]:struct.unpack('!Ifff',row[24:]) for row in [exact(s,40) for _ in range(header[1])]}
def child(stack,argv,stdin,expected):
    p=subprocess.Popen(argv,stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE,encoding='utf-8',env=dict(os.environ,DOTNET_CLI_TELEMETRY_OPTOUT='1'))
    def stop():
        if p.poll() is None:p.terminate()
        try:p.wait(timeout=3)
        except subprocess.TimeoutExpired:p.kill();p.wait(timeout=3)
        for f in (p.stdin,p.stdout,p.stderr):f.close()
    stack.callback(stop)
    p.stdin.write(stdin);p.stdin.flush()
    q=queue.Queue()
    def read():
        for line in p.stdout:q.put(line.strip())
        q.put(None)
    threading.Thread(target=read,daemon=True).start()
    def get():
        result=q.get(timeout=18)
        assert result is not None,'native stage fixture ended: '+(p.stderr.read(1024) if p.poll()!=None else '')
        return result
    first=get();assert first.startswith(expected),first
    def send(cmd):p.stdin.write(cmd+'\n');p.stdin.flush();return get()
    return send

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('go',type=Path);parser.add_argument('--managed',type=Path);parser.add_argument('--swift',type=Path);args=parser.parse_args()
    api_port=module.free_port();relay_port=module.free_port()
    while api_port==relay_port:relay_port=module.free_port()
    with module.stage(args.go.resolve(strict=True),api_port,relay_port) as stage,contextlib.ExitStack() as stack:
        a=forward(stack,api_port);b=forward(stack,relay_port)
        ctx=ssl.create_default_context(cafile=str(stage['pem']));ctx.minimum_version=ssl.TLSVersion.TLSv1_3
        assert api(ctx,a,'/health')['registrationOpen'] is True
        listing=api(ctx,a,'/v1/servers')['servers'][0];assert not listing['online'] and not listing['joinable']
        api(ctx,a,'/v1/admin/settings',expected=404);api(ctx,a,'/internal/v1/check',{},expected=404)
        try:api(ssl.create_default_context(),a,'/health')
        except ssl.SSLError:pass
        else:raise AssertionError('untrusted private cert accepted')
        # Ordinary account registration and actual TLS admission through separate forwarding sockets.
        first=api(ctx,a,'/v1/accounts',{'username':'stage-python','password':secrets.token_urlsafe(24)},expected=201)
        second=api(ctx,a,'/v1/accounts',{'username':'stage-peer','password':secrets.token_urlsafe(24)},expected=201)
        one,key1,bind1=join(stack,ctx,a,b,first['token']);two,key2,_=join(stack,ctx,a,b,second['token']);assert key1!=key2 and key1[:16]==key2[:16]
        assert pose(one,1,1)=={}
        assert pose(two,1,2)=={key1:(1,1.,0.,0.)}
        time.sleep(.16);assert pose(one,2,1)=={key2:(1,2.,0.,0.)}
        p=command(one,1);assert p['nativeEffects'] is False
        assert command(one,9,status=503) is None
        closed(two,b'Q');closed(one,b'Q');time.sleep(.25)
        if args.managed:
            with tempfile.TemporaryDirectory(prefix='ll-stage-wrong-') as wrong:
                wrong=Path(wrong);bad=wrong/'wrong.der';pem=wrong/'wrong.pem';key=wrong/'wrong.key'
                subprocess.run(['openssl','req','-x509','-newkey','rsa:2048','-nodes','-subj','/CN=wrong stage','-addext','subjectAltName=IP:127.0.0.1','-days','1','-keyout',str(key),'-out',str(pem)],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,timeout=20)
                subprocess.run(['openssl','x509','-in',str(pem),'-outform','DER','-out',str(bad)],check=True)
                for der,sha in ((stage['der'],'00'*32),(bad,hashlib.sha256(bad.read_bytes()).hexdigest())):
                    attempt=subprocess.run(['dotnet',str(args.managed.resolve()),str(a),str(b),str(der),sha],input='',text=True,capture_output=True,timeout=20)
                    assert attempt.returncode==2 and 'READY' not in attempt.stdout,'managed wrong certificate/digest accepted'
                print('PASS managed wrong digest and separately pinned wrong certificate refusal')
            creds='stage-managed\n'+secrets.token_urlsafe(24)+'\n'
            send=child(stack,['dotnet',str(args.managed.resolve()),str(a),str(b),str(stage['der']),stage['sha256']],creds,'READY')
            observer,observer_key,_=join(stack,ctx,a,b,first['token']);pose(observer,1,7)
            assert send('POSE')=='PEERS 1';time.sleep(.16)
            seen=pose(observer,2,7);assert len(seen)==1 and observer_key not in seen and next(iter(seen.values()))==(1,1.,2.,3.)
            assert send('PROFILE')=='PROFILE DISABLED';assert send('PROPERTIES')=='PROPERTIES VIRTUAL';assert send('QUIT')=='QUIT'
            closed(observer,b'Q');time.sleep(.20)
            print('PASS actual C# pinned TLS, registration, generation admission, activities disabled, virtual property state and logout via forwarding')
        if args.swift:
            mac=api(ctx,a,'/v1/accounts',{'username':'stage-swift','password':secrets.token_urlsafe(24)},expected=201)
            send=child(stack,[str(args.swift.resolve()),str(a),str(b),str(stage['pem']),str(stage['der'])],mac['account']['id']+'\n'+mac['token']+'\n','READY ')
            observer,observer_key,_=join(stack,ctx,a,b,second['token']);pose(observer,1,8)
            assert send('POSE 1 2 3').startswith('SAMPLES 1 ');time.sleep(.16)
            seen=pose(observer,2,8);assert len(seen)==1 and observer_key not in seen and next(iter(seen.values()))==(1,1.,2.,3.)
            assert send('PROFILE')=='PROFILE 503 0 0';assert send('QUIT')=='QUIT'
            closed(observer,b'Q')
            print('PASS actual Swift pinned TLS and activities disabled via forwarding')
        print('PASS actual isolated Node + Go, TLS forwarding, two distinct authenticated peers, denied internal/admin routes, virtual-only state and no rewards')
if __name__=='__main__':main()
