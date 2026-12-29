# Uses actual native window/UI Automation, not browser mocks, DOM injection,
# screenshots or synthetic controls. Only the disposable hosted Windows runner.
param([Parameter(Mandatory)][string]$PortableDirectory,
      [Parameter(Mandatory)][ValidatePattern('^[0-9a-f]{40}$')][string]$SourceSHA,
      [switch]$RequireInitiallyVisibleLan)
$ErrorActionPreference = 'Stop'
# Pure gate: accepts only fixed accessibility observations from the current real
# PID-owned WebView document. The actual controls are never invoked.
function Get-LibertyLinkInitialSurfaceEvidence {
    param([object[]]$Controls)
    $buttons = @($Controls | Where-Object Kind -eq 'Button')
    $status = @($Controls | Where-Object Kind -eq 'Status')
    $beta = @($buttons | Where-Object Name -eq 'COMMUNITY BETA')
    $details = @($buttons | Where-Object { $_.Name -in @('Account & details','Účet a detaily') })
    $serverNav = @($buttons | Where-Object { $_.Name -in @('Servery','Servers') -and $_.Visible -and $_.Enabled })
    $lan = @($buttons | Where-Object { $_.Name -in @('HRÁT / PŘIPOJIT LAN','PLAY / JOIN LAN') })
    $join = @($buttons | Where-Object { $_.Name -in @('JOIN COMMUNITY BETA','PŘIPOJIT COMMUNITY BETA') })
    $gameplay = @($buttons | Where-Object { $_.Name -in @('Gameplay not available yet','Hraní zatím nedostupné') -and $_.Enabled })
    $bridgeUnavailable = @($buttons | Where-Object { $_.Name -in @('SPUŠTĚNÍ UZAMČENO','LAUNCH LOCKED','KOMUNITA UZAMČENA','COMMUNITY LOCKED') }).Count -gt 0
    $nonjoinable = @($status | Where-Object { $_.Visible -and $_.Name -in @('NOT JOINABLE','NEPŘIPOJITELNÝ','JOIN UNKNOWN','PŘIPOJENÍ NEZNÁMÉ') }).Count -gt 0
    $positiveJoinStatus = @($status | Where-Object { $_.Name -in @('JOINABLE','PŘIPOJITELNÝ') }).Count -gt 0
    $blockedGameplay = @($status | Where-Object { $_.Visible -and $_.Name -in @('Community gameplay is not available in this client.','Komunitní hraní zatím není v tomto klientu dostupné.') }).Count -gt 0
    $missingGameStatus = @($status | Where-Object { $_.Visible -and $_.Name -in @('Nejprve vyber složku GTA IV.','Choose your GTA IV folder first.') }).Count -gt 0
    $communityNav = $beta.Count -eq 1 -and $beta[0].Visible -and $beta[0].Enabled
    $detailsNav = $details.Count -eq 1 -and $details[0].Visible -and $details[0].Enabled
    $lanLocked = $lan.Count -eq 1 -and $lan[0].Visible -and -not $lan[0].Enabled
    $lanAnyEnabled = @($lan | Where-Object Enabled).Count -gt 0
    $safeCommunity = $communityNav -and $detailsNav -and $serverNav.Count -gt 0 -and $nonjoinable -and $blockedGameplay -and -not $positiveJoinStatus -and $join.Count -eq 0 -and $gameplay.Count -eq 0 -and -not $bridgeUnavailable
    return [pscustomobject]@{
        CommunityNav=$communityNav; DetailsNav=$detailsNav; ServerNav=($serverNav.Count -gt 0); Nonjoinable=$nonjoinable; BlockedGameplay=$blockedGameplay; PositiveJoinStatus=$positiveJoinStatus;
        JoinPresent=($join.Count -gt 0); GameplayEnabled=($gameplay.Count -gt 0); BridgeUnavailable=$bridgeUnavailable; MissingGameStatus=$missingGameStatus;
        LanCount=$lan.Count; LanLocked=$lanLocked; LanAnyEnabled=$lanAnyEnabled; SafeCommunity=$safeCommunity; Success=($safeCommunity -and $missingGameStatus -and $lanLocked -and -not $lanAnyEnabled)
    }
}
if ($env:RUNNER_ENVIRONMENT -ne 'github-hosted' -or $env:GITHUB_ACTIONS -ne 'true') {
    throw 'This smoke test is restricted to ephemeral hosted CI, not a personal desktop.'
}
if ($env:LL_COMMUNITY_ORIGIN -cne 'disabled') { throw 'Refusing any real Community directory in native window smoke' }
if (-not [Environment]::UserInteractive -or (Get-Process -Id $PID).SessionId -eq 0) {
    throw 'No interactive desktop session available; native window smoke unverified.'
}
$root = (Resolve-Path -LiteralPath $PortableDirectory).Path
$exe = Join-Path $root 'LibertyLink-Dashboard.exe'
if ((Get-Content -Raw (Join-Path $root 'QA-SOURCE.txt')).Trim() -ne $SourceSHA) {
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
$diagnosed = $false
$lastState = ''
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
            $controls = @()
            $lanActual = $null
            foreach ($button in $buttons) {
                $v = $button.Current
                $name = ($v.Name -replace '\s+',' ').Trim()
                $visible = -not ($v.IsOffscreen -or $v.BoundingRectangle.IsEmpty -or $v.BoundingRectangle.Width -le 0 -or $v.BoundingRectangle.Height -le 0)
                # Record only fixed allowlisted names; no arbitrary UI or account text.
                if ($name -in @('COMMUNITY BETA','Account & details','Účet a detaily','Servery','Servers','KOMUNITA UZAMČENA','COMMUNITY LOCKED','SPUŠTĚNÍ UZAMČENO','LAUNCH LOCKED',
                        'HRÁT / PŘIPOJIT LAN','PLAY / JOIN LAN','JOIN COMMUNITY BETA','PŘIPOJIT COMMUNITY BETA','Gameplay not available yet','Hraní zatím nedostupné')) {
                    $controls += [pscustomobject]@{Kind='Button';Name=$name;Enabled=$v.IsEnabled;Visible=$visible}
                }
                if ($name -in @('HRÁT / PŘIPOJIT LAN','PLAY / JOIN LAN')) { $lanActual = $button }
            }
            # Directory is unavailable deliberately in hosted CI. Require both the
            # fixed nonjoinable status and explicit unavailable-gameplay message,
            # as well as the visible enabled navigation/detail pair. No join or
            # gameplay button can be enabled, including offscreen controls.
            foreach ($label in @('NOT JOINABLE','NEPŘIPOJITELNÝ','JOIN UNKNOWN','PŘIPOJENÍ NEZNÁMÉ','JOINABLE','PŘIPOJITELNÝ',
                    'Community gameplay is not available in this client.','Komunitní hraní zatím není v tomto klientu dostupné.',
                    'Nejprve vyber složku GTA IV.','Choose your GTA IV folder first.')) {
                $elements = $doc.FindAll([Windows.Automation.TreeScope]::Descendants,
                    [Windows.Automation.PropertyCondition]::new([Windows.Automation.AutomationElement]::NameProperty,$label))
                foreach ($element in $elements) {
                    $v = $element.Current
                    $visible = -not ($v.IsOffscreen -or $v.BoundingRectangle.IsEmpty -or $v.BoundingRectangle.Width -le 0 -or $v.BoundingRectangle.Height -le 0)
                    $controls += [pscustomobject]@{Kind='Status';Name=$label;Enabled=$v.IsEnabled;Visible=$visible}
                }
            }
            $evidence = Get-LibertyLinkInitialSurfaceEvidence -Controls $controls
            # A disabled accessible LAN control can be below the viewport. Only
            # retain the old optional scrolling path; never invoke any control.
            if (-not $RequireInitiallyVisibleLan -and $evidence.SafeCommunity -and $evidence.LanCount -eq 1 -and -not $evidence.LanAnyEnabled -and -not $evidence.LanLocked -and $null -ne $lanActual -and $lanActual.Current.IsOffscreen) {
                $pattern = $null
                if ($lanActual.TryGetCurrentPattern([Windows.Automation.ScrollItemPattern]::Pattern,[ref]$pattern)) {
                    $pattern.ScrollIntoView()
                    Write-Host 'Native UIA scrolled disabled missing-game LAN control into view'
                }
            }
            $state = "Native PID-owned WebView document observed; communityNav=$($evidence.CommunityNav) detailsNav=$($evidence.DetailsNav) serverNav=$($evidence.ServerNav) nonjoinable=$($evidence.Nonjoinable) blockedGameplay=$($evidence.BlockedGameplay) positiveJoin=$($evidence.PositiveJoinStatus) joinPresent=$($evidence.JoinPresent) gameplayEnabled=$($evidence.GameplayEnabled) missingGameStatus=$($evidence.MissingGameStatus) lanCount=$($evidence.LanCount) missingGameLanGate=$($evidence.LanLocked) lanEnabled=$($evidence.LanAnyEnabled) bridgeUnavailable=$($evidence.BridgeUnavailable)"
            if ($state -ne $lastState) {
                Write-Host $state
                $lastState = $state
                Write-Host "Window dimensions $($window.Current.BoundingRectangle.Width)x$($window.Current.BoundingRectangle.Height)"
            }
            if (-not $diagnosed -and $timer.Elapsed.TotalSeconds -gt 15) {
                $diagnosed = $true
                # Only report fixed allowlisted status labels, not arbitrary UI text.
                foreach ($label in @('Nejprve vyber složku GTA IV.','Choose your GTA IV folder first.','Je vyžadován integrovaný Windows balíček.','Integrated Windows package required.')) {
                    $element = $doc.FindFirst([Windows.Automation.TreeScope]::Descendants,
                        [Windows.Automation.PropertyCondition]::new([Windows.Automation.AutomationElement]::NameProperty,$label))
                    if ($null -ne $element) {
                        Write-Host "Known status observed: $label; offscreen=$($element.Current.IsOffscreen)"
                    }
                }
            }
            # All evidence must come from this same current document snapshot.
            if ($evidence.Success) { $success = $true; break }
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
Write-Host ('Verified source: ' + $SourceSHA + '; initially visible LAN required: ' + $RequireInitiallyVisibleLan.IsPresent)
Write-Host 'NATIVE_DASHBOARD_UIA_PASS: actual PID-owned LibertyLink HWND, current WebView2 document, Community beta navigation/details and server navigation visible, directory nonjoinable and gameplay unavailable, no Community join/enabled gameplay control, missing-game LAN disabled, dashboard reaped. No UI activation, gameplay or screenshot verification.'
