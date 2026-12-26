# SPDX-License-Identifier: GPL-3.0-only
"""Actual launcher C# HTTPS callback and LCT1 socket fixture. No game/save access."""
import contextlib
import http.client
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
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
import time

root = Path(__file__).resolve().parents[2]
host = '127.0.0.1'


def free_port():
    with socket.socket() as sock:
        sock.bind((host, 0))
        return sock.getsockname()[1]


def wait_ready(proc, port):
    for _ in range(100):
        if proc.poll() is not None:
            raise RuntimeError('Fixture process stopped')
        try:
            with socket.create_connection((host, port), timeout=.5):
                return
        except OSError:
            time.sleep(.1)
    raise RuntimeError('Fixture startup timeout')


def cert(tmp, name, ip=host):
    key, crt = tmp / f'{name}.key', tmp / f'{name}.pem'
    subprocess.run(['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes',
                    '-subj', '/CN=localhost', '-addext', 'subjectAltName=IP:' + ip,
                    '-days', '1', '-keyout', str(key), '-out', str(crt)],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return crt, key


def tls_context(crt, key, legacy=False):
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.minimum_version = ssl.TLSVersion.TLSv1_2 if legacy else ssl.TLSVersion.TLSv1_3
    if legacy: ctx.maximum_version = ssl.TLSVersion.TLSv1_2
    ctx.load_cert_chain(crt, key)
    return ctx


class Edge(BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'
    def log_message(self, *_): pass

    def do_POST(self):
        if self.path not in ('/v1/accounts', '/v1/entry', '/v1/logout', '/v1/login'):
            self.send_error(404)
            return
        try:
            if self.headers.get('Transfer-Encoding', '').lower() == 'chunked':
                chunks = bytearray()
                while True:
                    line = self.rfile.readline(64)
                    size = int(line.strip(), 16)
                    if size < 0 or len(chunks) + size > 8192:
                        raise ValueError('Body limit')
                    if not size:
                        if self.rfile.readline(64) != b'\r\n':
                            raise ValueError('Unexpected trailer')
                        break
                    chunk = self.rfile.read(size)
                    if len(chunk) != size or self.rfile.read(2) != b'\r\n':
                        raise ValueError('Invalid chunk')
                    chunks.extend(chunk)
                payload = bytes(chunks)
            else:
                size = int(self.headers.get('Content-Length', '0'))
                if not 0 <= size <= 8192:
                    raise ValueError('Body limit')
                payload = self.rfile.read(size)
        except (ValueError, OSError):
            self.send_error(400)
            return
        with contextlib.closing(http.client.HTTPConnection(host, api, timeout=5)) as conn:
            headers = {'Content-Type': 'application/json', 'X-Real-IP': host}
            auth = self.headers.get('Authorization')
            if auth: headers['Authorization'] = auth
            conn.request('POST', self.path, payload, headers)
            r = conn.getresponse()
            body = r.read()
            self.send_response(r.status)
            self.send_header('Content-Type', 'application/json')
            self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            self.wfile.write(body)


def recv_exact(sock, count):
    data = b''
    while len(data) < count:
        chunk = sock.recv(count - len(data))
        if not chunk: raise EOFError()
        data += chunk
    return data


def fake_listener(stack, ctx, malformed):
    l = stack.enter_context(socket.socket())
    l.bind((host, 0))
    l.listen(1)
    l.settimeout(90)
    def worker():
        try:
            raw, _ = l.accept()
            with raw, ctx.wrap_socket(raw, server_side=True) as conn:
                conn.settimeout(5)
                if not malformed: return
                conn.sendall(b'LCT1' + secrets.token_urlsafe(32).encode())
                actual = recv_exact(conn, 44)
                assert actual[:1] == b'J'
                conn.sendall(b'A\x00' + secrets.token_urlsafe(32).encode())
                assert recv_exact(conn, 17)[:1] == b'P'
                sample = bytes([1]) + struct.pack('!Ifff', 1, 1, 2, 3)
                conn.sendall(b'S\x02' + sample + sample)
        except (ssl.SSLError, OSError, EOFError):
            if malformed: raise
    thread = threading.Thread(target=worker, daemon=True)
    thread.start()
    return l.getsockname()[1]


def admission_edge(stack, ctx, mode, marker_dir):
    listener = stack.enter_context(socket.socket())
    listener.bind((host, 0))
    listener.listen(2)
    listener.settimeout(45)
    def exchange(expect, on_request):
        raw, _ = listener.accept()
        with raw, ctx.wrap_socket(raw, server_side=True) as conn:
            conn.settimeout(10)
            conn.sendall(b'LCT1' + secrets.token_urlsafe(32).encode())
            actual = recv_exact(conn, 44 if expect == b'J' else 87)
            assert actual[:1] == expect
            on_request(conn)
    def worker():
        if mode == 'identity':
            def delayed_ack(conn):
                (marker_dir/'admission-received').touch()
                limit = time.monotonic() + 10
                while not (marker_dir/'admission-release').exists():
                    if time.monotonic() >= limit: raise TimeoutError('Identity test barrier timed out')
                    time.sleep(.01)
                conn.sendall(b'A\x00' + secrets.token_urlsafe(32).encode())
            exchange(b'J', delayed_ack)
        elif mode == 'lost-ack':
            exchange(b'J', lambda conn: conn.sendall(b'A\x00' + secrets.token_urlsafe(32).encode()))
            # The reconnect request has been consumed; deliberately drop A.
            exchange(b'R', lambda conn: None)
        else:
            raise ValueError('Unknown admission fixture')
    threading.Thread(target=worker, daemon=True).start()
    return listener.getsockname()[1]


with tempfile.TemporaryDirectory() as d, contextlib.ExitStack() as stack:
    root_tmp = Path(d)
    crt, key = cert(root_tmp, 'trusted')
    badcrt, badkey = cert(root_tmp, 'untrusted')
    wrongcrt, wrongkey = cert(root_tmp, 'wrong-endpoint', '127.0.0.2')
    trust = root_tmp/'test-roots.pem'
    trust.write_bytes(crt.read_bytes()+wrongcrt.read_bytes())
    api = free_port()
    port = free_port()
    while port == api: port = free_port()
    secret = secrets.token_urlsafe(32)
    env = dict(os.environ, LL_COMMUNITY_ENTRY_KEY=secret,
               LL_COMMUNITY_ADMIN_KEY=secrets.token_urlsafe(32),
               LL_COMMUNITY_DATABASE=':memory:', LL_COMMUNITY_PORT=str(api),
               LL_TRUST_LOCAL_PROXY='0')
    for command, process_port in (
        (['node', str(root/'community-server/server.mjs')], api),
        ([sys.argv[1], '-api', str(api), '-port', str(port), '-cert', str(crt), '-key', str(key)], port)
    ):
        p = stack.enter_context(subprocess.Popen(command, env=env, stdout=subprocess.DEVNULL))
        stack.callback(p.terminate)
        wait_ready(p, process_port)

    server = ThreadingHTTPServer((host, 0), Edge)
    server.socket = tls_context(crt, key).wrap_socket(server.socket, server_side=True)
    stack.callback(server.server_close)
    t = threading.Thread(target=server.serve_forever, daemon=True)
    t.start()
    stack.callback(server.shutdown)
    project = root/'tests/community_lct1_client_fixture/Fixture.csproj'
    print('Building managed fixture', flush=True)
    subprocess.run(['dotnet', 'build', str(project), '--artifacts-path', str(root_tmp/'build')],
                   check=True, timeout=90)
    dll = next((root_tmp/'build/bin').rglob('Fixture.dll'))
    if os.name == 'nt':
        # The production client uses OS certificate verification, not an accepting
        # validation callback. Only an ephemeral GitHub-hosted VM may install this
        # short-lived fixture root temporarily; never touch a developer's trust store.
        if os.environ.get('GITHUB_ACTIONS') != 'true' or os.environ.get('RUNNER_ENVIRONMENT') != 'github-hosted':
            raise RuntimeError('Windows fixture trust setup requires ephemeral GitHub-hosted runner')
        if len(sys.argv) != 3:
            raise RuntimeError('Native Windows fixture executable required')
        for trusted_root in (crt, wrongcrt):
            fingerprint = subprocess.check_output(['openssl','x509','-in',str(trusted_root),'-noout','-fingerprint','-sha1'],
                                                   text=True, timeout=10).split('=')[-1].strip().replace(':','')
            if len(fingerprint) != 40 or any(c not in '0123456789ABCDEFabcdef' for c in fingerprint):
                raise RuntimeError('Invalid fixture certificate fingerprint')
            # CurrentUser Root can raise a modal approval dialog on Windows.
            # Use only the disposable hosted VM's LocalMachine Root, with the
            # exact generated certificate removed on every normal/failed exit.
            print(f'Installing temporary fixture trust: {trusted_root.name}', flush=True)
            stack.callback(subprocess.run, ['certutil','-delstore','Root',fingerprint],
                           check=True, timeout=20)
            subprocess.run(['certutil','-f','-addstore','Root',str(trusted_root)],
                           check=True, timeout=20)
    # Start expiring test listeners only after the managed build and trust setup.
    print('Starting TLS rejection fixtures', flush=True)
    untrusted = fake_listener(stack, tls_context(badcrt, badkey), False)
    wrong = fake_listener(stack, tls_context(wrongcrt, wrongkey), False)
    tls12 = fake_listener(stack, tls_context(crt, key, legacy=True), False)
    malformed = fake_listener(stack, tls_context(crt, key), True)
    identity = admission_edge(stack, tls_context(crt, key), 'identity', root_tmp)
    lost_ack = admission_edge(stack, tls_context(crt, key), 'lost-ack', root_tmp)
    cmd = ['dotnet', str(dll), str(port), str(untrusted), str(wrong), str(tls12), str(malformed),
           str(identity), str(lost_ack), str(root_tmp)]
    if os.name == 'nt':
        cmd.append(str(Path(sys.argv[2]).resolve()))
    print('Running managed TLS and native IPC fixture', flush=True)
    subprocess.run(cmd, check=True, timeout=180,
        env=dict(os.environ, SSL_CERT_FILE=str(trust), NO_PROXY=host, no_proxy=host,
                 LL_COMMUNITY_ORIGIN=f'https://{host}:{server.server_port}'))
