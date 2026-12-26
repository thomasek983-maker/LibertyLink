#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
from pathlib import Path
import shutil, subprocess, tempfile, platform, sys
root=Path(__file__).resolve().parents[1]
script=root/'tools/macos-native-manifest.py'
def marker(project):
    return subprocess.check_output([sys.executable,str(script),str(project)]).decode('ascii')
with tempfile.TemporaryDirectory() as work:
    work=Path(work)
    project=work/'copied';project.mkdir()
    for path in ('tools','game-adapters'):
        shutil.copytree(root/path,project/path,ignore=shutil.ignore_patterns('__pycache__'))
    shutil.copyfile(root/'VERSION',project/'VERSION')
    first=marker(root);assert first==marker(project)
    code=project/'game-adapters/liberty-pro-max/llmp_native_net.h'
    original=code.read_bytes();code.write_bytes(original+b'\n// independent fixture change\n')
    second=marker(project);assert first.splitlines()[:3]==second.splitlines()[:3] and first!=second
    code.write_bytes(original);assert first==marker(project)
    code.unlink();code.symlink_to(root/'game-adapters/liberty-pro-max/llmp_native_net.h')
    assert subprocess.run([sys.executable,str(script),str(project)],capture_output=True).returncode!=0
    code.unlink();code.write_bytes(original)
    code.unlink()
    # Missing an expected source must change the fingerprint or reject, never match.
    p=subprocess.run([sys.executable,str(script),str(project)],capture_output=True)
    assert p.returncode!=0 or p.stdout.decode('ascii')!=first
    # The runtime downloader must reject altered manifests and preexisting or
    # symlinked destinations before fetching (no network in this regression).
    runtime=work/'runtime-checkout';runtime.mkdir()
    fetch=root/'tools/fetch-mac-runtime.sh'
    expected='liberty 81f4bd71c2bf61ebb39fc3ec361c2be406ad91e3\n'
    (runtime/'X86RECOMP').write_text('liberty invalid\n')
    assert subprocess.run(['bash',str(fetch),str(runtime)],capture_output=True,timeout=5).returncode != 0
    assert not (runtime/'vendor').exists()
    (runtime/'X86RECOMP').write_text(expected)
    (runtime/'vendor').mkdir()
    preserved=runtime/'vendor/x86recomp';preserved.mkdir()
    marker_path=preserved/'keep';marker_path.write_text('existing')
    assert subprocess.run(['bash',str(fetch),str(runtime)],capture_output=True,timeout=5).returncode != 0
    assert marker_path.read_text()=='existing'
    shutil.rmtree(runtime/'vendor')
    (runtime/'vendor').symlink_to(work/'not-there',target_is_directory=True)
    assert subprocess.run(['bash',str(fetch),str(runtime)],capture_output=True,timeout=5).returncode != 0
    assert not (work/'not-there').exists()
    print('Mac manifest deterministic, source change, missing file, symlink and runtime pin rejection tests passed.')
    if platform.system()=='Darwin':
        source=(root/'desktop/macos/LibertyLink.swift').read_text(encoding='utf-8')
        core=work/'NativeManifest.swift'
        core.write_text('import Foundation\n'+source.split('// BEGIN MacNativeManifest',1)[1].split('// END MacNativeManifest',1)[0].split('\n',1)[1],encoding='utf-8')
        binary=work/'manifest-test'
        subprocess.run(['xcrun','swiftc','-swift-version','5','-parse-as-library',str(core),str(root/'tests/macos_native_manifest_test.swift'),'-o',str(binary)],check=True)
        subprocess.run([str(binary)],check=True,timeout=20)
