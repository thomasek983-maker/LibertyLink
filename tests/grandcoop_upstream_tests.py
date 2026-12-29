#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Pin, ownership rules and GrandCoopIV's own unmodified tests. No game."""
import concurrent.futures
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
VENDOR = ROOT / 'third_party/grandcoopiv'
subprocess.run([sys.executable, str(ROOT / 'tools/grandcoop_export.py')], check=True)
subprocess.run([sys.executable, str(ROOT / 'tools/grandcoop_ownership_rules.py'), '--check'], check=True)


def run(source, folder):
    exe = Path(folder) / source.stem
    made = subprocess.run([os.environ.get('CXX', 'c++'), '-std=c++20', '-w', f'-I{VENDOR}/src/client', f'-I{ROOT}/game-client/grandcoop',
                           f'-I{VENDOR}/src', str(source), '-o', str(exe)], capture_output=True, text=True)
    if made.returncode:
        return source.name, made.stderr[-1500:]
    done = subprocess.run([str(exe)], capture_output=True, text=True, timeout=120)
    return source.name, '' if done.returncode == 0 else (done.stdout + done.stderr)[-1500:]


sources = sorted((VENDOR / 'tests').glob('test_*.cpp'))
assert len(sources) == 20
with tempfile.TemporaryDirectory() as folder, concurrent.futures.ThreadPoolExecutor(2) as pool:
    bad = [(name, why) for name, why in pool.map(lambda s: run(s, folder), sources) if why]
for name, why in bad:
    print('FAIL', name, why)
if bad:
    sys.exit(1)
print(f'GrandCoopIV upstream tests {len(sources)}/{len(sources)} PASS; real GTA not verified')
