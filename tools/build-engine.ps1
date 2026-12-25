$ErrorActionPreference = 'Stop'
# Retain compatibility with both the Windows runner's VS 18 and existing VS 17 installations.
# An optional explicit override is restricted to the two audited Win32 generators.
function Get-LibertyLinkGenerator([string]$Version, [string]$Override) {
    if ($Override) {
        if ($Override -notin @('Visual Studio 17 2022','Visual Studio 18 2026')) {
            throw 'LIBERTYLINK_CMAKE_GENERATOR must select Visual Studio 17 2022 or Visual Studio 18 2026.'
        }
        return $Override
    }
    if ($Version -match '^18\.') { return 'Visual Studio 18 2026' }
    if ($Version -match '^17\.') { return 'Visual Studio 17 2022' }
    throw 'Visual Studio 2022 or 2026 with the x86/x64 C++ toolset is required; set LIBERTYLINK_CMAKE_GENERATOR explicitly if detection is unavailable.'
}
$vsVersion = ''
if (!$env:LIBERTYLINK_CMAKE_GENERATOR -and ${env:ProgramFiles(x86)}) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
    if (Test-Path -LiteralPath $vswhere) {
        $vsVersion = [string](& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationVersion | Select-Object -First 1)
        if ($LASTEXITCODE -ne 0) { throw 'Visual Studio toolchain detection failed.' }
    }
}
$generator = Get-LibertyLinkGenerator -Version ($vsVersion.Trim()) -Override $env:LIBERTYLINK_CMAKE_GENERATOR
Write-Host "Using CMake generator: $generator"
$root = Split-Path -Parent $PSScriptRoot
$vendor = Join-Path $root 'third-party/iv-coop'
if (Test-Path $vendor) { throw 'Existing engine checkout. Move it away before building; no files will be deleted.' }
New-Item -ItemType Directory -Force (Split-Path -Parent $vendor) | Out-Null
function Run([scriptblock]$command) { & $command; if ($LASTEXITCODE -ne 0) { throw "Command failed: $command" } }
$lock = Get-Content (Join-Path $root 'tools/upstream-lock.json') -Raw | ConvertFrom-Json
Run { git init $vendor }
Run { git -C $vendor remote add origin $lock.windows.repository }
Run { git -C $vendor fetch --depth 1 origin $lock.windows.commit }
Run { git -C $vendor checkout --detach FETCH_HEAD }
Run { python (Join-Path $root 'tools/patch_engine.py') $vendor }
Run { cmake -S $vendor -B (Join-Path $vendor 'build') -G $generator -A Win32 -DIVCOOP_DEPLOY=OFF }
Run { cmake --build (Join-Path $vendor 'build') --config RelWithDebInfo --target iv-coop }
$out=Join-Path $root 'dist/game-client'
New-Item -ItemType Directory -Force $out | Out-Null
Copy-Item (Join-Path $vendor 'build/RelWithDebInfo/iv-coop.asi') (Join-Path $out 'iv-coop.asi')
Copy-Item (Join-Path $vendor 'LICENSE') (Join-Path $out 'UPSTREAM-LICENSE.txt')
Copy-Item (Join-Path $root 'LICENSE') (Join-Path $out 'LIBERTYLINK-GPL-3.0.txt')
Copy-Item (Join-Path $vendor 'src/render/assets/OFL.txt') (Join-Path $out 'FONT-OFL.txt')
Get-ChildItem (Join-Path $vendor 'build/_deps') -Directory | Where-Object Name -Like '*-src' | ForEach-Object {
  $d=$_; Get-ChildItem $d.FullName -File | Where-Object Name -Match '^(license|copying)' | ForEach-Object { Copy-Item $_.FullName (Join-Path $out ($d.Name + '-' + $_.Name)) }
}
$h=(Get-FileHash (Join-Path $out 'iv-coop.asi') -Algorithm SHA256).Hash.ToLowerInvariant()
Set-Content -Encoding ascii (Join-Path $out 'SHA256SUMS.txt') "$h  iv-coop.asi"
Write-Host "Built: $out"
