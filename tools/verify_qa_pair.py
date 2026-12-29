#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Verify a matched Windows/macOS internal QA pair without publishing a release.

The two outer GitHub artifacts must already be extracted. Inspect inner
archives and exact source manifest, never extract executables or game files.
Success means packaging/provenance only, not verified GTA IV gameplay.
"""
import argparse
import hashlib
import importlib.util
import json
from pathlib import Path, PurePosixPath
import re
import stat
import subprocess
import sys
import zipfile

ROOT=Path(__file__).resolve().parents[1]
WINDOWS={"LibertyLink-Setup.exe","LibertyLink-Windows-LAN-QA.zip"}
MAC={"LibertyLink-macOS-LAN-QA.zip"}
REQUIRED_WINDOWS=("LibertyLink.exe","LibertyLink-Dashboard.exe","LibertyLink-Server.exe",
    "LibertyLink-LAN-Bridge.txt","QA-SOURCE.txt","payload/LibertyLink-Version.txt",
    "payload/iv-coop.asi","payload/dinput8.dll","payload/SHA256SUMS.txt","payload/LOADER-SHA256.txt")
MAC_PROJECT="LibertyLink.app/Contents/Resources/project/"
MAX_ARCHIVE_BYTES=512*1024*1024
MAX_TEXT=65536

class Refusal(RuntimeError): pass

def digest(stream):
    h=hashlib.sha256()
    for block in iter(lambda:stream.read(1024*1024),b''):h.update(block)
    return h.hexdigest()
def file_digest(path):
    if not path.is_file() or path.is_symlink() or path.stat().st_size>MAX_ARCHIVE_BYTES:raise Refusal(f"Unsafe/missing artifact: {path.name}")
    with path.open('rb') as f:return digest(f)
def text_file(path):
    if not path.is_file() or path.is_symlink() or path.stat().st_size>MAX_TEXT:raise Refusal(f"Unsafe/missing text artifact: {path.name}")
    return path.read_text(encoding='ascii')
def sums(text,expected):
    found={}
    for line in text.splitlines():
        m=re.fullmatch(r'([a-f0-9]{64})  ([A-Za-z0-9._-]+)',line)
        if not m or m[2] in found:raise Refusal("Malformed or duplicate SHA256 inventory.")
        found[m[2]]=m[1]
    if set(found)!=set(expected):raise Refusal("Artifact SHA256 inventory differs from expected names.")
    return found
def require_hash(actual,expected,label):
    if actual!=expected:raise Refusal(f"SHA256 mismatch: {label}")
def outer(folder,expected):
    manifest=sums(text_file(folder/'SHA256SUMS.txt'),expected)
    for name,value in manifest.items():require_hash(file_digest(folder/name),value,name)
    return manifest

def zip_index(archive):
    index={};total=0
    for item in archive.infolist():
        name=item.filename.replace('\\','/')
        p=PurePosixPath(name)
        if (not name or name.startswith('/') or re.match(r'^[A-Za-z]:',name) or '\0' in name or
            '..' in p.parts or '.' in p.parts or item.flag_bits&1 or stat.S_ISLNK(item.external_attr>>16)):
            raise Refusal("Unsafe archive entry.")
        if item.is_dir():continue
        name=p.as_posix()
        if name in index:raise Refusal("Duplicate normalized archive entry.")
        total+=item.file_size
        if total>MAX_ARCHIVE_BYTES or len(index)>=10000:raise Refusal("Unexpected archive expansion size.")
        lower=p.name.lower()
        # Ignore only resource-fork metadata names from Apple's ditto archive.
        if not (p.parts[0]=='__MACOSX' and lower.startswith('._')):
            if (lower in {'gtaiv.exe','playgtaiv.exe','gtaiv','id_rsa','id_ed25519','recovery-key.txt','.env'} or
                lower.startswith('sgta4') or lower.endswith(('.sqlite','.sqlite3','.pem','.key','.db','.dmp'))):
                raise Refusal("Game, save, credential or private diagnostic file in package.")
        index[name]=item
    return index
def member_text(z,index,name):
    item=index.get(name)
    if not item or item.file_size>MAX_TEXT:raise Refusal(f"Missing/oversized package text: {name}")
    return z.read(item).decode('ascii')
def member_digest(z,index,name):
    if name not in index:raise Refusal(f"Missing package component: {name}")
    with z.open(index[name]) as f:return digest(f)
def require_source(text,sha):
    if text.strip()!=sha:raise Refusal("Package source marker does not match expected commit.")
def verify_pair(windows,mac,sha,root=ROOT):
    if not re.fullmatch(r'[a-f0-9]{40}',sha):raise Refusal("Expected a complete source commit SHA.")
    win_hash=outer(windows,WINDOWS);mac_hash=outer(mac,MAC)
    require_source(text_file(mac/'QA-SOURCE.txt'),sha)
    spec=importlib.util.spec_from_file_location('mac_manifest',root/'tools/macos-native-manifest.py')
    module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
    expected_manifest=module.manifest(root)
    if text_file(mac/'NATIVE-MANIFEST')!=expected_manifest:raise Refusal("Mac native manifest differs from exact checkout.")
    with zipfile.ZipFile(windows/'LibertyLink-Windows-LAN-QA.zip') as z:
        index=zip_index(z)
        for name in REQUIRED_WINDOWS:
            if name not in index:raise Refusal(f"Missing Windows component: {name}")
        require_source(member_text(z,index,'QA-SOURCE.txt'),sha)
        if member_text(z,index,'payload/LibertyLink-Version.txt').splitlines()!=expected_manifest.splitlines()[:3]:
            raise Refusal("Windows release/protocol/adapter manifest differs from Mac source.")
        bridge=member_text(z,index,'LibertyLink-LAN-Bridge.txt').splitlines()
        if len(bridge)!=2 or bridge[0]!='LibertyLink-LAN-Bridge/2':raise Refusal("Unexpected Windows bridge version.")
        require_hash(member_digest(z,index,'LibertyLink.exe'),bridge[1],"Windows native bridge")
        for inventory,name in [('payload/SHA256SUMS.txt','iv-coop.asi'),('payload/LOADER-SHA256.txt','dinput8.dll')]:
            expected=sums(member_text(z,index,inventory),{name})[name]
            require_hash(member_digest(z,index,'payload/'+name),expected,name)
    with zipfile.ZipFile(mac/'LibertyLink-macOS-LAN-QA.zip') as z:
        index=zip_index(z)
        for name in ("LibertyLink.app/Contents/MacOS/LibertyLink",MAC_PROJECT+"bin/LibertyLink-Server"):
            if name not in index:raise Refusal("Missing native Mac application/relay component.")
        if member_text(z,index,MAC_PROJECT+'NATIVE-MANIFEST')!=expected_manifest:
            raise Refusal("Embedded Mac native manifest differs from exact checkout.")
        names=list(module.TOOLS)+module.port_files(root)+[
            p.relative_to(root).as_posix() for p in (root/'game-adapters/liberty-pro-max').iterdir()
        ]
        for name in names:
            require_hash(member_digest(z,index,MAC_PROJECT+name),file_digest(root/name),"Mac bundled "+name)
        sources=('game-adapters/liberty-pro-max',)+module.PORT
        bundled={name[len(MAC_PROJECT):] for name in index if name.startswith(tuple(MAC_PROJECT+folder+'/' for folder in sources))}
        if bundled!={n for n in names if n.startswith(tuple(folder+'/' for folder in sources))}:
            raise Refusal("Mac adapter archive contains an unexpected extra file.")
    return {"source":sha,"windows":win_hash,"macOS":mac_hash,"packagingVerified":True,"actualGameplayVerified":False}

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-sha',required=True)
    parser.add_argument('--windows-dir',required=True,type=Path)
    parser.add_argument('--mac-dir',required=True,type=Path)
    args=parser.parse_args()
    try:
        if subprocess.check_output(['git','rev-parse','HEAD'],cwd=ROOT,text=True).strip()!=args.source_sha:
            raise Refusal("Checkout is not the expected exact source commit.")
        subprocess.run(['git','diff','--quiet','HEAD','--','tools','game-adapters','game-client/grandcoop','third_party/grandcoopiv','VERSION'],cwd=ROOT,check=True)
        print(json.dumps(verify_pair(args.windows_dir,args.mac_dir,args.source_sha),indent=2))
    except (Refusal,OSError,UnicodeError,zipfile.BadZipFile,ValueError,subprocess.CalledProcessError) as e:
        print(f"QA pair refused: {e}",file=sys.stderr);return 1
    return 0
if __name__=='__main__':sys.exit(main())
