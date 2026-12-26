# Uses actual native window/UI Automation, not browser mocks, DOM injection,
# screenshots or synthetic controls. Only the disposable hosted Windows runner.
param([Parameter(Mandatory)][string]$PortableDirectory)
$ErrorActionPreference = 'Stop'
if ($env:RUNNER_ENVIRONMENT -ne 'github-hosted' -or $env:GITHUB_ACTIONS -ne 'true') {
    throw 'This smoke test is restricted to ephemeral hosted CI, not a personal desktop.'
}
if (-not [Environment]::UserInteractive -or (Get-Process -Id $PID).SessionId -eq 0) {
    throw 'No interactive desktop session available; native window smoke unverified.'
}
$root = (Resolve-Path -LiteralPath $PortableDirectory).Path
$exe = Join-Path $root 'LibertyLink-Dashboard.exe'
if ((Get-Content -Raw (Join-Path $root 'QA-SOURCE.txt')).Trim() -ne '5210ae58bb4a28b375cdc1d7325b825700cdeb38') {
    throw 'Wrong exact packaged source'
}
foreach ($p in @($env:APPDATA,$env:LOCALAPPDATA)) {
    if (Test-Path (Join-Path $p 'com.libertylink.multiplayer')) {
        throw 'Preferences not clean; refusing to touch preexisting app data.'
    }
}
foreach ($name in @('LibertyLink-Dashboard','LibertyLink','LibertyLink-Server','GTAIV','PlayGTAIV')) {
    if (Get-Process -Name $name -ErrorAction SilentlyContinue) { throw 'Unexpected preexisting process' }
}
$env:WEBVIEW2_USER_DATA_FOLDER = Join-Path $root 'smoke-webview-profile'
if (Test-Path $env:WEBVIEW2_USER_DATA_FOLDER) { throw 'WebView2 profile not fresh' }
Add-Type -AssemblyName UIAutomationClient,UIAutomationTypes
$proc = $null
$success = $false
try {
    $proc = Start-Process -FilePath $exe -WorkingDirectory $root -PassThru
    $timer = [Diagnostics.Stopwatch]::StartNew()
    $buttonType = [Windows.Automation.ControlType]::Button
    $docType = [Windows.Automation.ControlType]::Document
    while ($timer.Elapsed.TotalSeconds -lt 65) {
        $proc.Refresh()
        if ($proc.HasExited) { throw "Dashboard exited early: $($proc.ExitCode)" }
        if ($proc.MainWindowHandle -eq [IntPtr]::Zero -or $proc.MainWindowTitle -ne 'LibertyLink') {
            Start-Sleep -Seconds 1
            continue
        }
        try {
            $window = [Windows.Automation.AutomationElement]::FromHandle($proc.MainWindowHandle)
            if ($window.Current.ProcessId -ne $proc.Id -or $window.Current.IsOffscreen) {
                Start-Sleep -Seconds 1
                continue
            }
            $doc = $window.FindFirst([Windows.Automation.TreeScope]::Descendants,
                [Windows.Automation.PropertyCondition]::new([Windows.Automation.AutomationElement]::ControlTypeProperty,$docType))
            if ($null -eq $doc) { Start-Sleep -Seconds 1; continue }
            $buttons = $doc.FindAll([Windows.Automation.TreeScope]::Descendants,
                [Windows.Automation.PropertyCondition]::new([Windows.Automation.AutomationElement]::ControlTypeProperty,$buttonType))
            $communityLocked = $false
            $lanLocked = $false
            $serverNavigation = $false
            foreach ($button in $buttons) {
                $v = $button.Current
                # Require actual non-offscreen accessible widget bounds; never print arbitrary accessible text.
                if ($v.IsOffscreen -or $v.BoundingRectangle.IsEmpty -or $v.BoundingRectangle.Width -le 0 -or $v.BoundingRectangle.Height -le 0) { continue }
                if ($v.Name -in @('KOMUNITA UZAMČENA','COMMUNITY LOCKED') -and -not $v.IsEnabled) { $communityLocked = $true }
                if ($v.Name -in @('HRÁT / PŘIPOJIT LAN','PLAY / JOIN LAN') -and -not $v.IsEnabled) { $lanLocked = $true }
                if ($v.Name -in @('Servery','Servers') -and $v.IsEnabled) { $serverNavigation = $true }
            }
            Write-Host "Native window and WebView document observed; communityLocked=$communityLocked missingGameLanGate=$lanLocked serverNav=$serverNavigation"
            if ($communityLocked -and $lanLocked -and $serverNavigation) { $success = $true; break }
        } catch [Windows.Automation.ElementNotAvailableException] {
            # WebView2 accessibility tree can be replaced during React startup.
        }
        Start-Sleep -Seconds 1
    }
    if (-not $success) { throw 'Actual native WebView2 launcher accessibility controls not verified' }
    if (Get-Process -Name GTAIV,PlayGTAIV,LibertyLink-Server -ErrorAction SilentlyContinue) { throw 'Unexpected game/relay process' }
} finally {
    if ($null -ne $proc) {
        $proc.Refresh()
        if (-not $proc.HasExited) {
            & taskkill.exe /PID $proc.Id /T /F | Out-Null
            if ($LASTEXITCODE -ne 0 -and -not $proc.HasExited) { throw 'Could not reap disposable dashboard tree' }
        }
        if (-not $proc.WaitForExit(10000)) { throw 'Dashboard did not terminate' }
    }
}
if (-not $success) { throw 'Native launcher smoke failed' }
Write-Host 'NATIVE_DASHBOARD_UIA_PASS: actual PID-owned LibertyLink HWND, WebView2 document, three visible controls, Community and missing-game LAN disabled, dashboard reaped. No gameplay or screenshot verification.'
