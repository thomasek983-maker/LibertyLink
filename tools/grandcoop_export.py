#!/usr/bin/env python3
"""Copies the pinned GrandCoopIV sources and LibertyLink's replacement layer into
a generated game tree (src/grandcoopiv/{client,shared}) and checks the pin."""
import hashlib
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
VENDOR = ROOT / 'third_party/grandcoopiv'
LAYER = ROOT / 'game-client/grandcoop'
COMMIT = '04eabbbec111f891289003d6106d53d9b9d4c1c9'


def vendored():
    return sorted(p for p in VENDOR.rglob('*') if p.is_file() and p.name not in ('UPSTREAM.md', 'SHA256SUMS'))


def sums():
    return ''.join(f'{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.relative_to(VENDOR).as_posix()}\n' for p in vendored())


def verify():
    if (VENDOR / 'SHA256SUMS').read_text() != sums():
        raise ValueError('GrandCoopIV sources differ from the pinned upstream files')
    clash = {p.name for p in LAYER.iterdir()} & {p.name for p in (VENDOR / 'src/client').iterdir()}
    if clash:
        raise ValueError(f'Replacement layer shadows an upstream file: {sorted(clash)}')


def export(source_dir):
    """source_dir: the generated tree's src directory."""
    verify()
    target = Path(source_dir) / 'grandcoopiv'
    if target.exists():
        raise ValueError('GrandCoopIV export already exists')
    for origin, name in ((VENDOR / 'src/client', 'client'), (VENDOR / 'src/shared', 'shared'), (LAYER, 'client')):
        (target / name).mkdir(parents=True, exist_ok=True)
        for path in sorted(origin.iterdir()):
            if path.is_file():
                (target / name / path.name).write_bytes(path.read_bytes())
    (target / 'LICENSE').write_bytes((VENDOR / 'LICENSE').read_bytes())


if __name__ == '__main__':
    if sys.argv[1:] == ['--write-sums']:
        (VENDOR / 'SHA256SUMS').write_text(sums())
    elif len(sys.argv) == 3 and sys.argv[1] == '--upstream':
        # Byte comparison with a checkout of the pinned upstream commit.
        import subprocess
        repo = sys.argv[2]
        bad = [str(p) for p in vendored() if subprocess.run(['git', '-C', repo, 'show', f'{COMMIT}:{p.relative_to(VENDOR).as_posix()}'], capture_output=True).stdout != p.read_bytes()]
        sys.exit('Differs from upstream: ' + ', '.join(bad) if bad else print(f'{len(vendored())} files byte-identical to {COMMIT}'))
    elif len(sys.argv) == 1:
        verify()
        print('GrandCoopIV pin PASS')
    else:
        sys.exit('Usage: grandcoop_export.py [--write-sums | --upstream <checkout>]')
