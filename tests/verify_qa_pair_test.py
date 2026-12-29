#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
from pathlib import Path
import tempfile
import zipfile
import hashlib
import importlib.util
import sys
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import verify_qa_pair as v
spec=importlib.util.spec_from_file_location('mac_manifest',ROOT/'tools/macos-native-manifest.py')
m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
sha='a'*40
manifest=m.manifest(ROOT)
def digest(b):return hashlib.sha256(b).hexdigest()
def inv(name,b):return digest(b)+'  '+name+'\n'
def refuse(fn):
    try:fn()
    except v.Refusal:return
    raise AssertionError("Expected QA pair refusal")
with tempfile.TemporaryDirectory() as work:
    root=Path(work);win=root/'win';mac=root/'mac';win.mkdir();mac.mkdir()
    wi=win/'LibertyLink-Setup.exe';wi.write_bytes(b'not an executable; fixture only')
    wz=win/'LibertyLink-Windows-LAN-QA.zip';mz=mac/'LibertyLink-macOS-LAN-QA.zip'
    def make_win(source=sha,extra=None,different_bridge=False):
        with zipfile.ZipFile(wz,'w') as z:
            files={"LibertyLink.exe":b'native launcher fixture',"LibertyLink-Dashboard.exe":b'dashboard fixture',
                "LibertyLink-Server.exe":b'relay fixture',"QA-SOURCE.txt":source.encode(),
                "payload/LibertyLink-Version.txt":('\n'.join(manifest.splitlines()[:3])+'\n').encode(),
                "payload/iv-coop.asi":b'ASI fixture',"payload/dinput8.dll":b'loader fixture'}
            files['LibertyLink-LAN-Bridge.txt']=('LibertyLink-LAN-Bridge/2\n'+('0'*64 if different_bridge else digest(files['LibertyLink.exe']))+'\n').encode()
            files['payload/SHA256SUMS.txt']=inv('iv-coop.asi',files['payload/iv-coop.asi']).encode()
            files['payload/LOADER-SHA256.txt']=inv('dinput8.dll',files['payload/dinput8.dll']).encode()
            for name,b in files.items():z.writestr(name,b)
            if extra:z.writestr(extra,b'unexpected fixture')
        (win/'SHA256SUMS.txt').write_text(inv(wi.name,wi.read_bytes())+inv(wz.name,wz.read_bytes()),encoding='ascii')
    def make_mac(tamper=False):
        with zipfile.ZipFile(mz,'w') as z:
            z.writestr('LibertyLink.app/Contents/MacOS/LibertyLink',b'SwiftUI fixture')
            z.writestr(v.MAC_PROJECT+'bin/LibertyLink-Server',b'mac relay fixture')
            z.writestr(v.MAC_PROJECT+'NATIVE-MANIFEST',manifest)
            names=list(m.TOOLS)+m.port_files(ROOT)+[p.relative_to(ROOT).as_posix() for p in (ROOT/'game-adapters/liberty-pro-max').iterdir()]
            for name in names:z.writestr(v.MAC_PROJECT+name,b'corrupted' if tamper and name=='VERSION' else (ROOT/name).read_bytes())
        (mac/'SHA256SUMS.txt').write_text(inv(mz.name,mz.read_bytes()),encoding='ascii')
        (mac/'NATIVE-MANIFEST').write_text(manifest,encoding='ascii')
        (mac/'QA-SOURCE.txt').write_text(sha,encoding='ascii')
    make_win();make_mac()
    result=v.verify_pair(win,mac,sha)
    assert result['packagingVerified'] is True and result['actualGameplayVerified'] is False
    make_win(source='b'*40);refuse(lambda:v.verify_pair(win,mac,sha))
    make_win(extra='payload/GTAIV.exe');refuse(lambda:v.verify_pair(win,mac,sha))
    make_win(extra='../unsafe');refuse(lambda:v.verify_pair(win,mac,sha))
    make_win(different_bridge=True);refuse(lambda:v.verify_pair(win,mac,sha))
    make_win();make_mac(tamper=True);refuse(lambda:v.verify_pair(win,mac,sha))
    make_mac();wi.write_bytes(b'changed installer bytes');refuse(lambda:v.verify_pair(win,mac,sha))
    print('PASS QA pair exact source, manifests, module/bridge hashes, wrong-source, unsafe entries and tampered package refusals; no actual game.')
