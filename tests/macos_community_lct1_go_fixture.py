"""Run exact audited Go LCT1 binary on loopback with deliberately synthetic grants.
No real issuer, user profiles, credentials, production URLs or game data."""
import base64, json, os, pathlib, secrets, select, socket, subprocess, sys, tempfile, threading, time
from http.server import BaseHTTPRequestHandler, HTTPServer
from macos_community_lct1_fixture import certificate

def encoded(b): return base64.urlsafe_b64encode(b).rstrip(b'=').decode()
def decoded(s): return base64.urlsafe_b64decode(s+'=')
def run(client, binary, root, child=None, expected_consumed=None):
    p=certificate(pathlib.Path(root),'go','127.0.0.1')
    secret=encoded(secrets.token_bytes(32)); grants={}; consumed=set(); errors=[]
    scope={'server':'official-community','context':'Community','mode':'Freeroam','version':1}
    class Handler(BaseHTTPRequestHandler):
        def log_message(self,*args): pass
        def do_POST(self):
            try:
                assert self.headers['Authorization']=='Bearer '+secret and self.headers['X-Real-IP']=='127.0.0.1'
                data=json.loads(self.rfile.read(int(self.headers['Content-Length'])))
                assert all(data[k]==v for k,v in scope.items())
                if self.path=='/internal/v1/redeem':
                    token=decoded(data['ticket']); challenge=decoded(data['challenge']); aid=token[0]
                    assert aid in (1,2) and token[1:]==challenge[1:] and data['ticket'] not in consumed
                    consumed.add(data['ticket']); old=grants.get(aid)
                    assert data['previous']==(old['binding'] if old else None)
                    g={**scope,'accountId':f'{aid:032x}','profile':f'{aid+100:032x}', 'binding':encoded(secrets.token_bytes(32)), 'leaseMs':90000,'saveKey':f'community/v1/{aid+100:032x}/world','permissions':dict.fromkeys(['lanHost','trainer','admin','op','campaign'],False)}
                    grants[aid]=g
                else:
                    aid=int(data['accountId'],16);g=grants[aid]
                    assert data['binding']==g['binding']
                    if self.path=='/internal/v1/close': del grants[aid];g={'closed':True}
                    else: assert self.path in ('/internal/v1/check','/internal/v1/inspect')
                body=json.dumps(g).encode();self.send_response(200);self.send_header('Content-Length',str(len(body)));self.end_headers();self.wfile.write(body)
            except Exception as e:
                errors.append(type(e).__name__);self.send_error(403)
    issuer=HTTPServer(('127.0.0.1',0),Handler)
    thread=threading.Thread(target=issuer.serve_forever,daemon=True);thread.start()
    with socket.socket() as reserve: reserve.bind(('127.0.0.1',0));port=reserve.getsockname()[1]
    proc=subprocess.Popen([binary,'-cert',p+'.pem','-key',p+'.key','-port',str(port),'-api',str(issuer.server_port)],env={**os.environ,'LL_COMMUNITY_ENTRY_KEY':secret},stdout=subprocess.PIPE,text=True)
    try:
        assert select.select([proc.stdout],[],[],10)[0], 'loopback Go listener did not become ready'
        assert proc.stdout.readline().strip()=='LCT1 test listener ready on loopback'
        subprocess.run([client,p+'-ca.der',str(port),'go']+([child] if child else []),check=True,timeout=45)
        until=time.monotonic()+3
        while grants and time.monotonic()<until:time.sleep(.05)
        assert not errors and not grants and len(consumed)==(expected_consumed if expected_consumed is not None else (6 if child else 3))
    finally:
        proc.terminate();proc.wait(timeout=5);issuer.shutdown();issuer.server_close();thread.join()
if __name__=='__main__':
    with tempfile.TemporaryDirectory() as d: run(sys.argv[1],sys.argv[2],d,sys.argv[3] if len(sys.argv)>3 else None, int(sys.argv[4]) if len(sys.argv)>4 else None)
