"""Deterministic fake TLS D/d service; no Node, production account, profile or game."""
import base64,json,pathlib,socket,ssl,struct,subprocess,sys,tempfile,threading,time
from macos_community_lct1_fixture import certificate,exact

def opaque(n):return base64.urlsafe_b64encode(bytes([n])*32).rstrip(b'=')
def frame(status,body=None):
    raw=b'' if body is None else json.dumps(body,separators=(',',':')).encode();return b'd'+struct.pack('!HI',status,len(raw))+raw
def props(revision,apt=None,garage=None):return dict(revision=revision,apartment=apt,garage=garage,vehicles=[],nativeEffects=False)
apt=dict(id='apt',label='Apartment',ownershipId='a'*32);garage=dict(id='garage',label='Garage',ownershipId='b'*32,capacity=2)
active=dict(runId='c'*32,routeId='route',kind='Taxi',nextCheckpoint=0,checkpoints=2,remainingMs=30000)
route=dict(id='route',kind='Taxi',radiusM=10,timeLimitMs=30000,points=5,checkpoints=[[1,2,3],[4,5,6]])
commands=[(b'\x01',props(1)),(b'\x03'+struct.pack('!Q',1)+b'apt',props(2,apt)),(b'\x02',dict(apartments=[dict(id='apt',label='Apartment',available=True)],garages=[dict(id='garage',label='Garage',available=True,capacity=2)],vehicleModels=[])),(b'\x04'+struct.pack('!Q',2)+b'garage',props(3,apt,garage)),(b'\x05'+struct.pack('!Q',3)+b'a'*32,props(4,None,garage)),(b'\x06'+struct.pack('!Q',4)+b'b'*32,props(5)),(b'\x07',[route]),(b'\x08',dict(active=None,lastResult=None)),(b'\x0a'+b'route',dict(active=active,lastResult=None)),(b'\x09',dict(points=0,completions=0,best=[])),(b'\x0b',dict(active=None,lastResult=dict(status='aborted')))]
def request(s):
    h=exact(s,3);assert h[0]==68;return exact(s,struct.unpack('!H',h[1:])[0])
def raw(body):return b'd'+struct.pack('!HI',200,len(body))+body

def run(client,p,scenario):
    ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER);ctx.minimum_version=ctx.maximum_version=ssl.TLSVersion.TLSv1_3;ctx.load_cert_chain(p+'.pem',p+'.key')
    listener=socket.socket();listener.bind(('127.0.0.1',0));listener.listen(2);listener.settimeout(8);fail=[]
    def server():
        try:
            for i in range(1,3 if scenario in ('lost','wrong-revision') else 2):
                rawsock,_=listener.accept();rawsock.settimeout(8)
                with rawsock,ctx.wrap_socket(rawsock,server_side=True) as s:
                    s.sendall(b'LCT1'+opaque(i));req=exact(s,87 if i==2 else 44);assert req[0]==ord('r' if i==2 else 'j')
                    if i==2:assert req[1:44]==opaque(11)
                    s.sendall(b'B'+b'e'*16+struct.pack('!Q',i)+opaque(10+i))
                    if scenario=='concurrent':
                        assert request(s)==b'\x01';time.sleep(.35);s.sendall(frame(200,props(1)));assert exact(s,1)==b'Q';continue
                    if scenario=='normal':
                        t=0
                        for command,result in commands:
                            assert request(s)==command;now=time.monotonic();assert not t or now-t>=.25;t=now
                            s.sendall(frame(200,result))
                        assert request(s)==b'\x01';s.sendall(frame(403));assert exact(s,1)==b'Q';continue
                    if scenario in ('lost','wrong-revision'):
                        if i==1:
                            assert request(s)==b'\x01';s.sendall(frame(200,props(1)))
                            assert request(s)==commands[1][0]
                            if scenario=='wrong-revision':s.sendall(frame(200,props(3,apt)))
                        else:assert request(s)==b'\x01';s.sendall(frame(200,props(2,apt)));assert exact(s,1)==b'Q'
                        continue
                    assert request(s)==b'\x01'
                    malformed={
                      'bad-duplicate':raw(b'{"revision":1,"revision":1,"apartment":null,"garage":null,"vehicles":[],"nativeEffects":false}'),
                      'bad-escaped-duplicate':raw(b'{"revision":1,"\\u0072evision":1,"apartment":null,"garage":null,"vehicles":[],"nativeEffects":false}'),
                      'bad-nested-duplicate':raw(b'{"revision":1,"apartment":{"id":"apt","label":"A","ownershipId":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","id":"apt"},"garage":null,"vehicles":[],"nativeEffects":false}'),
                      'bad-extra':frame(200,{**props(1),'accountId':'x'}),'bad-native':frame(200,{**props(1),'nativeEffects':True}),
                      'bad-revision':frame(200,props(9007199254740991)),'bad-type':frame(200,{**props(1),'revision':True}),
                      'bad-utf8':raw(b'\xff'),'bad-trailing':raw(json.dumps(props(1)).encode()+b'{}'),
                      'bad-length':b'd'+struct.pack('!HI',200,262145),'bad-empty':b'd'+struct.pack('!HI',200,0),
                      'bad-error-body':b'd'+struct.pack('!HI',403,1)+b'x','bad-status':b'd'+struct.pack('!HI',418,0),
                      'bad-tag':b'T\0'+bytes(5),'bad-depth':raw(b'['*14+b'0'+b']'*14),
                      'bad-array':frame(200,{**props(1),'vehicles':[{}]*17})}[scenario]
                    s.sendall(malformed)
        except Exception as e:fail.append(e)
        finally:listener.close()
    t=threading.Thread(target=server,daemon=True);t.start()
    subprocess.run([client,p+'-ca.der',str(listener.getsockname()[1]),scenario],check=True,timeout=40)
    t.join(10);assert not t.is_alive() and not fail,fail
if __name__=='__main__':
    with tempfile.TemporaryDirectory() as d:
        p=certificate(pathlib.Path(d),'domain','127.0.0.1')
        for s in ('normal','concurrent','lost','wrong-revision','bad-duplicate','bad-escaped-duplicate','bad-nested-duplicate','bad-extra','bad-native','bad-revision','bad-type','bad-utf8','bad-trailing','bad-length','bad-empty','bad-error-body','bad-status','bad-tag','bad-depth','bad-array'):run(sys.argv[1],p,s)
