# SPDX-License-Identifier: GPL-3.0-only
"""Disposable Node Entry v1 + compiled LCT1 + real TLS sockets, no persistent account."""
import contextlib
import http.client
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
import time

if not __debug__:
    raise RuntimeError("Run with assertions enabled")
host = "127.0.0.1"
scope = dict(version=1, context="Community", server="official-community", mode="Freeroam")


def free_port():
    with socket.socket() as s:
        s.bind((host, 0))
        return s.getsockname()[1]


def post(path, data, token="", status=200):
    c = http.client.HTTPConnection(host, api, timeout=4)
    try:
        headers = {"Content-Type": "application/json"}
        if token:
            headers["Authorization"] = "Bearer " + token
        c.request("POST", "/v1/" + path, json.dumps(data), headers)
        r = c.getresponse()
        assert r.status == status, (path, r.status)
        return json.loads(r.read())
    finally:
        c.close()


def exact(s, n):
    data = b""
    while len(data) < n:
        chunk = s.recv(n - len(data))
        assert chunk, "unexpected EOF"
        data += chunk
    return data


def connect():
    sock = stack.enter_context(socket.create_connection((host, port), timeout=8))
    s = stack.enter_context(ctx.wrap_socket(sock, server_hostname=host))
    assert s.version() == "TLSv1.3" and exact(s, 4) == b"LCT1"
    return s, exact(s, 43).decode()


def issue(token, challenge, previous=None, status=200):
    data = dict(scope, challenge=challenge, previous=previous)
    return post("entry", data, token, status).get("ticket")


def join(token, previous=None):
    s, challenge = connect()
    ticket = issue(token, challenge, previous)
    s.sendall((("R" + previous if previous else "J") + ticket).encode())
    assert exact(s, 1) == b"A"
    return s, exact(s, 1)[0], exact(s, 43).decode()


def closed(s, payload=b""):
    try:
        if payload:
            s.sendall(payload)
        assert s.recv(1) == b""
    except (ConnectionResetError, BrokenPipeError, ssl.SSLEOFError):
        pass


def pose(n, x=1):
    return b"P" + struct.pack("!Ifff", n, x, 2, 3)


def start(args, env):
    p = subprocess.Popen(args, env=env, stdout=subprocess.PIPE)
    stack.callback(p.wait, timeout=5)
    stack.callback(p.terminate)
    for _ in range(200):
        if p.poll() is not None:
            raise RuntimeError("fixture process failed")
        import select
        if select.select([p.stdout], [], [], 0.05)[0]:
            assert b"loopback" in p.stdout.readline() or args[0] == "node"
            return p
    raise RuntimeError("startup timeout")


with contextlib.ExitStack() as stack:
    tmp = Path(stack.enter_context(tempfile.TemporaryDirectory()))
    api, port = free_port(), free_port()
    while port == api:
        port = free_port()
    cert, key = tmp / "cert.pem", tmp / "key.pem"
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                    "-subj", "/CN=localhost", "-addext", "subjectAltName=IP:127.0.0.1",
                    "-days", "1", "-keyout", key, "-out", cert], check=True, stderr=subprocess.DEVNULL)
    ctx = ssl.create_default_context(cafile=str(cert))
    env = dict(PATH=os.environ["PATH"], LL_COMMUNITY_ENTRY_KEY=secrets.token_urlsafe(32))
    issuer = start(["node", str(Path(__file__).resolve().parent.parent / "server.mjs")],
                   dict(env, LL_COMMUNITY_DATABASE=":memory:", LL_COMMUNITY_PORT=str(api),
                        LL_COMMUNITY_ADMIN_KEY=secrets.token_urlsafe(32)))
    start((sys.argv[1:] or ["./community-transport"]) +
          ["-api", str(api), "-port", str(port), "-cert", cert, "-key", key], env)
    with socket.create_connection((host, port), timeout=5) as raw:
        try:
            ssl.create_default_context().wrap_socket(raw, server_hostname=host)
            raise AssertionError("unexpected certificate trust")
        except ssl.SSLCertVerificationError:
            pass
    accounts = [post("accounts", dict(username="tester" + str(i),
                                     password=secrets.token_urlsafe(24)), status=201)["token"]
                for i in range(5)]
    a, b, c, d, e = accounts
    first, ch = connect()
    stolen = issue(a, ch)
    other, ch2 = connect()
    assert ch2 != ch
    closed(other, b"J" + stolen.encode())
    closed(first, b"J" + stolen.encode())
    left, i, old = join(a)
    right, j, right_id = join(b)
    assert i != j
    left.sendall(pose(1))
    assert exact(left, 2) == b"S\0"
    right.sendall(pose(1, 7))
    assert exact(right, 19) == b"S\1" + bytes([i]) + pose(1)[1:]
    denied, challenge = connect()
    issue(b, challenge, old, 403)
    issue(a, challenge, None, 409)
    closed(denied, b"H")
    new, k, rotated = join(a, old)
    assert k == i and rotated != old
    closed(left)
    issue(a, challenge, old, 403)
    # Reserve all seats, then refuse a fifth distinct account.
    third, _, prev = join(c)
    fourth, _, _ = join(d)
    fifth, ch = connect()
    closed(fifth, b"J" + issue(e, ch).encode())
    closed(third, pose(1, float("nan")))
    third, _, _ = join(c, prev)
    third.sendall(pose(1))
    assert exact(third, 1) == b"S"
    exact(third, exact(third, 1)[0] * 17)
    time.sleep(.12)
    closed(third, pose(1))
    closed(fourth, b"Q")
    fifth, _, _ = join(e)
    closed(fifth, b"Q")
    post("logout", {}, a)
    closed(new)  # Active sweep must evict an idle socket within 8 seconds.
    issuer.terminate()
    issuer.wait(timeout=4)
    closed(right, pose(2))
    print("PASS TLS, challenge/replay, two peers, reconnect/eviction, capacity, NaN,"
          " sequence, quit, idle revocation, issuer outage")
