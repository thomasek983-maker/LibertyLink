# SPDX-License-Identifier: GPL-3.0-only
# Run only after native portable packaging AND the Tauri Windows build have
# succeeded from the same commit. Does not publish or install anything.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$PortableDirectory,
    [Parameter(Mandatory=$true)][string]$DashboardExecutable
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $PortableDirectory).Path
$dashboard = (Resolve-Path -LiteralPath $DashboardExecutable).Path
$native = Join-Path $root 'LibertyLink.exe'
$relay = Join-Path $root 'LibertyLink-Server.exe'
$manifest = Join-Path $root 'payload\LibertyLink-Version.txt'
$destination = Join-Path $root 'LibertyLink-Dashboard.exe'
$marker = Join-Path $root 'LibertyLink-LAN-Bridge.txt'
foreach ($file in @($native,$relay,$manifest,(Join-Path $root 'payload\iv-coop.asi'),
                    (Join-Path $root 'payload\SHA256SUMS.txt'),$dashboard)) {
    if (!(Test-Path -LiteralPath $file -PathType Leaf)) { throw "Required package file missing: $file" }
}
if ($dashboard -eq $native -or $dashboard -eq $destination) { throw 'Expected separately built Tauri executable' }
if ((Get-Content -LiteralPath $manifest) -notcontains 'Protocol=LLN3') { throw 'Unexpected LAN payload' }
if ((Test-Path -LiteralPath $destination) -or (Test-Path -LiteralPath $marker)) { throw 'Use a fresh portable staging directory' }
# Capture WinExe standard output explicitly; never rely on shell GUI
# process wait behavior.
$psi = New-Object System.Diagnostics.ProcessStartInfo
$psi.FileName = $native
$psi.Arguments = '--tauri-lan-probe'
$psi.UseShellExecute = $false
$psi.RedirectStandardOutput = $true
$psi.CreateNoWindow = $true
$proc = [System.Diagnostics.Process]::Start($psi)
try {
    if (!$proc.WaitForExit(10000)) { $proc.Kill(); throw 'Native bridge probe timed out' }
    $probe = $proc.StandardOutput.ReadToEnd()
    if ($proc.ExitCode -ne 0 -or $probe.Trim() -ne 'LibertyLink-LAN-Bridge/1') {
        throw 'Native launcher has not implemented the expected LAN bridge'
    }
} finally { $proc.Dispose() }
$nativeHash = (Get-FileHash -LiteralPath $native -Algorithm SHA256).Hash.ToLowerInvariant()
$dashboardHash = (Get-FileHash -LiteralPath $dashboard -Algorithm SHA256).Hash.ToLowerInvariant()
Copy-Item -LiteralPath $dashboard -Destination $destination
if ((Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash.ToLowerInvariant() -ne $dashboardHash) {
    throw 'Dashboard copy verification failed'
}
@('LibertyLink-LAN-Bridge/1',$nativeHash) | Set-Content -LiteralPath $marker -Encoding ascii
Write-Host 'Integrated Windows package prepared: LibertyLink-Dashboard.exe is the primary entry point.'
