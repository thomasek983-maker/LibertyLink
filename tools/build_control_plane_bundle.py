#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Create a reproducible source-only Community control-plane QA bundle.

From an exact commit; no game executables, credentials, database, personal
files, external communication or deployment. Local operator staging only.
"""
import argparse
import gzip
import hashlib
import io
from pathlib import Path, PurePosixPath
import re
import subprocess
import tarfile

ROOT=Path(__file__).resolve().parents[1]
PREFIX="LibertyLink-Control-Plane-QA"
MAX_BYTES=32*1024*1024
README="""LIBERTYLINK COMMUNITY CONTROL-PLANE QA
Source-only staging bundle. This is NOT a game server or 1.0 release.

Before unpacking on the Linux VPS, obtain the separately reviewed
tools/rehearse_control_plane_bundle.py, exact commit and archive SHA256
through the trusted operator approval channel (not from this archive).
Run as a normal user, never sudo:
    python3 rehearse_control_plane_bundle.py --archive <archive.tar.gz> \
        --source-sha <approved-commit> --archive-sha256 <approved-sha256>
The rehearsal validates and extracts to a fresh private temporary tree,
runs Node 24 and disposable operator tests, then removes that tree.

The operator checklist is community-server/deploy/CHECKLIST.md.
Keep the existing root-owned service environment, TLS configuration, SQLite
database and encrypted backups outside this source tree. No secrets are
included or required to verify the bundle.

For an existing approved control plane, the technical operator may run the
staged maintenance checker:
    sudo python3 community-server/deploy/community-ctl.py status
Use check-public.py with the separately approved HTTPS API origin to verify
the public edge without credentials. Never open registration or public game
transport because this source-only bundle passed a test.

Deploying newer source requires a reviewed backup, service-compatible upgrade,
real HTTPS verification and retained rollback. This archive does not perform
that upgrade or modify the running VPS.
"""

def files(sha):
    if not re.fullmatch(r'[a-f0-9]{40}',sha):raise ValueError('Use the exact 40-character commit SHA.')
    actual=subprocess.check_output(['git','rev-parse',sha+'^{commit}'],cwd=ROOT,text=True).strip()
    if actual!=sha:raise ValueError('Source is not the exact requested commit.')
    raw=subprocess.check_output(['git','archive','--format=tar',sha,'community-server','website','LICENSE','VERSION'],cwd=ROOT)
    if len(raw)>MAX_BYTES:raise ValueError('Source bundle exceeds size boundary.')
    found={}
    with tarfile.open(fileobj=io.BytesIO(raw),mode='r:') as tar:
        for item in tar:
            path=PurePosixPath(item.name)
            if path.is_absolute() or '..' in path.parts or not path.parts:
                raise ValueError('Unsafe archive path.')
            if item.isdir():continue
            if not item.isreg():raise ValueError('Linked or special file in source bundle.')
            if path.parts[0] not in ('community-server','website','LICENSE','VERSION'):
                raise ValueError('Unexpected source path.')
            name=path.as_posix();leaf=path.name.lower()
            if (name in found or leaf in {'gtaiv.exe','gtaiv','playgtaiv.exe','.env','recovery-key.txt'} or
                leaf.startswith('sgta4') or leaf.endswith(('.sqlite','.sqlite3','.db','.pem','.key','.dmp','.exe','.dll','.asi'))):
                raise ValueError('Private, executable or duplicate package entry.')
            extracted=tar.extractfile(item)
            if extracted is None:raise ValueError('Missing source file.')
            found[name]=extracted.read()
    for required in ('community-server/server.mjs','community-server/deploy/libertylink-community.service',
                     'community-server/deploy/community-ctl.py','community-server/deploy/check-public.py',
                     'community-server/deploy/verify-community-backup.mjs','community-server/verify-route-catalog.mjs',
                     'community-server/verify-route-catalog.test.mjs','community-server/recovery.test.mjs','website/community.html','VERSION','LICENSE'):
        if required not in found:raise ValueError('Missing expected control-plane source: '+required)
    return found

def digest(data):return hashlib.sha256(data).hexdigest()

def build(sha,output):
    data=files(sha)
    data['QA-SOURCE.txt']=(sha+'\n').encode()
    data['START-HERE.txt']=README.encode()
    data['SHA256SUMS.txt']=''.join(digest(data[name])+'  '+name+'\n' for name in sorted(data)).encode()
    # Deterministic gzip metadata and tar times/owners. Output cannot replace
    # an existing deliverable; select a new filename explicitly.
    with output.open('xb') as f, gzip.GzipFile(fileobj=f,mode='wb',filename='',mtime=0) as zipped:
        with tarfile.open(fileobj=zipped,mode='w|',format=tarfile.PAX_FORMAT) as tar:
            for name in sorted(data):
                payload=data[name]
                info=tarfile.TarInfo(PREFIX+'/'+name);info.size=len(payload);info.mode=0o644
                info.mtime=0;info.uid=0;info.gid=0;info.uname='';info.gname=''
                tar.addfile(info,io.BytesIO(payload))
    # Read back every entry and verify exact bytes, without extracting anything.
    with tarfile.open(output,'r:gz') as tar:
        seen=set()
        for item in tar:
            name=item.name.removeprefix(PREFIX+'/')
            if item.name!=PREFIX+'/'+name or name not in data or name in seen or not item.isreg():
                raise ValueError('Unexpected output archive entry.')
            if tar.extractfile(item).read()!=data[name]:raise ValueError('Output archive content mismatch.')
            seen.add(name)
        if seen!=set(data):raise ValueError('Output archive missing source files.')
    print(f'{digest(output.read_bytes())}  {output.name}')
    return 0
def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-sha',required=True)
    parser.add_argument('--output',required=True,type=Path)
    args=parser.parse_args()
    return build(args.source_sha,args.output)
if __name__=='__main__':raise SystemExit(main())
