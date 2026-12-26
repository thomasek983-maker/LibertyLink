#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the exact Foundation Process/Pipe wrapper and real Go relay on loopback.

SWIFTC and GO may select installed tools. Run on Linux or on an isolated Mac.
"""
import json
import os
from pathlib import Path
import select
import socket
import subprocess
import tempfile
import time

root = Path(__file__).resolve().parents[1]
source = (root / "desktop/macos/LibertyLink.swift").read_text()
lifetime = source.split("// BEGIN MacRelayLifetime", 1)[1].split("// END MacRelayLifetime", 1)[0].split("\n", 1)[1]
assert 'p.arguments = ["--bind", ip, "--port", port, "--parent-pipe", "--name", displayName]' in source
assert "serverLifetime?.stop()" in source
assert "guard server === process else { return }" in source
assert "if let former = server { finishServer(former, code: former.terminationStatus) }" in source
assert "server === instance, instance.isRunning, hostPhase == .verifying" in source
assert "if report.success && report.protocolName == \"LLN3\"" in source

def hold(ip, port=0):
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        sock.bind((ip, port))
        return sock
    except Exception:
        sock.close()
        raise

def until_released(game, discovery):
    deadline = time.monotonic() + 6
    while time.monotonic() < deadline:
        try:
            with hold("127.0.0.1", game), hold("0.0.0.0", discovery):
                return
        except OSError:
            time.sleep(.05)
    raise AssertionError("relay did not release both ports after owner ended")

def line(proc):
    assert select.select([proc.stdout], [], [], 6)[0], "fixture timed out"
    return proc.stdout.readline().strip()

with tempfile.TemporaryDirectory() as directory:
    tmp = Path(directory)
    helper = tmp / "Lifetime.swift"; fixture = tmp / "fixture"; relay = tmp / "relay"
    helper.write_text("import Foundation\n" + lifetime)
    subprocess.run([os.getenv("SWIFTC", "swiftc"), "-swift-version", "5", "-warnings-as-errors",
                    "-parse-as-library", str(helper), str(root / "tests/macos_relay_lifetime_fixture.swift"), "-o", str(fixture)], check=True)
    subprocess.run([os.getenv("GO", "go"), "build", "-o", str(relay), "."], cwd=root / "dedicated-server", check=True)
    for mode in ("stop", "drop", "kill", "wait", "launch-fail"):
        # Reserve distinct ephemeral ports initially; force discovery conflict in wait mode.
        with hold("127.0.0.1") as g:
            game = g.getsockname()[1]
            d = hold("0.0.0.0")
            discovery = d.getsockname()[1]
        if mode != "wait":
            d.close()
        exe = tmp / "missing" if mode == "launch-fail" else relay
        with subprocess.Popen([str(fixture), str(exe), str(game), str(discovery), mode],
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as p:
            try:
                result = line(p)
                if mode == "launch-fail":
                    assert result == "launch-failed"
                    assert p.wait(timeout=6) == 0
                else:
                    assert result.startswith("pid="), result
                    if mode == "wait":
                        assert line(p) == "status=1"
                        assert p.wait(timeout=6) == 0
                        # Failed discovery bind must unwind the already-open game port.
                        with hold("127.0.0.1", game): pass
                        d.close()
                    else:
                        deadline = time.monotonic() + 6
                        while time.monotonic() < deadline:
                            diag = subprocess.run([str(relay), "diagnose", "--target", "127.0.0.1",
                                "--port", str(game), "--discovery-port", str(discovery), "--timeout-ms", "150"],
                                capture_output=True, text=True, timeout=3)
                            try: report = json.loads(diag.stdout)
                            except ValueError: continue
                            if report.get("success") and report.get("protocol") == "LLN3": break
                        else: raise AssertionError(f"both real LLN3 ports never verified: {diag.stdout} {diag.stderr}")
                        # Kill the owner without Swift deinit or explicit stop.
                        if mode == "kill":
                            p.kill()
                            p.wait(timeout=6)
                        else:
                            p.stdin.write("stop\n"); p.stdin.flush()
                            assert line(p) == "status=0"
                            assert p.wait(timeout=6) == 0
                until_released(game, discovery)
                print(f"Mac relay lifetime {mode}: PASS")
            finally:
                d.close()
                if p.poll() is None:
                    p.kill()
                    p.wait(timeout=6)
