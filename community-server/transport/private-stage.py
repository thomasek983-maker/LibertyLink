#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Run a disposable, loopback-only account + game-wire staging service.

No existing DB, service, game, firewall or trust store is touched. Only
owner-approved local/SSH-forwarded testers should use the ephemeral room.
The transport is visual/virtual only. No native effects/rewards are enabled.
"""
from contextlib import ExitStack, contextmanager, closing
from pathlib import Path
import argparse, hashlib, http.client, http.server, json, os, queue, re, secrets
import signal, socket, ssl, subprocess, tempfile, threading, time

HOST='127.0.0.1'
HERE=Path(__file__).resolve().parent
ROUTES={('GET','/health'),('GET','/v1/servers'),('GET','/v1/me'),('POST','/v1/accounts'),('POST','/v1/login'),('POST','/v1/entry'),('POST','/v1/logout')}
AUTH={('GET','/v1/me'),('POST','/v1/entry'),('POST','/v1/logout')}
ISSUER=r'''
import {createCommunity} from './server.mjs';
const catalog={apartments:[{id:'stage-apartment',label:'Stage apartment'}],garages:[{id:'stage-garage',label:'Stage garage',capacity:2}],vehicleModels:[]};
const server=createCommunity({database:process.env.STAGE_DB,adminKey:process.env.LL_COMMUNITY_ADMIN_KEY,entryKey:process.env.LL_COMMUNITY_ENTRY_KEY,
 registrationLocked:process.env.STAGE_QA_LOCKED==='1',
 ...(process.env.STAGE_POSE_ONLY==='1'?{}:{domainConfig:{key:process.env.LL_COMMUNITY_DOMAIN_KEY,catalog,routes:[],verifiedNativeAdapter:false}})});
server.listen(Number(process.env.STAGE_API),'127.0.0.1',()=>console.log('private stage issuer ready'));
'''
class Edge(http.server.BaseHTTPRequestHandler):
    protocol_version='HTTP/1.1'
    def log_message(self,*_): pass
    def setup(self):
        super().setup();self.connection.settimeout(5)
    def do_GET(self): self.exchange()
    def do_POST(self): self.exchange()
    def exchange(self):
        self.close_connection=True
        route=(self.command,self.path)
        if route not in ROUTES: self.send_error(404);return
        if self.server.qa and route==('POST','/v1/accounts'): self.send_error(403);return
        auth=self.headers.get_all('Authorization',[]);lengths=self.headers.get_all('Content-Length',[])
        if (route in AUTH and (len(auth)!=1 or not re.fullmatch(r'Bearer [A-Za-z0-9_-]{43}',auth[0]))) or (route not in AUTH and auth):self.send_error(403);return
        if self.headers.get('Origin') is not None or self.headers.get('Transfer-Encoding') is not None or len(lengths)>1 or (lengths and not re.fullmatch(r'[0-9]{1,4}',lengths[0])):
            self.send_error(400);return
        count=int(lengths[0]) if lengths else 0
        if count>4096 or (self.command=='GET' and count) or (self.command=='POST' and (not count or self.headers.get('Content-Type','').split(';')[0]!='application/json')):
            self.send_error(400);return
        try:
            payload=self.rfile.read(count) if count else None
            if payload is not None and len(payload)!=count: self.send_error(400);return
            headers={'Accept':'application/json'}
            if auth:headers['Authorization']=auth[0]
            if count:headers['Content-Type']='application/json'
            with closing(http.client.HTTPConnection(HOST,self.server.issuer,timeout=5)) as peer:
                peer.request(self.command,self.path,payload,headers)
                response=peer.getresponse();data=response.read(65537)
                if len(data)>65536:raise ValueError('response limit')
            self.send_response(response.status)
            self.send_header('Content-Type','application/json');self.send_header('Content-Length',str(len(data)))
            self.send_header('Cache-Control','no-store');self.send_header('Connection','close');self.end_headers();self.wfile.write(data)
        except (OSError,ValueError,http.client.HTTPException):
            # Never log incoming credentials or upstream reply text.
            self.close_connection=True
class BoundedEdge(http.server.ThreadingHTTPServer):
    daemon_threads=True
    def __init__(self,*args):self.slots=threading.BoundedSemaphore(12);super().__init__(*args)
    def process_request(self,request,address):
        if not self.slots.acquire(blocking=False):self.shutdown_request(request);return
        try:super().process_request(request,address)
        except BaseException:self.slots.release();raise
    def process_request_thread(self,request,address):
        # Handshake owns one bounded worker slot, never the accept loop.
        # An idle/invalid client cannot serialize all other forwarded testers.
        secured=None
        try:
            request.settimeout(5)
            secured=self.context.wrap_socket(request,server_side=True)
            super().process_request_thread(secured,address)
        except (OSError,ssl.SSLError):
            self.shutdown_request(secured or request)
        finally:
            self.slots.release()
    def handle_error(self,*_): pass

def free_port():
    with socket.socket() as sock:sock.bind((HOST,0));return sock.getsockname()[1]

def stop(p):
    if p.poll() is None:
        p.terminate()
        try:p.wait(timeout=4)
        except subprocess.TimeoutExpired:p.kill();p.wait(timeout=4)
    if p.stdout:p.stdout.close()

def start(stack,args,env,expected,cwd=None):
    proc=subprocess.Popen(args,env=env,cwd=cwd,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL)
    stack.callback(stop,proc);ready=queue.Queue(maxsize=1)
    def read():
        try:ready.put(proc.stdout.readline(1024))
        except OSError:ready.put(b'')
    threading.Thread(target=read,daemon=True).start()
    if expected not in ready.get(timeout=15) or proc.poll() is not None:raise RuntimeError('Stage child unavailable')
    return proc

def issuer_request(port,method,path,payload=None,token=None,expected=200):
    headers={'Accept':'application/json'}
    if token:headers['Authorization']='Bearer '+token
    if payload is not None:headers['Content-Type']='application/json'
    with closing(http.client.HTTPConnection(HOST,port,timeout=5)) as c:
        c.request(method,path,json.dumps(payload) if payload is not None else None,headers)
        r=c.getresponse();data=r.read(65537)
        if r.status!=expected or len(data)>65536:raise RuntimeError('Isolated issuer provisioning refused')
        return json.loads(data)

def provision_qa(folder,issuer,env,count):
    # Use the real registration API before any forwarded edge/relay is served.
    # Tokens are revoked immediately; no account bearer is written or displayed.
    files=[]
    for seat in range(1,count+1):
        credentials={'username':f'qa-{seat}-{secrets.token_hex(4)}','password':secrets.token_urlsafe(32)}
        result=issuer_request(issuer,'POST','/v1/accounts',credentials,expected=201)
        issuer_request(issuer,'POST','/v1/logout',{},result['token'])
        path=folder/f'tester-{seat}.json'
        with os.fdopen(os.open(path,os.O_WRONLY|os.O_CREAT|os.O_EXCL,0o600),'w',encoding='utf-8') as f:
            json.dump(credentials,f);f.write('\n')
        files.append(path)
    settings=issuer_request(issuer,'PATCH','/v1/admin/settings',{
      'allowRegistration':False,'maxPlayers':count,'name':'LibertyLink Private QA',
      'description':'Temporary private QA; no public gameplay or native rewards'
    },env['LL_COMMUNITY_ADMIN_KEY'])
    if settings.get('allowRegistration') is not False or settings.get('maxPlayers')!=count:
        raise RuntimeError('Isolated issuer registration did not close')
    return files

@contextmanager
def stage(binary,api_port,relay_port,qa_users=0,pose_only=False,scene_clock=False):
    if api_port==relay_port or not all(1024<=p<=65535 for p in (api_port,relay_port)):raise ValueError('Distinct loopback ports required')
    if qa_users not in (0,2,3,4):raise ValueError('QA roster must contain 2–4 testers')
    if pose_only and not qa_users:raise ValueError('Pose-only mode requires a closed QA roster')
    if scene_clock and not (qa_users and pose_only):raise ValueError('Scene clock requires closed pose-only QA')
    with tempfile.TemporaryDirectory(prefix='ll-private-stage-') as work,ExitStack() as stack:
        folder=Path(work);os.chmod(folder,0o700)
        pem,key,der=[folder/x for x in ('public.pem','private.key','public.der')]
        subprocess.run(['openssl','req','-x509','-newkey','rsa:2048','-nodes','-subj','/CN=LibertyLink private stage','-addext','subjectAltName=IP:127.0.0.1','-addext','basicConstraints=critical,CA:FALSE','-addext','keyUsage=critical,digitalSignature,keyEncipherment','-addext','extendedKeyUsage=serverAuth','-days','1','-keyout',str(key),'-out',str(pem)],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,timeout=20)
        os.chmod(key,0o600);subprocess.run(['openssl','x509','-in',str(pem),'-outform','DER','-out',str(der)],check=True,timeout=10)
        # Reserve HTTPS before discovering a private issuer port. No arbitrary bind host.
        edge=BoundedEdge((HOST,api_port),Edge);stack.callback(edge.server_close)
        issuer=free_port()
        while issuer==relay_port:issuer=free_port()
        env={**{k:os.environ[k] for k in ('PATH','SystemRoot','WINDIR','TEMP','TMP','COMSPEC','PATHEXT') if k in os.environ},'STAGE_DB':str(folder/'stage.sqlite'),'STAGE_API':str(issuer),**{k:secrets.token_urlsafe(32) for k in ('LL_COMMUNITY_ADMIN_KEY','LL_COMMUNITY_ENTRY_KEY')}}
        if pose_only:env['STAGE_POSE_ONLY']='1'
        else:env['LL_COMMUNITY_DOMAIN_KEY']=secrets.token_urlsafe(32)
        node=start(stack,['node','--input-type=module','-e',ISSUER],env,b'private stage issuer ready',cwd=HERE.parent)
        testers=[]
        if qa_users:
            testers=provision_qa(folder,issuer,env,qa_users)
            # Restart into a hard registration lock and a fresh rate window.
            # The database belongs solely to this temporary directory.
            stop(node)
            env['STAGE_QA_LOCKED']='1'
            node=start(stack,['node','--input-type=module','-e',ISSUER],env,b'private stage issuer ready',cwd=HERE.parent)
            if issuer_request(issuer,'GET','/health').get('registrationOpen') is not False:
                raise RuntimeError('Private QA issuer is not registration locked')
        relay_args=[str(binary),'-api',str(issuer),'-port',str(relay_port),'-cert',str(pem),'-key',str(key)]
        if not pose_only:relay_args.append('-domain')
        if qa_users:relay_args.append('-generation-only')
        if scene_clock:relay_args.append('-scene-clock')
        relay_env={k:v for k,v in env.items() if k not in ('LL_COMMUNITY_ADMIN_KEY','STAGE_DB')}
        relay=start(stack,relay_args,relay_env,b'LCT1 test listener ready on loopback')
        ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER);ctx.minimum_version=ssl.TLSVersion.TLSv1_3;ctx.maximum_version=ssl.TLSVersion.TLSv1_3;ctx.load_cert_chain(pem,key)
        edge.context=ctx;edge.issuer=issuer;edge.qa=bool(qa_users)
        worker=threading.Thread(target=edge.serve_forever,daemon=True);worker.start()
        def finish():edge.shutdown();worker.join(timeout=5)
        stack.callback(finish)
        yield {'api':api_port,'relay':relay_port,'pem':pem,'der':der,'sha256':hashlib.sha256(der.read_bytes()).hexdigest(),'node':node,'transport':relay,'testers':testers,'poseOnly':pose_only,'sceneClock':scene_clock}

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--go-binary',type=Path,required=True);parser.add_argument('--api-port',type=int,required=True);parser.add_argument('--transport-port',type=int,required=True);parser.add_argument('--minutes',type=int,default=10);parser.add_argument('--qa-users',type=int,choices=(2,3,4),help='Pre-provision a closed generation-only roster; credentials in private per-tester files');parser.add_argument('--pose-only',action='store_true',help='Omit the entire domain adapter for read-only native pose QA; requires --qa-users')
    parser.add_argument('--scene-clock',action='store_true',help='Opt-in shared server scene clock; requires closed pose-only QA')
    args=parser.parse_args()
    if not 1<=args.minutes<=30:parser.error('Stage duration must be 1–30 minutes')
    if args.pose_only and not args.qa_users:parser.error('--pose-only requires --qa-users')
    if args.scene_clock and not (args.qa_users and args.pose_only):parser.error('--scene-clock requires --qa-users and --pose-only')
    binary=args.go_binary.resolve(strict=True)
    done=threading.Event()
    for name in ('SIGTERM','SIGINT','SIGHUP'):
        if hasattr(signal,name):signal.signal(getattr(signal,name),lambda *_:done.set())
    with stage(binary,args.api_port,args.transport_port,args.qa_users or 0,args.pose_only,args.scene_clock) as s:
        info={'stage':'isolated visual/virtual only','api':s['api'],'transport':s['relay'],'publicCertificateDER':str(s['der']),'publicCertificateSHA256':s['sha256'],'expiresInMinutes':args.minutes}
        if s['testers']:info.update({'registration':'closed','generationOnly':True,'poseOnly':s['poseOnly'],'sceneClock':s['sceneClock'],'privateTesterFiles':[str(x) for x in s['testers']]})
        print(json.dumps(info,indent=2),flush=True)
        deadline=time.monotonic()+args.minutes*60
        while time.monotonic()<deadline and not done.wait(.5):
            if s['node'].poll() is not None or s['transport'].poll() is not None:raise RuntimeError('Stage service stopped')
    print('Private stage ended; ephemeral state removed.')
if __name__=='__main__':main()
