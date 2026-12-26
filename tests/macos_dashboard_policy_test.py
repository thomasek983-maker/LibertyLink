#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Compile and run the exact Foundation-only dashboard policy on Linux or Mac."""
from pathlib import Path
import os
import subprocess
import tempfile
root=Path(__file__).resolve().parents[1]
text=(root/'desktop/macos/LibertyLink.swift').read_text(encoding='utf-8')
policy=text.split('// BEGIN MacDashboardPolicy',1)[1].split('// END MacDashboardPolicy',1)[0].split('\n',1)[1]
server_type='struct LANServer: Codable, Identifiable, Hashable {'+text.split('struct LANServer: Codable, Identifiable, Hashable {',1)[1].split('struct LocalAddress:',1)[0]
policy+='\n'+server_type
swift=os.environ.get('SWIFTC','swiftc')
with tempfile.TemporaryDirectory() as tmp:
    dir=Path(tmp);source=dir/'Policy.swift';exe=dir/'policy-test'
    source.write_text('import Foundation\n'+policy,encoding='utf-8')
    subprocess.run([swift,'-swift-version','5','-warnings-as-errors','-parse-as-library',str(source),
                    str(root/'tests/macos_dashboard_policy_test.swift'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True,timeout=10)
