#!/usr/bin/env python3
"""Exercise delayed/reordered ACL replies through an actual loopback UDP relay."""
import socket
import subprocess
import sys
import threading
import time


def run(relay, fixture):
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
        probe.bind(("127.0.0.1", 0))
        port = probe.getsockname()[1]
    addr = ("127.0.0.1", port)
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as proxy:
        proxy.bind(("127.0.0.1", 0))
        proxy.settimeout(.02)
        proxy_port = proxy.getsockname()[1]
        stop = threading.Event()
        outcome = {"replay": False, "dropped": 0}
        errors = []

        def forward():
            host = old = None
            sent_at = None
            try:
                while not stop.is_set():
                    now = time.monotonic()
                    if sent_at is not None and not outcome["replay"] and now - sent_at >= 1.8:
                        assert old is not None and host is not None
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
                            elif now - sent_at < 2.8:
                                outcome["dropped"] += 1
                                continue
                        proxy.sendto(data, host)
                    else:
                        host = sender
                        if sent_at is None and len(data) == 128 and data[:8] == b"LLA1UP00" and data[9] == 1:
                            assert old is not None and old[12:14] == bytes(2), "expected zero prior default"
                            assert data[10:12] == b"\x00\x01", "expected first request grants Heal"
                            sent_at = now
                        proxy.sendto(data, addr)
            except Exception as error:
                errors.append(error)

        with subprocess.Popen([relay, "--bind", "127.0.0.1", "--port", str(port),
                               "--discovery-port", "0"], stdout=subprocess.DEVNULL) as proc:
            worker = threading.Thread(target=forward, daemon=True)
            worker.start()
            try:
                time.sleep(.25)
                subprocess.run([fixture, str(port), str(proxy_port)], check=True, timeout=60)
                assert outcome["replay"] and outcome["dropped"] > 0
            finally:
                stop.set()
                worker.join(timeout=3)
                proc.terminate()
                proc.wait(timeout=5)
            if errors:
                raise errors[0]


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit("usage: verify_acl_delayed.py RELAY_BINARY CLIENT_FIXTURE")
    run(*sys.argv[1:])
