#!/usr/bin/env python3
"""Static source contract; actual install/uninstall and bridge probe run only in hosted Windows."""
from pathlib import Path
root=Path(__file__).resolve().parents[1]
script=(root/'tools/windows-qa-installer.ps1').read_text(encoding='utf-8')
setup=(root/'desktop/windows/setup.iss').read_text(encoding='utf-8')
assert "$env:RUNNER_ENVIRONMENT -ne 'github-hosted'" in script
assert "$env:GITHUB_ACTIONS -ne 'true'" in script
assert '(git rev-parse HEAD) -ne $SourceSHA' in script
assert 'QA-SOURCE.txt' in script and 'Launcher/payload version mismatch' in script
assert 'Native launcher version mismatch' in script
assert '8a5a6711c3766a6e5fb74f280ba0e3551e719ce94538d901fdbd1f8f9920b3f0' in script
assert "('/DIR=\"{0}\"' -f $installed)" in script and "'/VERYSILENT'" in script
assert 'Installed bytes differed' in script and "'--tauri-lan-probe'" in script
assert 'Uninstall left the installed launcher' in script
assert 'Remove-Item -LiteralPath $stage' in script
assert 'AppVersion={#LibertyLinkAppVersion}' in setup
assert '#ifdef IntegratedDashboard' in setup and 'LibertyLink-Dashboard.exe' in setup
assert 'skipifsilent' in setup
assert 'PrivilegesRequired=lowest' in setup
print('Windows installer source contract passed; native installer smoke test remains separate.')
