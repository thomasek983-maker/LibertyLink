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
$checksums = Join-Path $root 'payload\SHA256SUMS.txt'
$loaderChecksum = Join-Path $root 'payload\LOADER-SHA256.txt'
$asi = Join-Path $root 'payload\iv-coop.asi'
$loader = Join-Path $root 'payload\dinput8.dll'
$destination = Join-Path $root 'LibertyLink-Dashboard.exe'
$marker = Join-Path $root 'LibertyLink-LAN-Bridge.txt'
foreach ($file in @($native,$relay,$manifest,$checksums,$loaderChecksum,$asi,$loader,$dashboard)) {
    if (!(Test-Path -LiteralPath $file -PathType Leaf)) { throw "Required package file missing: $file" }
}
if ($dashboard -eq $native -or $dashboard -eq $destination) { throw 'Expected separately built Tauri executable' }
if ((Get-Content -LiteralPath $manifest) -notcontains 'Protocol=LLN3') { throw 'Unexpected LAN payload' }
function VerifiedHash([string]$path) { (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() }
function RequirePayloadHash([string]$path,[string]$sum) {
    $expected = ((Get-Content -LiteralPath $sum -Raw).Trim() -split '\s+')[0].ToLowerInvariant()
    if ($expected -notmatch '^[0-9a-f]{64}$' -or (VerifiedHash $path) -ne $expected) { throw 'Payload checksum verification failed' }
}
RequirePayloadHash $asi $checksums
RequirePayloadHash $loader $loaderChecksum
$nativeHash = VerifiedHash $native
$relayHash = VerifiedHash $relay
$dashboardHash = VerifiedHash $dashboard
$versionHash = VerifiedHash $manifest
$checksumsHash = VerifiedHash $checksums
$loaderChecksumHash = VerifiedHash $loaderChecksum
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
    if ($proc.ExitCode -ne 0 -or $probe.Trim() -ne 'LibertyLink-LAN-Bridge/2') {
        throw 'Native launcher has not implemented the expected LAN bridge'
    }
} finally { $proc.Dispose() }
if ((VerifiedHash $native) -ne $nativeHash -or (VerifiedHash $relay) -ne $relayHash -or
    (VerifiedHash $dashboard) -ne $dashboardHash -or (VerifiedHash $manifest) -ne $versionHash -or
    (VerifiedHash $checksums) -ne $checksumsHash -or (VerifiedHash $loaderChecksum) -ne $loaderChecksumHash) {
    throw 'Package inputs changed during bridge verification'
}
RequirePayloadHash $asi $checksums
RequirePayloadHash $loader $loaderChecksum
Copy-Item -LiteralPath $dashboard -Destination $destination
if ((VerifiedHash $destination) -ne $dashboardHash) { throw 'Dashboard copy verification failed' }
# Only publish the final marker after all adjacent files verify. The runtime
# requires this exact version and six hashes before any managed bridge action.
$markerTemp = Join-Path $root ('.pending-bridge-' + [Guid]::NewGuid().ToString('N'))
$markerLines = @('LibertyLink-LAN-Bridge/2', "native=$nativeHash", "relay=$relayHash", "dashboard=$dashboardHash",
                 "payload-version=$versionHash", "payload-checksums=$checksumsHash", "loader-checksum=$loaderChecksumHash")
$markerLines | Set-Content -LiteralPath $markerTemp -Encoding ascii
Move-Item -LiteralPath $markerTemp -Destination $marker
Write-Host 'Integrated Windows package prepared: LibertyLink-Dashboard.exe is the primary entry point.'
