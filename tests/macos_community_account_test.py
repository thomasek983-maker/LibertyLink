#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compile the exact launcher account class with an isolated URLProtocol fixture on macOS."""
from pathlib import Path
import subprocess, tempfile, platform, os
root=Path(__file__).resolve().parents[1]
if platform.system()!='Darwin':
    raise SystemExit('Run this native fixture on macOS; Linux source contract is separate.')
source=(root/'desktop/macos/LauncherDashboard.swift').read_text(encoding="utf-8")
start=source.index('// BEGIN CommunityEntryV1')
end=source.index('private struct CommunityCard: View',start)
with tempfile.TemporaryDirectory() as work:
    work=Path(work)
    core=work/'CommunityAccount.swift'
    core.write_text('import Foundation\nimport Combine\n'+source[start:end])
    fixture=work/'account-test'
    subprocess.run(['xcrun','swiftc','-swift-version','5','-D','LL_COMMUNITY_ACCOUNT_TEST','-parse-as-library',
        str(core),str(root/'tests/macos_community_account_test.swift'),'-o',str(fixture)],check=True)
    subprocess.run([str(fixture)],check=True,timeout=30,env={**os.environ,"LL_COMMUNITY_ORIGIN":"https://fixture.invalid"})
