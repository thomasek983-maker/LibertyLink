# SPDX-License-Identifier: GPL-3.0-only
# Build and smoke-test the exact integrated launcher installer ONLY on an
# ephemeral Windows CI runner. Never install on a user's real PC or touch GTA.
[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$SourceSHA)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
if ($env:GITHUB_ACTIONS -ne 'true' -or $env:RUNNER_ENVIRONMENT -ne 'github-hosted' -or $env:RUNNER_OS -ne 'Windows') {
    throw 'Installer smoke test is restricted to ephemeral GitHub-hosted Windows runners.'
}
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
Push-Location $root
try {
    if ($SourceSHA -notmatch '^[a-f0-9]{40}$' -or (git rev-parse HEAD) -ne $SourceSHA) { throw 'Unexpected source commit.' }
    $portable = Join-Path $root 'dist-windows\portable'
    $sourceMarker = Join-Path $portable 'QA-SOURCE.txt'
    if (!(Test-Path -LiteralPath $sourceMarker -PathType Leaf) -or (Get-Content -Raw -LiteralPath $sourceMarker).Trim() -ne $SourceSHA) {
        throw 'Portable package source marker does not match this installer checkout.'
    }
    $manifestPath = Join-Path $portable 'payload\LibertyLink-Version.txt'
    $expectedVersion = @(Get-Content -LiteralPath (Join-Path $root 'VERSION') | Where-Object { $_ -match '^LibertyLink=[0-9]+\.[0-9]+\.[0-9]+$' })
    if ($expectedVersion.Count -ne 1 -or (Get-Content -LiteralPath $manifestPath) -notcontains $expectedVersion[0] -or
        (Get-Content -LiteralPath $manifestPath) -notcontains 'Protocol=LLN3') { throw 'Launcher/payload version mismatch.' }
    $version = $expectedVersion[0].Substring('LibertyLink='.Length)
    $nativeVersion = [System.Diagnostics.FileVersionInfo]::GetVersionInfo((Join-Path $portable 'LibertyLink.exe')).FileVersion
    if ($nativeVersion -notmatch ('^' + [regex]::Escape($version) + '(\.0)?$')) { throw 'Native launcher version mismatch.' }
    $required = @('LibertyLink.exe','LibertyLink-Dashboard.exe','LibertyLink-Server.exe','LibertyLink-LAN-Bridge.txt','QA-SOURCE.txt',
        'payload\iv-coop.asi','payload\dinput8.dll','payload\SHA256SUMS.txt','payload\LOADER-SHA256.txt','payload\LibertyLink-Version.txt')
    $expected = @{}
    foreach ($rel in $required) {
        $f = Join-Path $portable $rel
        if (!(Test-Path -LiteralPath $f -PathType Leaf)) { throw "Missing package component: $rel" }
        $expected[$rel] = (Get-FileHash -LiteralPath $f -Algorithm SHA256).Hash
    }
    $tempRoot = (Resolve-Path -LiteralPath $env:RUNNER_TEMP).Path
    $stage = Join-Path $tempRoot ('ll-installer-qa-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $stage | Out-Null
    $tool = Join-Path $stage 'innosetup.exe'
    $toolDir = Join-Path $stage 'compiler'
    $installed = Join-Path $stage 'installed'
    $uninstall = Join-Path $installed 'unins000.exe'
    try {
        $url = 'https://github.com/jrsoftware/issrc/releases/download/is-7_1_1/innosetup-7.1.1-x64.exe'
        curl.exe --fail --location --show-error --retry 2 --max-time 180 --output $tool $url
        if ($LASTEXITCODE -ne 0 -or (Get-FileHash -LiteralPath $tool -Algorithm SHA256).Hash.ToLowerInvariant() -ne '8a5a6711c3766a6e5fb74f280ba0e3551e719ce94538d901fdbd1f8f9920b3f0') {
            throw 'Inno Setup download/hash verification failed.'
        }
        New-Item -ItemType Directory -Path $toolDir | Out-Null
        $p = Start-Process -FilePath $tool -ArgumentList @('/CURRENTUSER','/PORTABLE=1','/NOICONS','/TASKS=""',('/DIR="{0}"' -f $toolDir),'/SILENT','/SP-') -Wait -PassThru
        if ($p.ExitCode -ne 0) { throw 'Portable compiler extraction failed.' }
        $iscc = Join-Path $toolDir 'ISCC.exe'
        if (!(Test-Path -LiteralPath $iscc -PathType Leaf)) { throw 'Inno Setup compiler missing.' }
        & $iscc ("/DLibertyLinkAppVersion=$version") 'desktop/windows/setup.iss'
        if ($LASTEXITCODE -ne 0) { throw 'Installer compilation failed.' }
        $setup = Join-Path $root 'dist-windows\LibertyLink-Setup.exe'
        if (!(Test-Path -LiteralPath $setup -PathType Leaf)) { throw 'Installer output missing.' }
        # /VERYSILENT suppresses [Run] entries with skipifsilent. No GTA starts.
        $p = Start-Process -FilePath $setup -ArgumentList @('/CURRENTUSER',('/DIR="{0}"' -f $installed),'/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART','/NOICONS','/SP-') -Wait -PassThru
        if ($p.ExitCode -ne 0) { throw 'Installer smoke install failed.' }
        foreach ($rel in $required) {
            $f=Join-Path $installed $rel
            if (!(Test-Path -LiteralPath $f -PathType Leaf) -or (Get-FileHash -LiteralPath $f -Algorithm SHA256).Hash -ne $expected[$rel]) { throw "Installed bytes differed: $rel" }
        }
        $psi=New-Object System.Diagnostics.ProcessStartInfo
        $psi.FileName=Join-Path $installed 'LibertyLink.exe'
        $psi.Arguments='--tauri-lan-probe'
        $psi.UseShellExecute=$false; $psi.RedirectStandardOutput=$true; $psi.CreateNoWindow=$true
        $probe=[System.Diagnostics.Process]::Start($psi)
        try {
            if (!$probe.WaitForExit(10000)) { $probe.Kill(); throw 'Installed LAN bridge probe timed out.' }
            if ($probe.ExitCode -ne 0 -or $probe.StandardOutput.ReadToEnd().Trim() -ne 'LibertyLink-LAN-Bridge/2') { throw 'Installed bridge probe failed.' }
        } finally { $probe.Dispose() }
        Write-Host 'Installer content and installed native bridge verified (no game launch).'
    } finally {
        if (Test-Path -LiteralPath $uninstall -PathType Leaf) {
            $p=Start-Process -FilePath $uninstall -ArgumentList @('/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART') -Wait -PassThru
            if ($p.ExitCode -ne 0) { throw 'Installer smoke uninstall failed.' }
            if (Test-Path -LiteralPath (Join-Path $installed 'LibertyLink.exe')) { throw 'Uninstall left the installed launcher.' }
        } elseif (Test-Path -LiteralPath $installed) { throw 'Incomplete installation has no uninstaller.' }
        # Only the uniquely created ephemeral directory is removed; no other
        # user/application directory is accessed or deleted.
        if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
    }
    Get-FileHash -LiteralPath $setup -Algorithm SHA256
} finally { Pop-Location }
