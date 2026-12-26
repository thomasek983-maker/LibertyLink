#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Actual launcher managed D/d fixture, disposable local Node/Go and HTTPS edge.
Run on Linux with isolated SSL_CERT_FILE; no real user certificate changes.
"""
import contextlib
import http.client
import json
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import os
from pathlib import Path
import secrets
import socket
import ssl
import struct
import subprocess
import sys
import tempfile
import threading
from verify_domain import ISSUER, HOST, free_port, start, exact

ROOT = Path(__file__).resolve().parents[2]

def edge(stack, ctx, api):
    class Handler(BaseHTTPRequestHandler):
        protocol_version = 'HTTP/1.1'
        def log_message(self, *_): pass
        def do_POST(self):
            if self.path not in ('/v1/accounts','/v1/entry','/v1/logout'):
                self.send_error(404)
                return
            try:
                if self.headers.get('Transfer-Encoding','').lower() == 'chunked':
                    chunks = bytearray()
                    while True:
                        n = int(self.rfile.readline(64).strip(),16)
                        if n < 0 or len(chunks) + n > 8192: raise ValueError()
                        if n == 0:
                            if self.rfile.readline(64) != b'\r\n': raise ValueError()
                            break
                        chunks.extend(self.rfile.read(n))
                        if self.rfile.read(2) != b'\r\n': raise ValueError()
                    payload = bytes(chunks)
                else:
                    n = int(self.headers.get('Content-Length','0'))
                    if not 0 <= n <= 8192: raise ValueError()
                    payload = self.rfile.read(n)
            except (ValueError,OSError):
                self.send_error(400)
                return
            with contextlib.closing(http.client.HTTPConnection(HOST,api,timeout=5)) as c:
                h = {'Content-Type':'application/json','X-Real-IP':HOST}
                if self.headers.get('Authorization'): h['Authorization'] = self.headers['Authorization']
                c.request('POST',self.path,payload,h)
                r = c.getresponse(); body = r.read(65537)
                assert len(body) <= 65536
                self.send_response(r.status)
                self.send_header('Content-Type','application/json')
                self.send_header('Content-Length',str(len(body)))
                self.end_headers(); self.wfile.write(body)
    server = ThreadingHTTPServer((HOST,0),Handler)
    server.socket = ctx.wrap_socket(server.socket,server_side=True)
    stack.callback(server.server_close)
    t = threading.Thread(target=server.serve_forever,daemon=True); t.start()
    stack.callback(server.shutdown)
    return server.server_port

def reply(code, body=b'', length=None):
    return b'd' + struct.pack('!HI',code,len(body) if length is None else length) + body

def malformed_fixture(stack, ctx, data, failures, threads):
    listener=stack.enter_context(socket.socket())
    listener.bind((HOST,0)); listener.listen(1); listener.settimeout(120)
    def worker():
        try:
            raw,_=listener.accept()
            with raw,ctx.wrap_socket(raw,server_side=True) as conn:
                conn.settimeout(10)
                conn.sendall(b'LCT1'+secrets.token_urlsafe(32).encode())
                assert exact(conn,44)[:1]==b'j'
                conn.sendall(b'B'+bytes(range(16))+struct.pack('!Q',1)+secrets.token_urlsafe(32).encode())
                assert exact(conn,4)==b'D\x00\x01\x01'
                conn.sendall(data)
        except Exception as e: failures.append(e)
    t=threading.Thread(target=worker,daemon=True); t.start(); threads.append(t)
    return listener.getsockname()[1]

def transfer_command(revision,ownership,target):
    body=bytes([12])+struct.pack('!Q',revision)+ownership.encode()+target.encode()
    return b'D'+struct.pack('!H',len(body))+body

def garage_state(revision,garage,owner,vehicle='c'*32):
    return json.dumps(dict(revision=revision,apartment=None,
        garage=dict(id=garage,label='Fixture',ownershipId=owner,capacity=2),
        vehicles=[dict(vehicleId=vehicle,model=dict(id='model-a',label='Model'),status='virtual-entitlement')],
        nativeEffects=False)).encode()

def garage_catalog(owned):
    return json.dumps(dict(apartments=[],garages=[
        dict(id='garage-a',label='A',capacity=2,available=owned!='garage-a'),
        dict(id='garage-b',label='B',capacity=2,available=owned!='garage-b')],
        vehicleModels=[dict(id='model-a',label='Model')])).encode()

def uncertain_fixture(stack, ctx, failures, threads):
    # A transfer can commit then the response be lost. Explicit R rotates
    # the binding; no old ownership token may be retried before fresh reads.
    listener=stack.enter_context(socket.socket())
    listener.bind((HOST,0)); listener.listen(2); listener.settimeout(120)
    def exchange(conn, request, response):
        assert exact(conn,len(request))==request
        conn.sendall(response)
    def worker():
        try:
            own,next_own='a'*32,'b'*32
            prior=secrets.token_urlsafe(32).encode()
            epoch=bytes(range(16))
            raw,_=listener.accept()
            with raw,ctx.wrap_socket(raw,server_side=True) as conn:
                conn.settimeout(10)
                conn.sendall(b'LCT1'+secrets.token_urlsafe(32).encode())
                assert exact(conn,44)[:1]==b'j'
                conn.sendall(b'B'+epoch+struct.pack('!Q',1)+prior)
                exchange(conn,b'D\x00\x01\x01',reply(200,garage_state(1,'garage-a',own)))
                exchange(conn,b'D\x00\x01\x02',reply(200,garage_catalog('garage-a')))
                request=transfer_command(1,own,'garage-b')
                assert exact(conn,len(request))==request
                # Commit happened but no response.
            raw,_=listener.accept()
            with raw,ctx.wrap_socket(raw,server_side=True) as conn:
                conn.settimeout(10)
                conn.sendall(b'LCT1'+secrets.token_urlsafe(32).encode())
                assert exact(conn,87)[:44]==b'r'+prior
                conn.sendall(b'B'+epoch+struct.pack('!Q',2)+secrets.token_urlsafe(32).encode())
                exchange(conn,b'D\x00\x01\x01',reply(200,garage_state(2,'garage-b',next_own)))
                exchange(conn,b'D\x00\x01\x02',reply(200,garage_catalog('garage-b')))
                exchange(conn,transfer_command(2,next_own,'garage-a'),reply(200,garage_state(3,'garage-a','d'*32)))
                assert exact(conn,1)==b'Q'
        except Exception as e: failures.append(e)
    t=threading.Thread(target=worker,daemon=True);t.start();threads.append(t)
    return listener.getsockname()[1]

def malformed_transfer_fixture(stack, ctx, data, failures, threads):
    listener=stack.enter_context(socket.socket())
    listener.bind((HOST,0)); listener.listen(1); listener.settimeout(120)
    def worker():
        try:
            raw,_=listener.accept()
            with raw,ctx.wrap_socket(raw,server_side=True) as conn:
                conn.settimeout(10)
                conn.sendall(b'LCT1'+secrets.token_urlsafe(32).encode())
                assert exact(conn,44)[:1]==b'j'
                conn.sendall(b'B'+bytes(range(16))+struct.pack('!Q',1)+secrets.token_urlsafe(32).encode())
                assert exact(conn,4)==b'D\x00\x01\x01'
                conn.sendall(reply(200,garage_state(1,'garage-a','a'*32)))
                assert exact(conn,4)==b'D\x00\x01\x02'
                conn.sendall(reply(200,garage_catalog('garage-a')))
                request=transfer_command(1,'a'*32,'garage-b')
                assert exact(conn,len(request))==request
                conn.sendall(data)
        except Exception as e: failures.append(e)
    t=threading.Thread(target=worker,daemon=True);t.start();threads.append(t)
    return listener.getsockname()[1]

def main():
    if os.name != 'posix' or len(sys.argv) != 2:
        raise RuntimeError('Run on disposable POSIX host: verify-windows-domain-client.py <lct1 executable>')
    binary = str(Path(sys.argv[1]).resolve())
    with tempfile.TemporaryDirectory() as work, contextlib.ExitStack() as stack:
        tmp=Path(work); cert=tmp/'cert.pem';key=tmp/'key.pem'
        subprocess.run(['openssl','req','-x509','-newkey','rsa:2048','-nodes','-subj','/CN=fixture',
                        '-addext','subjectAltName=IP:127.0.0.1','-days','1','-keyout',key,'-out',cert],
                        check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER);ctx.minimum_version=ssl.TLSVersion.TLSv1_3
        ctx.load_cert_chain(cert,key)
        env=dict(PATH=os.environ['PATH'],LL_COMMUNITY_ENTRY_KEY=secrets.token_urlsafe(32),
                 LL_COMMUNITY_DOMAIN_KEY=secrets.token_urlsafe(32),LL_COMMUNITY_ADMIN_KEY=secrets.token_urlsafe(32),
                 FIXTURE_DB=str(tmp/'fixture.sqlite'),FIXTURE_NATIVE='1')
        api,enabled,disabled=free_port(),free_port(),free_port()
        assert len({api,enabled,disabled})==3
        start(stack,['node','--input-type=module','-e',ISSUER],dict(env,FIXTURE_API=str(api)),cwd=ROOT/'community-server')
        for port,on in ((enabled,True),(disabled,False)):
            start(stack,[binary,'-api',str(api),'-port',str(port),'-cert',str(cert),'-key',str(key)]+(['-domain'] if on else []),env)
        e=edge(stack,ctx,api)
        subprocess.run(['dotnet','build',str(ROOT/'tests/community_lct1_client_fixture/Fixture.csproj'),
                        '--artifacts-path',str(tmp/'build')],check=True,timeout=90)
        dll=next((tmp/'build/bin').rglob('Fixture.dll'))
        empty=b'{"revision":0,"apartment":null,"garage":null,"vehicles":[],"nativeEffects":false}'
        retired_model=b'{"revision":2,"apartment":null,"garage":{"id":"garage-a","label":"A","ownershipId":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","capacity":2},"vehicles":[{"vehicleId":"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb","model":{"id":"model-a","label":"Unavailable catalog entry","available":false},"status":"virtual-entitlement"}],"nativeEffects":false}'
        malformed=[
            *[reply(200,retired_model.replace(b'"available":false',b'"available":'+flag)) for flag in (b'true',b'null',b'0',b'"false"')],
            reply(200,retired_model.replace(b'"available":false',b'"available":false,"admin":true')),
            reply(200, empty[:-1]+b',"revision":0}'), # duplicate
            reply(200, empty[:-1]+b',"accountId":"forged"}'), # unexpected identity
            reply(200,empty.replace(b'false',b'true')), # forbidden native effects
            reply(200,empty.replace(b'null',b'{"id":"unit-a","label":"A","ownershipId":"not-an-id"}',1)),
            reply(200,empty.replace(b'0,',b'9007199254740991,',1)), # impossible revision
            reply(200,empty.replace(b'false',b'\xff')), # malformed UTF-8/JSON
            reply(503,b'raw service details'), # forbidden error body
            reply(201,empty), # unexpected status
            reply(200,length=256*1024+1), # excessive length
            reply(200,length=0), # success needs body
            b'S\0\xc8\0\0\0\0', # wrong framing
            reply(200,empty,length=len(empty)+1), # truncated body
        ]
        failures=[];threads=[]
        ports=[uncertain_fixture(stack,ctx,failures,threads)]
        ports += [malformed_transfer_fixture(stack,ctx,data,failures,threads) for data in
                  [reply(200,garage_state(2,'garage-b','b'*32,vehicle='e'*32)),reply(503)]]
        ports += [malformed_fixture(stack,ctx,data,failures,threads) for data in malformed]
        subprocess.run(['dotnet',str(dll),'--domain',str(enabled),str(disabled),*map(str,ports)],check=True,timeout=180,
                       env=dict(os.environ,SSL_CERT_FILE=str(cert),NO_PROXY=HOST,no_proxy=HOST,
                                LL_COMMUNITY_ORIGIN=f'https://{HOST}:{e}'))
        for t in threads: t.join(5); assert not t.is_alive(), 'fixture worker not done'
        assert not failures, failures
if __name__=='__main__':main()
