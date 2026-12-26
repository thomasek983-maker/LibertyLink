#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Deterministic fingerprint of the exact bundled Mac adapter/build inputs.
No game files, personal paths, timestamps, Git metadata or credentials in output.
"""
from pathlib import Path
import hashlib, re, stat, sys

TOOLS=("tools/macos-native-manifest.py","tools/build-native-mac.sh","tools/install-native-mac.sh","tools/fetch-mac-runtime.sh",
       "tools/patch_liberty_pro_max.py","tools/patch_trainer_permissions.py","tools/patch_mac_draw_guard.py",
       "tools/verify_upstream.py","tools/upstream-lock.json","VERSION")

def regular(root, name):
    p=root/name
    if not stat.S_ISREG(p.lstat().st_mode) or p.resolve().parent!=p.parent.resolve() or p.is_symlink():
        raise ValueError(f'Unsafe native adapter input: {name}')
    for component in p.parents:
        if component==root:break
        if component.is_symlink():raise ValueError(f'Linked adapter input: {name}')
    size=p.stat().st_size
    if size>4*1024*1024:raise ValueError(f'Unexpectedly large native adapter input: {name}')
    return p.read_bytes()

def manifest(root):
    root=Path(root).resolve(strict=True)
    adapter=root/'game-adapters/liberty-pro-max'
    if not adapter.is_dir() or adapter.is_symlink() or adapter.parent.is_symlink():raise ValueError('Unsafe adapter directory')
    # Only the actual C++ adapter inputs, all exact pinned tool files and VERSION.
    # Reject unexpected files rather than silently omit any new source type.
    files=list(TOOLS)
    for p in adapter.iterdir():
        if p.suffix not in ('.h','.inc') or not p.name.startswith('llmp_'):raise ValueError('Unexpected adapter entry: '+p.name)
        files.append(p.relative_to(root).as_posix())
    if len(files)<=len(TOOLS):raise ValueError('Missing Mac adapter inputs')
    contents={name:regular(root,name) for name in sorted(files)}
    version=contents['VERSION'].decode('ascii').splitlines()
    if (len(version)!=3 or not re.fullmatch(r'LibertyLink=\d+\.\d+\.\d+',version[0]) or
        version[1]!='Protocol=LLN3' or not re.fullmatch(r'AdapterRevision=[A-Za-z0-9._-]{1,80}',version[2])):
        raise ValueError('Invalid native VERSION')
    digest=hashlib.sha256(b'LibertyLink Mac source manifest v1\0')
    for name,data in contents.items():
        digest.update(name.encode('ascii')+b'\0'+hashlib.sha256(data).digest())
    return '\n'.join([*version,'MacAdapterSHA256='+digest.hexdigest()])+'\n'

if __name__=='__main__':
    if len(sys.argv)!=2:raise SystemExit('Usage: macos-native-manifest.py <project root>')
    sys.stdout.write(manifest(sys.argv[1]))
