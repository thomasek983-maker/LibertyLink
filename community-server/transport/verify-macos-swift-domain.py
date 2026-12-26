#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Disposable real HTTPS + LCT1 TLS + Swift launcher + inherited C++ CID2 child.

On macOS this exercises the Apple Network/Security channel; Linux uses a
fixture-only OpenSSL child for TLS. All credentials and certs are temporary.
No public ports, game binaries, actual saves or trust-store changes.
"""
import contextlib
import http.client
import http.server
import json
import os
from pathlib import Path
import secrets
import ssl
import subprocess
import sys
import tempfile
import threading
import time
from verify_domain import HOST, ROOT, ISSUER, free_port, start, post, join, command, closed

class Proxy(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'
    def log_message(self, *_):
        pass
    def do_GET(self):
        self.exchange()
    def do_POST(self):
        self.exchange()
    def exchange(self):
        if (self.command, self.path) not in (('GET','/v1/me'),('POST','/v1/entry')):
            self.send_error(404)
            return
        auth = self.headers.get('Authorization','')
        if len(auth) != 50 or not auth.startswith('Bearer '):
            self.send_error(403)
            return
        size = int(self.headers.get('Content-Length','0'))
        if not 0 <= size <= 4096:
            self.send_error(400)
            return
        body = self.rfile.read(size)
        client = http.client.HTTPConnection(HOST, self.server.issuer, timeout=5)
        try:
            client.request(self.command,self.path,body if size else None,
                           {'Authorization':auth,'Content-Type':'application/json'})
            upstream = client.getresponse()
            response = upstream.read(4097)
            if len(response) > 4096:
                self.send_error(503)
                return
            self.send_response(upstream.status)
            self.send_header('Content-Type','application/json')
            self.send_header('Content-Length',str(len(response)))
            self.send_header('Connection','close')
            self.end_headers()
            self.wfile.write(response)
        finally:
            client.close()
            self.close_connection = True

def cert_pair(tmp,name):
    pem, key, der = [tmp/(name+ext) for ext in ('.pem','.key','.der')]
    subprocess.run(['openssl','req','-x509','-newkey','rsa:2048','-nodes','-subj','/CN=fixture',
                    '-addext','subjectAltName=IP:127.0.0.1','-addext','basicConstraints=critical,CA:FALSE',
                    '-addext','keyUsage=critical,digitalSignature,keyEncipherment','-addext','extendedKeyUsage=serverAuth',
                    '-days','1','-keyout',key,'-out',pem],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    subprocess.run(['openssl','x509','-in',pem,'-outform','DER','-out',der],check=True)
    return pem,key,der

def main():
    if len(sys.argv)!=4:
        raise SystemExit('usage: verify-macos-swift-domain.py <Go binary> <Swift fixture> <C++ native child>')
    go,swift,child = [str(Path(p).resolve(strict=True)) for p in sys.argv[1:]]
    with tempfile.TemporaryDirectory() as work, contextlib.ExitStack() as stack:
        tmp=Path(work)
        cert,key,der=cert_pair(tmp,'test')
        wrong,_,wrong_der=cert_pair(tmp,'wrong')
        ports=[]
        while len(ports)<3:
            p=free_port()
            if p not in ports:ports.append(p)
        api,relay,https=ports
        env=dict(PATH=os.environ['PATH'],LL_COMMUNITY_ENTRY_KEY=secrets.token_urlsafe(32),
                 LL_COMMUNITY_DOMAIN_KEY=secrets.token_urlsafe(32),LL_COMMUNITY_ADMIN_KEY=secrets.token_urlsafe(32),
                 FIXTURE_DB=str(tmp/'fixture.sqlite'),FIXTURE_NATIVE='1',FIXTURE_API=str(api))
        start(stack,['node','--input-type=module','-e',ISSUER],env,cwd=ROOT.parent)
        start(stack,[go,'-cert',str(cert),'-key',str(key),'-api',str(api),'-port',str(relay),'-domain'],env)
        proxy=http.server.ThreadingHTTPServer((HOST,https),Proxy)
        proxy.issuer=api
        ssl_context=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ssl_context.minimum_version=ssl.TLSVersion.TLSv1_3
        ssl_context.maximum_version=ssl.TLSVersion.TLSv1_3
        ssl_context.load_cert_chain(cert,key)
        proxy.socket=ssl_context.wrap_socket(proxy.socket,server_side=True)
        worker=threading.Thread(target=proxy.serve_forever,daemon=True);worker.start()
        def stop_proxy():
            proxy.shutdown();proxy.server_close();worker.join(timeout=5)
        stack.callback(stop_proxy)
        created=post(api,'/v1/accounts',{'username':'swift-fixture','password':secrets.token_urlsafe(24)},status=201)
        account,token=created['account']['id'],created['token']
        def run(account_id,cert_der,pem,expect,bearer=token,rendered=False):
            # Only stdin contains the short-lived fixture account or bearer.
            result=subprocess.run([swift,str(https),str(relay),str(cert_der),str(pem),child]+(['--rendered'] if rendered else []),
                                  input=account_id+'\n'+bearer+'\n',text=True,env={'PATH':os.environ['PATH']},
                                  stdout=subprocess.PIPE,stderr=subprocess.PIPE,timeout=55)
            assert bearer not in result.stdout and bearer not in result.stderr
            if expect:
                assert result.returncode==0,(result.returncode,result.stderr)
                print(result.stdout.strip())
            else:
                assert result.returncode!=0,'unexpected admission'
        run(account,wrong_der,wrong,False)
        run('f'*32 if account!='f'*32 else 'e'*32,der,cert,False)
        # Rendered fixture uses an independent account before the normal
        # fixture retains garage-b. Every rendered virtual claim is released.
        rendered=post(api,'/v1/accounts',{'username':'swift-rendered','password':secrets.token_urlsafe(24)},status=201)
        run(rendered['account']['id'],der,cert,True,bearer=rendered['token'],rendered=True)
        run(account,der,cert,True)
        # A separate real TLS peer independently confirms exactly three durable
        # virtual mutations (claim apartment, claim and transfer garage) and that no raw position became reward evidence.
        time.sleep(.25) # server closes the socket before its best-effort issuer close call
        ctx=ssl.create_default_context(cafile=str(cert))
        s,_,_=join(stack,ctx,api,relay,token)
        stored=command(s,1)
        assert stored['revision']==3 and stored['apartment']['id']=='unit-a' and stored['garage']['id']=='garage-b' and stored['nativeEffects'] is False
        assert command(s,9)=={'points':0,'completions':0,'best':[]}
        closed(s,b'Q')
        observed,_,_=join(stack,ctx,api,relay,rendered['token'])
        latest=command(observed,1)
        assert latest['revision']==5 and latest['apartment'] is None and latest['garage'] is None
        assert command(observed,9)=={'points':0,'completions':0,'best':[]}
        closed(observed,b'Q')
        print('PASS actual Swift/C++ rendered Community menu: virtual claim, garage transfer/release, no raw-pose rewards')
        print('PASS wrong cert/account refusal, exact virtual mutation and garage transfer persistence, unchanged zero reward ledger')
if __name__=='__main__':main()
