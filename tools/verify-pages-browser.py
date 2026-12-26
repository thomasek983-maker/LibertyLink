#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Test the actual Pages DOM against the genuine Node API via two disposable TLS
origins. Uses only synthetic account data and an isolated browser HOME/NSS root.
No live endpoint, installation, global trust change or TLS bypass.
Usage: python3 tools/verify-pages-browser.py <trusted d346 checkout> <Chrome executable>
Requires Python Playwright, openssl, certutil and Node 24.
"""
import contextlib, http.client, runpy, json, mimetypes, os, secrets, socket, ssl, subprocess, sys, tempfile, threading, time
from http.server import BaseHTTPRequestHandler,ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlsplit
from playwright.sync_api import sync_playwright
site=(Path(__file__).resolve().parents[1]/'website').resolve()
repo=Path(sys.argv[1]).resolve();tls_only=sys.argv[2]=='--tls-only';chrome=None if tls_only else Path(sys.argv[2]).resolve()
def run(*a,**kw): return subprocess.run(a,check=True,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE,timeout=20,**kw)
def spare():
    with socket.socket() as s:s.bind(('127.0.0.1',0));return s.getsockname()[1]
def origin(server):return 'https://127.0.0.1:'+str(server.server_port)
@contextlib.contextmanager
def serve(cls,key,crt):
    server=ThreadingHTTPServer(('127.0.0.1',0),cls)
    ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER);ctx.load_cert_chain(crt,key)
    server.socket=ctx.wrap_socket(server.socket,server_side=True)
    thread=threading.Thread(target=server.serve_forever,daemon=True);thread.start()
    try:yield server
    finally:server.shutdown();server.server_close();thread.join()
class Quiet(BaseHTTPRequestHandler):
    def log_message(self,*a):pass
    def reply(self,status,data=b'',headers=()):
        self.send_response(status)
        for k,v in headers:self.send_header(k,v)
        self.send_header('Content-Length',str(len(data)));self.end_headers()
        if data:self.wfile.write(data)
class Portal(Quiet):
    def do_GET(self):
        path=urlsplit(self.path).path
        if not path.startswith('/LibertyLink/'):return self.reply(404)
        f=(site/path[len('/LibertyLink/'):]).resolve()
        if not f.is_relative_to(site) or not f.is_file():return self.reply(404)
        data=f.read_bytes()
        if f.name=='community-config.js':
            assert data.count(b'https://thomasek983-maker.github.io')==1 and data.count(b'https://144.24.204.196')==1
            data=data.replace(b'https://thomasek983-maker.github.io',pages.encode()).replace(b'https://144.24.204.196',api.encode())
        self.reply(200,data,[('Content-Type',mimetypes.guess_type(f)[0] or 'application/octet-stream')])
class Proxy(Quiet):
    methods={'/health':{'GET'},'/v1/servers':{'GET'},'/v1/accounts':{'POST'},'/v1/login':{'POST'},'/v1/me':{'GET','PATCH'},'/v1/logout':{'POST'},'/v1/logout-all':{'POST'},'/v1/password':{'POST'}}
    def forward(self):
        path=urlsplit(self.path).path
        if path not in self.methods or self.command!='OPTIONS' and self.command not in self.methods[path]:return self.reply(404)
        n=int(self.headers.get('Content-Length','0')); assert n<=8192
        h={k:v for k,v in self.headers.items() if k.lower() in {'origin','authorization','content-type','access-control-request-headers','access-control-request-method'}}
        h['X-Real-IP']='192.0.2.24'; calls.append((self.command,path))
        c=http.client.HTTPConnection('127.0.0.1',node_port,timeout=5)
        try:
            c.request(self.command,path,self.rfile.read(n) if n else None,h);r=c.getresponse()
            headers=[(k,v) for k,v in r.getheaders() if k.lower() in {'content-type','cache-control','vary'} or k.lower().startswith('access-control-')]
            self.reply(r.status,r.read(),headers)
        finally:c.close()
    do_OPTIONS=do_GET=do_POST=do_PATCH=forward
def local(path,method='GET',body=None):
    c=http.client.HTTPConnection('127.0.0.1',node_port,timeout=4)
    try:
        h={'X-Real-IP':'127.0.0.1'}
        if body is not None:h.update({'Content-Type':'application/json','Authorization':'Bearer '+admin})
        c.request(method,path,body,h);r=c.getresponse();data=json.load(r);assert r.status==200;return data
    finally:c.close()
with tempfile.TemporaryDirectory(prefix='ll-pages-tls-') as td:
    d=Path(td);home=d/'home';home.mkdir()
    nss=home/'.pki/nssdb';nss.mkdir(parents=True)
    modern=home/'.local/share/pki';modern.mkdir(parents=True);(modern/'nssdb').symlink_to(nss)
    run('openssl','req','-x509','-newkey','rsa:2048','-nodes','-days','1','-subj','/CN=Ephemeral LibertyLink QA root','-addext','basicConstraints=critical,CA:TRUE','-addext','keyUsage=critical,keyCertSign,cRLSign','-keyout',d/'root.key','-out',d/'root.crt')
    run('openssl','req','-newkey','rsa:2048','-nodes','-subj','/CN=localhost','-keyout',d/'server.key','-out',d/'server.csr')
    (d/'ext').write_text('basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature,keyEncipherment\nextendedKeyUsage=serverAuth\nsubjectAltName=IP:127.0.0.1,DNS:localhost\n')
    run('openssl','x509','-req','-in',d/'server.csr','-CA',d/'root.crt','-CAkey',d/'root.key','-CAcreateserial','-days','1','-extfile',d/'ext','-out',d/'server.crt')
    run('certutil','-N','-d','sql:'+str(nss),'--empty-password')
    run('certutil','-A','-d','sql:'+str(nss),'-n','LibertyLink ephemeral local QA','-t','C,,','-i',d/'root.crt')
    with serve(Portal,d/'server.key',d/'server.crt') as p,serve(Proxy,d/'server.key',d/'server.crt') as a:
        pages,api=origin(p),origin(a);calls=[];node_port=spare();admin=secrets.token_urlsafe(32)
        env={k:v for k,v in os.environ.items() if not k.startswith('LL_')}
        env.update(LL_COMMUNITY_DATABASE=str(d/'account.sqlite'),LL_COMMUNITY_ADMIN_KEY=admin,LL_TRUST_LOCAL_PROXY='1',LL_ENABLE_REGISTRATION='1',LL_COMMUNITY_PUBLIC_ORIGIN=pages,LL_COMMUNITY_PORT=str(node_port))
        proc=subprocess.Popen(['node',repo/'community-server/server.mjs'],env=env,stdout=subprocess.DEVNULL)
        try:
            for i in range(50):
                try:
                    if local('/health')['status']=='ok':break
                except OSError: pass
                time.sleep(.1)
            assert local('/health')['registrationOpen'] is False
            # Exercise the actual pre-publication probe over strict TLS with the
            # ephemeral QA CA, not a substituted response or in-process skip.
            assert local('/v1/admin/settings','PATCH','{"allowRegistration":true}')['allowRegistration'] is True
            trusted=ssl.create_default_context(cafile=str(d/'root.crt'))
            def request(method,path,origin,extra=None):
                c=http.client.HTTPSConnection('127.0.0.1',a.server_port,context=trusted,timeout=5)
                try:
                    c.request(method,path,headers={'Origin':origin,**(extra or {})});r=c.getresponse()
                    return r.status,{k.lower():v for k,v in r.getheaders()},r.read(65537)
                finally:c.close()
            check=runpy.run_path(str(Path(__file__).with_name('verify-pages-public.py')))['verify']
            assert check(request,pages)
            assert local('/v1/admin/settings','PATCH','{"allowRegistration":false}')['allowRegistration'] is False
            try:check(request,pages)
            except RuntimeError as err:assert str(err)=='public signup not confirmed'
            else:raise AssertionError('preflight approved a closed signup')
            print('PASS: full external-readiness probe on disposable TLS service, unrelated origin denied; closed signup rejected.')
            if tls_only:sys.exit(0)
            with sync_playwright() as pw:
                benv={**os.environ,'HOME':str(home),'XDG_CONFIG_HOME':str(home/'.config'),'XDG_DATA_HOME':str(home/'.local/share'),'XDG_CACHE_HOME':str(home/'.cache')}
                browser=pw.chromium.launch(executable_path=str(chrome),env=benv,args=['--no-proxy-server'])
                try:
                    ctx=browser.new_context(ignore_https_errors=False)
                    # Reject any unrelated request, including decorative external images.
                    ctx.route('**/*',lambda route:route.continue_() if route.request.url.startswith((pages+'/',api+'/')) else route.abort())
                    page=ctx.new_page();page.set_default_timeout(6000)
                    page.goto(pages+'/LibertyLink/community.html',wait_until='domcontentloaded')
                    page.wait_for_selector('[value=login]:enabled');assert page.is_disabled('[value=register]')
                    assert not page.locator('#local-admin').is_visible()
                    assert page.evaluate('window.isSecureContext') is True
                    assert local('/v1/admin/settings','PATCH','{"allowRegistration":true}')['allowRegistration'] is True
                    page.click('[data-refresh]');page.wait_for_selector('[value=register]:enabled')
                    username='BrowserTest';password=secrets.token_urlsafe(24)
                    def auth(action):
                        page.fill('#account-form [name=username]',username);page.fill('#account-form [name=password]',password)
                        page.click('[value='+action+']');page.wait_for_selector('#account-user');assert page.inner_text('#account-name')==username
                    auth('register')
                    page.select_option('#preference-form select','Racing');page.click('#preference-form button');page.wait_for_function("document.querySelector('#account-status').textContent.includes('Preference saved')")
                    page.click('[data-logout]');page.wait_for_selector('#account-form')
                    assert local('/v1/admin/settings','PATCH','{"allowRegistration":false}')['allowRegistration'] is False
                    page.click('[data-refresh]');page.wait_for_selector('[value=login]:enabled');assert page.is_disabled('[value=register]')
                    auth('login');assert page.input_value('#preference-form select')=='Racing'
                    page.click('#security summary');page.click('[data-logout-all]');page.wait_for_selector('#account-form')
                    assert page.evaluate('localStorage.length + sessionStorage.length')==0
                    assert ('OPTIONS','/v1/accounts') in calls and ('OPTIONS','/v1/me') in calls and ('GET','/v1/me') in calls
                    print('PASS: Chrome, two local TLS origins, isolated test CA and real CORS preflights: signup, user profile, preference, logout, closed signup + login, logout-all. No production changes.')
                finally:browser.close()
        finally:proc.terminate();proc.wait(timeout=10)
