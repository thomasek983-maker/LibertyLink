#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compile exact Foundation language policy + native labels in fresh no-game children."""
from pathlib import Path
import platform
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
if platform.system() != 'Darwin':
    raise SystemExit('Run the real Mac launcher child probe on macOS')
source = (root/'desktop/macos/LibertyLink.swift').read_text(encoding='utf-8')
helper = source.split('// BEGIN MacLanguagePreference',1)[1].split('// END MacLanguagePreference',1)[0].split('\n',1)[1]
patch = (root/'tools/patch_liberty_pro_max.py').read_text(encoding='utf-8')
# Actual Mac draw and toast transform must use the same common translator.
assert 'PutString(at, llmp_native::ui_text(s), kLineSize);' in patch
assert 'PutString(g_strings + 16, llmp_native::ui_text(text), kMessageSize);' in patch
with tempfile.TemporaryDirectory(prefix='ll-mac-language-') as name:
    work=Path(name)
    core=work/'MacLanguagePreference.swift';core.write_text('import Foundation\n'+helper)
    child=work/'native-language-probe';swift=work/'language-fixture'
    subprocess.run(['xcrun','clang++','-std=c++20','-Wall','-Wextra','-Werror',
        '-I'+str(root/'game-adapters/liberty-pro-max'),str(root/'tests/macos_game_language_probe.cpp'),'-o',str(child)],check=True)
    subprocess.run(['xcrun','swiftc','-disable-sandbox','-swift-version','5','-parse-as-library',
        str(core),str(root/'tests/macos_game_language_test.swift'),'-o',str(swift)],check=True)
    subprocess.run([str(swift),str(child)],check=True,timeout=30)
