#!/usr/bin/env python3
"""Exercise exactly pinned old and current synthetic catalog clients/relays."""
import pathlib
import socket
import subprocess
import sys
import time

def run_case(label, relay, host, guest, candidate, expected):
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.bind(("127.0.0.1", 0))
        port = str(sock.getsockname()[1])
    processes = []
    try:
        server = subprocess.Popen([relay, "--bind", "127.0.0.1", "--port", port,
                                   "--discovery-port", "0"],
                                  stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        processes.append(server)
        time.sleep(0.3)
        if server.poll() is not None:
            raise RuntimeError(f"{label}: relay did not start")
        h = subprocess.Popen([host, "host", port, str(candidate)],
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        processes.append(h)
        # Exact elected host starts first; ordinary guest still registers
        # through actual LLN3 rather than an artificial test-side injection.
        time.sleep(0.7)
        g = subprocess.Popen([guest, "guest", port, str(expected)],
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        processes.append(g)
        gout, _ = g.communicate(timeout=15)
        hout, _ = h.communicate(timeout=15)
        if g.returncode != 0 or h.returncode != 0:
            raise RuntimeError(f"{label}: guest={g.returncode} host={h.returncode}\n"
                               f"{gout.decode(errors='replace')}\n{hout.decode(errors='replace')}")
        print(f"PASS: {label}: {gout.decode(errors='replace').strip()}", flush=True)
    finally:
        for proc in reversed(processes):
            if proc.poll() is None:
                proc.terminate()
            try:
                proc.communicate(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.communicate(timeout=5)

def main():
    if len(sys.argv) != 5:
        raise SystemExit("Usage: relay_mission_catalog_compat_runner.py NEW_RELAY OLD_RELAY NEW_CLIENT OLD_CLIENT")
    new_relay, old_relay, new_client, old_client = [str(pathlib.Path(p).resolve(strict=True)) for p in sys.argv[1:]]
    run_case("new host/client ID85", new_relay, new_client, new_client, 85, 85)
    run_case("new host to old guest ID85", new_relay, new_client, old_client, 85, 0)
    run_case("old host to new guest ID33", new_relay, old_client, new_client, 33, 33)
    run_case("new host/client on old relay ID85", old_relay, new_client, new_client, 85, 0)

if __name__ == "__main__":
    main()
