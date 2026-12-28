# SPDX-License-Identifier: GPL-3.0-only
"""Disposable loopback TLS B/T client fixture; no real game, credentials or save access."""
from pathlib import Path
import contextlib, os, queue, secrets, socket, ssl, struct, subprocess, tempfile, threading

ROOT = Path(__file__).resolve().parents[2]
EPOCH = bytes(range(1,17))
HOST = "127.0.0.1"
def opaque(): return secrets.token_urlsafe(32).encode()
def exact(conn, n):
    result = b""
    while len(result) < n:
        chunk = conn.recv(n-len(result))
        if not chunk: raise EOFError("Short generation fixture")
        result += chunk
    return result
def row(generation, epoch=EPOCH, seq=5):
    return epoch + struct.pack("!QIfff", generation, seq, 4.0, 5.0, 6.0)
def listener(stack, tls, error_queue, mode):
    sock = stack.enter_context(socket.socket())
    sock.bind((HOST,0)); sock.listen(2); sock.settimeout(45)
    def accept(operation, generation, data, prior=None):
        raw, _ = sock.accept()
        with raw, tls.wrap_socket(raw, server_side=True) as conn:
            conn.settimeout(15)
            conn.sendall(b"LCT1"+opaque())
            admission = exact(conn, 44 if operation == b"j" else 87)
            assert admission[:1] == operation
            if prior is not None: assert admission[1:44] == prior
            binding = opaque()
            conn.sendall(b"B"+EPOCH+struct.pack("!Q",generation)+binding)
            for frame in data if isinstance(data,list) else [data]:
                assert exact(conn,17)[:1] == b"P"
                conn.sendall(frame)
            if operation == b"r": assert exact(conn,1)==b"Q"
            return binding
    def run():
        try:
            if mode=="ok":
                prior=accept(b"j",10,b"T\x01"+row((1<<40)+100))
                accept(b"r",11,b"T\x00",prior)
            elif mode.startswith("timeline-"):
                current=b"T\x01"+row(12); moved=b"T\x01"+row(12,seq=6); empty=b"T\x00"
                end={"rewind":current,"changed":b"T\x01"+EPOCH+struct.pack("!QIfff",12,6,9.,5.,6.),
                     "omitted":moved}
                kind=mode.removeprefix("timeline-")
                frames=[current,current,moved]
                if kind=="omitted": frames.append(empty)
                frames.append(end[kind])
                accept(b"j",10,frames)
            elif mode=="duplicate":
                accept(b"j",10,b"T\x02"+row(12)*2)
            elif mode=="self":
                accept(b"j",10,b"T\x01"+row(10))
            elif mode=="foreign":
                accept(b"j",10,b"T\x01"+row(12,b"X"*16))
            elif mode=="zero":
                accept(b"j",10,b"T\x01"+row(0))
            elif mode=="legacy":
                accept(b"j",10,b"S\x00")
            else: raise AssertionError(mode)
        except BaseException as ex: error_queue.put(ex)
    thread=threading.Thread(target=run,daemon=True);thread.start()
    return sock.getsockname()[1],thread
def main():
    if os.name!="posix": raise RuntimeError("Run this portable TLS fixture on a disposable POSIX test host")
    with tempfile.TemporaryDirectory() as d, contextlib.ExitStack() as stack:
        tmp=Path(d); cert=tmp/"crt.pem"; key=tmp/"key.pem"
        subprocess.run(["openssl","req","-x509","-newkey","rsa:2048","-nodes","-subj","/CN=fixture",
            "-addext","subjectAltName=IP:127.0.0.1","-days","1","-keyout",str(key),"-out",str(cert)],
            check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,timeout=20)
        tls=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER);tls.minimum_version=ssl.TLSVersion.TLSv1_3;tls.load_cert_chain(cert,key)
        build=tmp/"build"
        subprocess.run(["dotnet","build",str(ROOT/"tests/community_lct1_client_fixture/Fixture.csproj"),"--artifacts-path",str(build)],check=True,timeout=90)
        dll=next((build/"bin").rglob("Fixture.dll"))
        errors=queue.Queue(); servers=[listener(stack,tls,errors,m) for m in ("ok","duplicate","self","foreign","zero","legacy","timeline-rewind","timeline-changed","timeline-omitted")]
        env=dict(os.environ,SSL_CERT_FILE=str(cert))
        subprocess.run(["dotnet",str(dll),"--generation",*[str(port) for port,_ in servers]],env=env,check=True,timeout=90)
        for _,thread in servers:
            thread.join(5)
            if thread.is_alive(): raise TimeoutError("Generation fixture worker not complete")
        if not errors.empty(): raise errors.get()
if __name__=="__main__":main()
