#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Real native clients and the real relay, with the guest's first return answer
held back so that newer host cuts overtake it. The product headers are not
changed: only a temporary copy delays the first send. Not GTA gameplay."""
import os
import pathlib
import shutil
import socket
import subprocess
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
HEADERS = ROOT / 'game-adapters/liberty-pro-max'
SEND = 'return_disposition_at_=now;return send_return_ack(return_disposition_,now);'
RESEND_MS = 150
RUNS = 3


def free_port():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.bind(('127.0.0.1', 0))
        return s.getsockname()[1]


def main():
    cxx = os.environ.get('CXX') or shutil.which('clang++') or 'g++'
    with tempfile.TemporaryDirectory() as tmp:
        tmp = pathlib.Path(tmp)
        relay = tmp / 'relay'
        subprocess.run(['go', 'build', '-o', str(relay), '.'], cwd=ROOT / 'dedicated-server', check=True)
        source = (ROOT / 'tests/relay_host_car_native_return_integration.cpp').read_text()
        for delay in (230, 700):
            work = tmp / str(delay)
            shutil.copytree(HEADERS, work / 'game-adapters/liberty-pro-max')
            net = work / 'game-adapters/liberty-pro-max/llmp_native_net.h'
            text = net.read_text()
            assert text.count(SEND) == 1, 'return answer send changed; update this fixture'
            net.write_text(text.replace(SEND, 'return_disposition_at_=now;return_ack_sent_=now+std::chrono::milliseconds(%d);return true;' % (delay - RESEND_MS)))
            (work / 'tests').mkdir()
            (work / 'tests/late.cpp').write_text(source)
            for extra in (ROOT / 'tests').glob('*.h*'):
                shutil.copy(extra, work / 'tests')
            subprocess.run([cxx, '-std=c++20', '-pthread', str(work / 'tests/late.cpp'), '-o', str(work / 'late')], check=True)
            for _ in range(RUNS):
                port = free_port()
                server = subprocess.Popen([str(relay), '--bind', '127.0.0.1', '--port', str(port), '--discovery-port', '0'], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                try:
                    time.sleep(.4)
                    run = subprocess.run([str(work / 'late'), str(port)], timeout=60, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True, env={**os.environ, 'LLMP_SYNC_TAKE_HOST_CARS': '1'})
                finally:
                    server.terminate()
                    server.wait()
                if run.returncode:
                    raise SystemExit('delay %d ms: %s' % (delay, run.stderr.strip()[-400:]))
    print('LLV3 native guest answer overtaken by newer host cuts (230 and 700 ms, %d runs each) PASS' % RUNS)


if __name__ == '__main__':
    main()
