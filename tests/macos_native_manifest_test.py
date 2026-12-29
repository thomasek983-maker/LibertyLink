#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Source-only regression; fixtures never launch a game or use a real profile."""
from pathlib import Path
import tempfile
import shutil
import subprocess
import sys
import platform

root = Path(__file__).resolve().parents[1]
script = root / "tools/macos-native-manifest.py"


def fingerprint(project):
    return subprocess.check_output([sys.executable, str(script), str(project)])


with tempfile.TemporaryDirectory() as work:
    work = Path(work).resolve()
    project = work / "copy"
    project.mkdir()
    for path in ("tools", "game-adapters/liberty-pro-max", "game-client/grandcoop", "third_party/grandcoopiv"):
        shutil.copytree(root / path, project / path, ignore=shutil.ignore_patterns("__pycache__"))
    shutil.copyfile(root / "VERSION", project / "VERSION")
    source = fingerprint(root)
    assert source == fingerprint(project)
    adapter = project / "game-adapters/liberty-pro-max/llmp_native_net.h"
    data = adapter.read_bytes()
    adapter.write_bytes(data + b"\n// synthetic change\n")
    modified = fingerprint(project)
    assert modified != source and modified.splitlines()[:3] == source.splitlines()[:3]
    adapter.write_bytes(data)
    assert fingerprint(project) == source
    adapter.unlink()
    assert subprocess.run([sys.executable, str(script), str(project)], capture_output=True).returncode
    adapter.symlink_to(root / "game-adapters/liberty-pro-max/llmp_native_net.h")
    assert subprocess.run([sys.executable, str(script), str(project)], capture_output=True).returncode
    adapter.unlink()
    adapter.write_bytes(data)
    ported = project / "third_party/grandcoopiv/src/client/ped_sync_helper.hpp"
    data = ported.read_bytes()
    ported.write_bytes(data + b"\n")
    assert fingerprint(project) != source
    ported.write_bytes(data)
    assert fingerprint(project) == source
    patch = project / "tools/patch_trainer_permissions.py"
    patch.write_bytes(patch.read_bytes() + b"\n# synthetic change\n")
    assert fingerprint(project) != source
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
    print("MAC SOURCE MANIFEST: deterministic, source and tool changes, missing input, symlink rejection PASS")

    if platform.system() == "Darwin":
        launcher = (root / "desktop/macos/LibertyLink.swift").read_text()
        core = work / "NativeManifest.swift"
        source = launcher.split("// BEGIN MacNativeManifest", 1)[1].split("// END MacNativeManifest", 1)[0].split("\n", 1)[1]
        core.write_text("import Foundation\n" + source)
        binary = work / "witness-test"
        subprocess.run(["xcrun", "swiftc", "-disable-sandbox", "-swift-version", "5", "-parse-as-library",
                        str(core), str(root / "tests/macos_native_manifest_test.swift"), "-o", str(binary)], check=True)
        subprocess.run([str(binary), str(work)], check=True, timeout=20)
