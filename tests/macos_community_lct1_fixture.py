"""Synthetic TLS fixture: never connects to any host other than 127.0.0.1."""
import base64, pathlib, ssl, socket, struct, subprocess, tempfile, threading, time

def opaque(n): return base64.urlsafe_b64encode(bytes([n])*32).rstrip(b'=')
def exact(s,n):
    out=b''
    while len(out)<n:
        part=s.recv(n-len(out))
        if not part: raise EOFError()
        out+=part
    return out

def openssl(*args): subprocess.run(['openssl',*args],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
def certificate(d,name,ip):
    p=str(d/name)
    openssl('req','-x509','-newkey','rsa:2048','-nodes','-days','1','-subj','/CN=fixture-'+name,'-addext','basicConstraints=critical,CA:TRUE','-keyout',p+'-ca.key','-out',p+'-ca.pem')
    openssl('req','-new','-newkey','rsa:2048','-nodes','-subj','/CN='+ip,'-keyout',p+'.key','-out',p+'.csr')
    ext=d/(name+'.ext'); ext.write_text('subjectAltName=IP:'+ip+'\nextendedKeyUsage=serverAuth\nbasicConstraints=critical,CA:FALSE\n')
    openssl('x509','-req','-in',p+'.csr','-CA',p+'-ca.pem','-CAkey',p+'-ca.key','-CAcreateserial','-days','1','-extfile',str(ext),'-out',p+'.pem')
    openssl('x509','-in',p+'-ca.pem','-outform','der','-out',p+'-ca.der')
    return p

def run_test(binary, cert, anchor, scenario):
    context=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); context.minimum_version=context.maximum_version=ssl.TLSVersion.TLSv1_3
    context.load_cert_chain(cert+'.pem',cert+'.key')
    listener=socket.socket();listener.bind(('127.0.0.1',0));listener.listen(2);listener.settimeout(10)
    failures=[]
    def server():
        try:
            for i in range(1,4 if scenario=='normal' else 2):
                raw,_=listener.accept();raw.settimeout(5)
                with raw:
                    try: s=context.wrap_socket(raw,server_side=True)
                    except ssl.SSLError:
                        if scenario=='untrusted': return
                        raise
                    with s:
                        if scenario=='untrusted': raise AssertionError('untrusted TLS accepted')
                        hello=b'LCT1'+opaque(i); s.sendall(hello[:5]);s.sendall(hello[5:])
                        if i==2: assert exact(s,87)==b'R'+opaque(11)+opaque(22)
                        else: assert exact(s,44)==b'J'+opaque(i+20)
                        if i==3: return # consumed ticket, lost A
                        a=b'A'+bytes([i-1])+opaque(i+10);s.sendall(a[:9]);s.sendall(a[9:])
                        assert exact(s,17)==b'P'+struct.pack('!Ifff',1,1,2,3)
                        if scenario=='malformed':
                            s.sendall(b'S\x01\x01'+struct.pack('!Ifff',9,float('nan'),5,6));assert s.recv(1)==b'';return
                        if i==1:
                            s.sendall(b'S\x01\x01'+struct.pack('!Ifff',9,4,5,6)); started=time.monotonic()
                            assert exact(s,17)==b'P'+struct.pack('!Ifff',2,2,3,4)
                            assert time.monotonic()-started >=0.08
                            s.sendall(b'S\x00'); assert s.recv(1)==b''
                        else:
                            s.sendall(b'S\x00');assert exact(s,1)==b'Q'
        except Exception as e: failures.append(e)
        finally: listener.close()
    t=threading.Thread(target=server,daemon=True);t.start()
    subprocess.run([binary,anchor+'.der',str(listener.getsockname()[1]),scenario],check=True,timeout=35)
    t.join(12); assert not t.is_alive() and not failures, failures

if __name__=='__main__':
    import sys
    with tempfile.TemporaryDirectory() as root:
        d=pathlib.Path(root)
        good=certificate(d,'good','127.0.0.1'); bad=certificate(d,'bad','127.0.0.2')
        run_test(sys.argv[1],good,good+'-ca','normal')
        run_test(sys.argv[1],good,good+'-ca','malformed')
        run_test(sys.argv[1],good,bad+'-ca','untrusted')
        run_test(sys.argv[1],bad,bad+'-ca','untrusted')
