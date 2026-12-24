#!/usr/bin/env python3
"""Verify the exact upstream source and licence before applying any LLMP changes."""
from pathlib import Path
import hashlib
import json
import subprocess
import sys

LOCK = json.loads(Path(__file__).with_name('upstream-lock.json').read_text())

def git(repo, *args):
    return subprocess.check_output(['git', '-C', str(repo), *args], text=True).strip()

def verify(repo, platform):
    repo = Path(repo).resolve()
    entry = LOCK[platform]
    actual = git(repo, 'rev-parse', 'HEAD')
    if actual != entry['commit']:
        raise ValueError(f'Unsupported upstream revision {actual}; expected {entry["commit"]}')
    if git(repo, 'status', '--porcelain', '--untracked-files=all'):
        raise ValueError('Use a clean dedicated source checkout')
    for path, sha in entry['files'].items():
        tracked = git(repo, 'rev-parse', f'HEAD:{path}')
        local = git(repo, 'hash-object', f'--path={path}', path)
        if tracked != sha or local != sha:
            raise ValueError(f'Source fingerprint mismatch for {path}')
    return entry

def verify_game(path):
    h = hashlib.sha256()
    with Path(path).open('rb') as f:
        for block in iter(lambda: f.read(1024 * 1024), b''):
            h.update(block)
    if h.hexdigest() != LOCK['macos']['game_sha256']:
        raise ValueError('GTAIV.exe SHA-256 mismatch; use the legitimate upstream-supported 1.0.8.0 executable')
    return h.hexdigest()

if __name__=='__main__':
    try:
        if len(sys.argv) != 3:
            raise ValueError('Usage: verify_upstream.py <windows|macos|game> <path>')
        if sys.argv[1] == 'game':
            print('Game fingerprint:', verify_game(sys.argv[2]))
        elif sys.argv[1] in ('windows', 'macos'):
            print('Source fingerprint:', verify(sys.argv[2], sys.argv[1])['commit'])
        else:
            raise ValueError('Unknown platform')
    except (ValueError, OSError, subprocess.CalledProcessError) as e:
        sys.exit(str(e))
