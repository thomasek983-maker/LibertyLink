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
import threading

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


def join_generation(token, previous=None, wire=None):
    s, challenge = connect()
    ticket = issue(token, challenge, previous)
    code = wire or ("r" if previous else "j")
    s.sendall((code + (previous or "") + ticket).encode())
    if wire is not None:
        closed(s)
        return None
    assert exact(s, 1) == b"B"
    peer = exact(s, 24)
    assert int.from_bytes(peer[16:], "big") != 0
    return s, peer, exact(s, 43).decode()


def snapshot(s, n, x=1):
    s.sendall(pose(n, x))
    assert exact(s, 1) == b"T"
    count = exact(s, 1)[0]
    assert count <= 3
    states = {}
    for _ in range(count):
        peer = exact(s, 24)
        assert peer not in states
        states[peer] = exact(s, 16)
    return states


def generation_checks(a, b, c):
    left, first, old = join_generation(a)
    right, second, before = join_generation(b)
    assert first[:16] == second[:16] and first != second
    assert snapshot(left, 1) == {}
    assert snapshot(right, 1, 7) == {first: pose(1)[1:]}
    time.sleep(.13)
    assert snapshot(left, 2, 2) == {second: pose(1, 7)[1:]}
    # Wire negotiation is immutable for a reconnect. Never downgrade to slots.
    join_generation(b, before, wire="R")
    current, rotated, next_binding = join_generation(b, before)
    assert rotated[:16] == second[:16] and rotated != second and next_binding != before
    closed(right)
    time.sleep(.13)
    assert snapshot(left, 3, 3) == {}, "old visual state transferred"
    assert snapshot(current, 1, 9) == {first: pose(3, 3)[1:]}
    time.sleep(.13)
    assert snapshot(left, 4, 4) == {rotated: pose(1, 9)[1:]}
    # Distance budget protects visuals only, and retires the exact incarnation.
    time.sleep(.13)
    closed(current, pose(2, 5000))
    assert snapshot(left, 5, 5) == {}
    current, replaced, next_binding = join_generation(b, next_binding)
    assert replaced not in (first, second, rotated)
    assert snapshot(current, 1, 8) == {first: pose(5, 5)[1:]}
    # Third actor's disconnect must retire old observations immediately.
    third, third_id, third_bind = join_generation(c)
    assert snapshot(third, 1, 3) == {first: pose(5, 5)[1:], replaced: pose(1, 8)[1:]}
    third.close()
    time.sleep(.13)
    assert snapshot(left, 6, 6) == {replaced: pose(1, 8)[1:]}
    third, third_new, _ = join_generation(c, third_bind)
    assert third_new not in (first, second, rotated, replaced, third_id)
    closed(third, b"Q")
    # Revocation must be observed without including stale peer state.
    post("logout", {}, b)
    time.sleep(.13)
    assert snapshot(left, 7, 7) == {}
    closed(current)
    # Duplicate sequence is refused, and reconnect is explicit.
    time.sleep(.13)
    closed(left, pose(7))
    again, first_new, _ = join_generation(a, old)
    assert first_new not in (first, second, rotated, replaced, third_id, third_new)
    assert snapshot(again, 1) == {}
    closed(again, b"Q")
    print("PASS TLS generation identities, reciprocal state, no downgrade, rotating reconnect, stale removal, impossible movement rejection, disconnect, logout and sequence replay")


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
    admin_key = secrets.token_urlsafe(32)
    issuer = start(["node", str(Path(__file__).resolve().parent.parent / "server.mjs")],
                   dict(env, LL_COMMUNITY_DATABASE=":memory:", LL_COMMUNITY_PORT=str(api),
                        LL_COMMUNITY_ADMIN_KEY=admin_key))
    start((sys.argv[1:] or ["./community-transport"]) +
          ["-api", str(api), "-port", str(port), "-cert", cert, "-key", key], env)
    with socket.create_connection((host, port), timeout=5) as raw:
        try:
            ssl.create_default_context().wrap_socket(raw, server_hostname=host)
            raise AssertionError("unexpected certificate trust")
        except ssl.SSLCertVerificationError:
            pass
    legacy = ssl.create_default_context(cafile=str(cert))
    legacy.maximum_version = ssl.TLSVersion.TLSv1_2
    with socket.create_connection((host, port), timeout=5) as raw:
        try:
            legacy.wrap_socket(raw, server_hostname=host)
            raise AssertionError("TLS 1.2 unexpectedly accepted")
        except ssl.SSLError:
            pass
    accounts = [post("accounts", dict(username="tester" + str(i),
                                     password=secrets.token_urlsafe(24)), status=201)["token"]
                for i in range(5)]
    if os.environ.get("LLMP_MAC_GENERATION_MAILBOX_FIXTURE"):
        from verify_mac_mailbox import run_generation as run_mac_generation
        run_mac_generation(os.environ["LLMP_MAC_GENERATION_MAILBOX_FIXTURE"], accounts,
                           join_generation, post, exact, pose, closed)
        raise SystemExit(0)
    if os.environ.get("LLMP_MAC_MAILBOX_FIXTURE"):
        from verify_mac_mailbox import run as run_mac_mailbox
        run_mac_mailbox(os.environ["LLMP_MAC_MAILBOX_FIXTURE"], accounts, join, post, exact, pose, closed)
        raise SystemExit(0)  # ExitStack still stops both disposable services.
    a, b, c, d, e = accounts
    if os.environ.get("LL_VERIFY_CAPACITY") == "1":
        def capacity(n):
            with contextlib.closing(http.client.HTTPConnection(host,api,timeout=4)) as connection:
                connection.request("PATCH","/v1/admin/settings",json.dumps({"maxPlayers":n}),
                    {"Content-Type":"application/json","Authorization":"Bearer "+admin_key})
                result=connection.getresponse();assert result.status==200
                assert json.loads(result.read())["maxPlayers"]==n
        def refused(token):
            client, challenge=connect()
            closed(client,b"j"+issue(token,challenge).encode())
        capacity(1)
        left,first,old=join_generation(a)
        refused(b)
        capacity(2)
        right,second,_=join_generation(b)
        capacity(1)
        again,rotated,_=join_generation(a,old)
        assert rotated!=first and rotated[:16]==second[:16]
        closed(left)
        refused(c)
        closed(again,b"Q")
        refused(c)  # one reservation still fills the lowered limit
        closed(right,b"Q")
        last,_,_=join_generation(c)
        assert snapshot(last,1)=={}
        closed(last,b"Q")
        print("PASS actual TLS capacity changes, exact reconnect, no eviction and release")
        sys.exit(0)
    if os.environ.get("LL_VERIFY_GENERATIONS") == "1":
        generation_checks(a, b, c)
        sys.exit(0)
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
    # Keep one idle authenticated peer and an actively exchanging peer. The idle
    # connections must be rejected by the sweep without sending their own frames.
    idle, _, _ = join(e)
    right, _, right_id = join(b, right_id)
    outage = threading.Event()
    traffic_stop = threading.Event()
    traffic_errors = []
    exchanges = []
    def traffic():
        n = 1
        try:
            while not traffic_stop.is_set():
                right.sendall(pose(n))
                assert exact(right, 1) == b"S"
                exact(right, exact(right, 1)[0] * 17)
                exchanges.append(n)
                n += 1
                traffic_stop.wait(.15)
        except (OSError, ssl.SSLError, AssertionError) as err:
            if not outage.is_set():
                traffic_errors.append(type(err).__name__)
    worker = threading.Thread(target=traffic, daemon=True)
    worker.start()
    try:
        until = time.monotonic() + 3
        while not exchanges and time.monotonic() < until:
            time.sleep(.025)
        assert exchanges, "no concurrent room traffic"
        started = time.monotonic()
        post("logout", {}, a)
        new.settimeout(12)
        closed(new)
        revoked_s = time.monotonic()-started
        assert revoked_s < 12 and not traffic_errors
        count = len(exchanges)
        assert count >= 1
        outage.set()
        started = time.monotonic()
        issuer.terminate()
        issuer.wait(timeout=4)
        idle.settimeout(12)
        closed(idle)
        outage_s = time.monotonic()-started
        assert outage_s < 12 and not traffic_errors
    finally:
        traffic_stop.set()
        worker.join(timeout=10)
        assert not worker.is_alive(), "traffic worker did not stop"
    print(f"PASS TLS, challenge/replay, two peers, reconnect/eviction, capacity, NaN, sequence, quit; "
          f"idle revocation under traffic {revoked_s:.2f}s, idle issuer outage {outage_s:.2f}s "
          f"after {count} concurrent exchanges (fixture measurements, not guaranteed maximum)")
