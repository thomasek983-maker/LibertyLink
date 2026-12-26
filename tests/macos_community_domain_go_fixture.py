"""Actual audited Go D/d forwarding with a strictly local mock Entry/domain issuer.
No Node/real account, rewards, profile, production services or native effects."""
import base64,json,os,pathlib,secrets,select,socket,subprocess,sys,tempfile,threading,time
from http.server import BaseHTTPRequestHandler,HTTPServer
from macos_community_lct1_fixture import certificate
from macos_community_domain_fixture import commands

def encoded(b):return base64.urlsafe_b64encode(b).rstrip(b'=').decode()
def decoded(s):return base64.urlsafe_b64decode(s+'=')
def run(client,binary,root):
    p=certificate(pathlib.Path(root),'domain-go','127.0.0.1');entryKey=encoded(secrets.token_bytes(32));domainKey=encoded(secrets.token_bytes(32));errors=[];grant=None;count=0;checks=0
    scope=dict(server='official-community',context='Community',mode='Freeroam',version=1)
    actions={1:'properties.view',2:'properties.catalog',3:'properties.claimApartment',4:'properties.claimGarage',5:'properties.releaseApartment',6:'properties.releaseGarage',7:'activities.list',8:'activities.status',9:'activities.profile',10:'activities.start',11:'activities.abort'}
    class Handler(BaseHTTPRequestHandler):
        def log_message(self,*args):pass
        def reply(self,status,data=None):
            body=b'' if data is None else json.dumps(data).encode();self.send_response(status);self.send_header('Content-Length',str(len(body)));self.end_headers();self.wfile.write(body)
        def do_POST(self):
            nonlocal grant,count,checks
            try:
                assert self.headers['X-Real-IP']=='127.0.0.1';d=json.loads(self.rfile.read(int(self.headers['Content-Length'])))
                if self.path=='/internal/v1/domain':
                    assert self.headers['Authorization']=='Bearer '+domainKey and set(d)=={'actor','action','payload'} and grant
                    assert d['actor']=={**scope,'accountId':grant['accountId'],'binding':grant['binding']}
                    if count==len(commands):assert d['action']=='properties.view' and d['payload']=={};count+=1;self.reply(403);return
                    req,result=commands[count];op=req[0];payload={}
                    if 3<=op<=6:payload={'revision':int.from_bytes(req[1:9],'big'),('catalogId' if op<=4 else 'ownershipId'):req[9:].decode()}
                    elif op==10:payload={'routeId':req[1:].decode()}
                    assert d['action']==actions[op] and d['payload']==payload;count+=1;self.reply(200,result);return
                assert self.headers['Authorization']=='Bearer '+entryKey and all(d[k]==v for k,v in scope.items())
                if self.path=='/internal/v1/redeem':
                    assert grant is None and d['previous'] is None and decoded(d['ticket'])[0]==1 and decoded(d['ticket'])[1:]==decoded(d['challenge'])[1:]
                    aid='1'.zfill(32);pid='2'.zfill(32);grant={**scope,'accountId':aid,'profile':pid,'binding':encoded(secrets.token_bytes(32)),'saveKey':'community/v1/'+pid+'/world','leaseMs':90000,'permissions':dict.fromkeys(['lanHost','trainer','admin','op','campaign'],False)};self.reply(200,grant)
                else:
                    assert grant and d['accountId']==grant['accountId'] and d['binding']==grant['binding']
                    if self.path=='/internal/v1/close':grant=None;self.reply(200,{'closed':True})
                    else:
                        assert self.path in ('/internal/v1/check','/internal/v1/inspect')
                        if self.path=='/internal/v1/check':checks+=1
                        self.reply(200,grant)
            except Exception as e:errors.append(type(e).__name__);self.reply(403)
    issuer=HTTPServer(('127.0.0.1',0),Handler);thread=threading.Thread(target=issuer.serve_forever,daemon=True);thread.start()
    with socket.socket() as reserve:reserve.bind(('127.0.0.1',0));port=reserve.getsockname()[1]
    proc=subprocess.Popen([binary,'-domain','-cert',p+'.pem','-key',p+'.key','-port',str(port),'-api',str(issuer.server_port)],env={**os.environ,'LL_COMMUNITY_ENTRY_KEY':entryKey,'LL_COMMUNITY_DOMAIN_KEY':domainKey},stdout=subprocess.PIPE,text=True)
    try:
        assert select.select([proc.stdout],[],[],10)[0];assert proc.stdout.readline().strip()=='LCT1 test listener ready on loopback'
        subprocess.run([client,p+'-ca.der',str(port),'normal'],check=True,timeout=40)
        deadline=time.monotonic()+3
        while grant and time.monotonic()<deadline:time.sleep(.05)
        assert not errors and grant is None and count==len(commands)+1 and checks==1,(errors,count,checks)
        print('actual Go D/d adapter + Swift 11 typed operations / mock separate service-key issuer PASS')
    finally:proc.terminate();proc.wait(timeout=5);issuer.shutdown();issuer.server_close();thread.join()
if __name__=='__main__':
    with tempfile.TemporaryDirectory() as d:run(sys.argv[1],sys.argv[2],d)
