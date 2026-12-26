#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Actual private relay delayed ACL regression, isolated loopback only.

Requires a locally built disposable relay and acl_real_relay_delayed_test C++20
fixture. Never probes/forwards to an existing server or the regular LAN ports.
The fixture programmatically opens the menu without F10 discovery.
"""
import os
import queue
import socket
import subprocess
import sys
import threading
import time

HOST = "127.0.0.1"
FORBIDDEN = (27890, 27891)

def ephemeral(sock):
    sock.bind((HOST, 0))
    p = sock.getsockname()[1]
    if p in FORBIDDEN or p < 1024:
        raise RuntimeError("Unsafe fixture port")
    return p

def clean_environment():
    # Keep only minimal process launch variables; never pass user credentials.
    names = ("PATH", "SystemRoot", "SYSTEMROOT", "WINDIR", "TEMP", "TMP", "TMPDIR")
    env = {name: os.environ[name] for name in names if name in os.environ}
    env["LLMP_UI_LANGUAGE"] = "en"
    return env

def run(relay, fixture):
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
        port = ephemeral(probe)
    addr = (HOST, port)
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as proxy:
        proxy_port = ephemeral(proxy)
        if proxy_port == port:
            raise RuntimeError("Fixture port collision")
        proxy.settimeout(.02)
        stop = threading.Event()
        outcome = {"replay": False, "dropped": 0, "mutations": []}
        errors = []

        def forward():
            host = old = None
            sent_at = None
            try:
                while not stop.is_set():
                    now = time.monotonic()
                    if sent_at is not None and not outcome["replay"] and now - sent_at >= 1.8:
                        if old is None or host is None:
                            raise RuntimeError("No baseline to replay")
                        proxy.sendto(old, host)
                        outcome["replay"] = True
                    try:
                        data, sender = proxy.recvfrom(2048)
                    except socket.timeout:
                        continue
                    if sender == addr:
                        if host is None:
                            continue
                        if len(data) == 128 and data[:8] == b"LLA1DN00":
                            if sent_at is None:
                                old = data
                            elif now - sent_at < 3.6:
                                outcome["dropped"] += 1
                                continue
                        proxy.sendto(data, host)
                    else:
                        # Bind one expected loopback child endpoint on its first
                        # native pose. Never relay arbitrary additional senders.
                        if host is None:
                            if sender[0] != HOST or sender[1] in FORBIDDEN or                                len(data) != 52 or data[:8] != b"LLN3UP00":
                                continue
                            host = sender
                        if sender != host:
                            continue
                        if len(data) == 128 and data[:8] == b"LLA1UP00" and data[9] != 0:
                            command = (data[9], int.from_bytes(data[10:12],"big"),
                                       int.from_bytes(data[20:24],"big"),
                                       int.from_bytes(data[24:28],"big"),
                                       int.from_bytes(data[28:36],"big"))
                            if sent_at is None:
                                if old is None or old[12:14] != bytes(2) or command[:2] != (1,1):
                                    raise RuntimeError("Expected first Heal mutation from zero")
                                sent_at = now
                            outcome["mutations"].append(command)
                        proxy.sendto(data, addr)
            except Exception as error:
                errors.append(error)

        # The ephemeral reservation was released above; verify the spawned
        # child actually owns that exact address before sending ANY packets.
        proc = subprocess.Popen([relay, "--bind", HOST, "--port", str(port),
                                 "--discovery-port", "0"], stdout=subprocess.PIPE,
                                stderr=subprocess.DEVNULL, text=True, env=clean_environment())
        worker = None
        try:
            ready = queue.Queue(maxsize=1)
            reader = threading.Thread(target=lambda: ready.put(proc.stdout.readline()), daemon=True)
            reader.start()
            line = ready.get(timeout=5)
            if proc.poll() is not None or f"listening {HOST}:{port} (trusted LAN only; no authentication)" not in line:
                raise RuntimeError("Disposable relay did not bind the selected endpoint")
            worker = threading.Thread(target=forward, daemon=True)
            worker.start()
            subprocess.run([fixture, str(port), str(proxy_port)], check=True,
                           timeout=25, env=clean_environment())
        finally:
            stop.set()
            if worker is not None:
                worker.join(timeout=3)
            proc.terminate()
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait(timeout=5)
            proc.stdout.close()
        if errors:
            raise errors[0]
        if worker is None or worker.is_alive():
            raise RuntimeError("Proxy worker did not stop")
        if not outcome["replay"] or outcome["dropped"] <= 0:
            raise RuntimeError("Delayed/reordered fault was not exercised")
        commands = outcome["mutations"]
        # The first edit, the EXACT retry, then Heal+Avatar. The blocked
        # stale API/menu attempts and already-confirmed no-op must NOT send.
        if len(commands) != 3 or [c[:2] for c in commands] != [(1,1),(1,1),(1,9)]:
            raise RuntimeError("Unexpected ACL mutations in fault fixture")
        if commands[0][3:] != commands[1][3:] or not commands[0][2] < commands[1][2] < commands[2][2]:
            raise RuntimeError("Retry changed original authority/target or sequence")
        print("PASS proxy dropped newer replies, replayed baseline, forwarded exactly Heal / retry Heal / Heal+Avatar")

if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit("usage: verify_acl_delayed.py RELAY_BINARY ACL_REAL_RELAY_DELAYED_TEST")
    run(*sys.argv[1:])
