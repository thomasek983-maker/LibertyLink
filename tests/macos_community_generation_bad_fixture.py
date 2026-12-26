"""Synthetic adversarial B/T TLS fixture, explicitly loopback only."""
import base64,pathlib,socket,ssl,struct,subprocess,sys,tempfile,threading
from macos_community_lct1_fixture import certificate,exact

def opaque(n):return base64.urlsafe_b64encode(bytes([n])*32).rstrip(b'=')
def key(epoch,generation):return bytes([epoch])*16+struct.pack('!Q',generation)
def row(epoch,generation,seq,x=4.):return key(epoch,generation)+struct.pack('!Ifff',seq,x,5.,6.)
def run(client,p,scenario):
    ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER);ctx.minimum_version=ctx.maximum_version=ssl.TLSVersion.TLSv1_3;ctx.load_cert_chain(p+'.pem',p+'.key')
    listener=socket.socket();listener.bind(('127.0.0.1',0));listener.listen(2);listener.settimeout(8);fail=[]
    def server():
        try:
            for i in range(1,3 if scenario.startswith('reconnect-') else 2):
                raw,_=listener.accept();raw.settimeout(5)
                with raw,ctx.wrap_socket(raw,server_side=True) as s:
                    s.sendall(b'LCT1'+opaque(i));request=exact(s,87 if i==2 else 44);assert request[0]==ord('r' if i==2 else 'j')
                    if scenario=='ack-slot':s.sendall(b'A\x00'+opaque(11));continue
                    if scenario=='ack-zero':s.sendall(b'B'+key(1,0)+opaque(11));continue
                    if scenario=='ack-epoch':s.sendall(b'B'+key(0,1)+opaque(11));continue
                    if i==2:
                        if scenario=='reconnect-epoch':s.sendall(b'B'+key(2,2)+opaque(12))
                        else:s.sendall(b'B'+key(1,1)+opaque(12))
                        continue
                    s.sendall(b'B'+key(1,1)+opaque(11))
                    if scenario.startswith('reconnect-'):assert s.recv(1)==b'';continue
                    assert exact(s,17)==b'P'+struct.pack('!Ifff',1,1,2,3)
                    if scenario in ('sample-regression','sample-conflict'):
                        s.sendall(b'T\x01'+row(1,2,9));assert exact(s,17)==b'P'+struct.pack('!Ifff',2,1,2,3)
                    invalid={
                      'sample-slot':b'S\x00','sample-mixed':b'T\x02'+row(1,2,1)+row(2,3,1),
                      'sample-self':b'T\x01'+row(1,1,1),'sample-duplicate':b'T\x02'+row(1,2,1)+row(1,2,2),
                      'sample-zero':b'T\x01'+row(1,0,1),'sample-nan':b'T\x01'+row(1,2,1,float('nan')),
                      'sample-regression':b'T\x01'+row(1,2,8),'sample-conflict':b'T\x01'+row(1,2,9,7),
                      'sample-seq-zero':b'T\x01'+row(1,2,0),'sample-count':b'T\x04'}[scenario]
                    s.sendall(invalid)
        except Exception as e:fail.append(e)
        finally:listener.close()
    t=threading.Thread(target=server,daemon=True);t.start()
    subprocess.run([client,p+'-ca.der',str(listener.getsockname()[1]),scenario],check=True,timeout=35)
    t.join(10);assert not t.is_alive() and not fail,fail
if __name__=='__main__':
    with tempfile.TemporaryDirectory() as d:
        p=certificate(pathlib.Path(d),'bad','127.0.0.1')
        for s in ('ack-slot','ack-zero','ack-epoch','reconnect-epoch','reconnect-generation','sample-slot','sample-mixed','sample-self','sample-duplicate','sample-zero','sample-nan','sample-regression','sample-conflict','sample-seq-zero','sample-count'):run(sys.argv[1],p,s)
