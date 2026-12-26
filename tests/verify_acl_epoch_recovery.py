#!/usr/bin/env python3
"""Drop one real ACL mutation and replay it only after the Go relay advances epoch."""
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
        outcome = {"dropped": False, "replayed": False}
        errors = []

        def forward():
            host = old = None
            try:
                while not stop.is_set():
                    try:
                        data, sender = proxy.recvfrom(2048)
                    except socket.timeout:
                        continue
                    except ConnectionResetError as error:
                        # Winsock reports ICMP Port Unreachable for an earlier
                        # UDP send as WSAECONNRESET on the next recvfrom. The
                        # fixture closes its ephemeral client before the proxy
                        # stops, so keep forwarding just like unconnected UDP
                        # on Linux. All protocol assertions still must pass.
                        if sys.platform == "win32" and getattr(error, "winerror", None) == 10054:
                            continue
                        raise
                    if sender == addr:
                        if host is None:
                            continue
                        if (old is not None and not outcome["replayed"] and
                                len(data) == 128 and data[:8] == b"LLA1DN00" and
                                data[24:28] != old[24:28]):
                            proxy.sendto(old, addr)
                            outcome["replayed"] = True
                        proxy.sendto(data, host)
                    else:
                        host = sender
                        if (old is None and len(data) == 128 and
                                data[:8] == b"LLA1UP00" and data[9] == 1):
                            assert data[10:12] == b"\x00\x01", "expected first request Heal"
                            old = data
                            outcome["dropped"] = True
                            continue
                        proxy.sendto(data, addr)
            except Exception as error:
                errors.append(error)

        with subprocess.Popen([relay, "--bind", "127.0.0.1", "--port", str(port),
                               "--discovery-port", "0"], stdout=subprocess.DEVNULL) as proc:
            worker = threading.Thread(target=forward, daemon=True)
            worker.start()
            try:
                time.sleep(.25)
                subprocess.run([fixture, str(port), str(proxy_port)], check=True, timeout=30)
                assert outcome["dropped"] and outcome["replayed"]
            finally:
                stop.set()
                worker.join(timeout=3)
                proc.terminate()
                proc.wait(timeout=5)
            if errors:
                raise errors[0]


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit("usage: verify_acl_epoch_recovery.py RELAY_BINARY CLIENT_FIXTURE")
    run(*sys.argv[1:])
