<#
.SYNOPSIS
  Runs UniverseExplorer automation tests headless (-nullrhi) and summarizes the exported report.

.DESCRIPTION
  Default: unit tests in an editor session (filter "StartsWith:RUE").
  -Runtime: the runtime scenario in a game session (-game; filter "StartsWith:RUE.Runtime"), which loads the
  default map, game mode, catalog and subsystems and drives them over real frames.

  The script reads the automation report (index.json) instead of trusting the process exit code.
  Exit code 0 means at least one test ran and none failed.

.EXAMPLE
  powershell -NoProfile -ExecutionPolicy Bypass -File Tools\test.ps1
  powershell -NoProfile -ExecutionPolicy Bypass -File Tools\test.ps1 -Runtime
#>
param(
    [string]$Filter = '',
    [switch]$Runtime,
    # With -Runtime: render with the real RHI (no -nullrhi) in a 1280x720 window and save
    # Saved\Screenshots\RueRuntimeOverlay.png showing the developer HUD. Needs a working GPU.
    [switch]$Rendered,
    # Rendered visual-review gallery: screenshots of fixed camera framings into Saved\Screenshots\Gallery.
    [switch]$Gallery,
    # Extra engine arguments appended to the command line (e.g. -RueProfileGpu with -Gallery).
    [string]$ExtraArgs = '',
    [string]$EngineDir = $(if ($env:RUE_ENGINE_DIR) { $env:RUE_ENGINE_DIR } else { 'C:\Program Files\Epic Games\UE_5.8' }),
    [int]$TimeoutSeconds = 1800
)

$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$uproject = Join-Path $projectRoot 'UniverseExplorer.uproject'
$editorCmd = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
if (-not (Test-Path $editorCmd)) { throw "UnrealEditor-Cmd.exe not found at '$editorCmd'. Set -EngineDir or RUE_ENGINE_DIR." }

if ($Gallery) { $Runtime = $true; $Rendered = $true; if (-not $Filter) { $Filter = 'RUE.Runtime.Gallery' } }
if ($Rendered -and -not $Runtime) { throw "-Rendered requires -Runtime." }

$mode = if ($Gallery) { 'Gallery' } elseif ($Runtime) { 'Runtime' } else { 'Editor' }
# "StartsWith:" anchors the match; a bare "RUE" would also select engine tests whose names contain "true".
if (-not $Filter) { $Filter = if ($Runtime) { 'StartsWith:RUE.Runtime' } else { 'StartsWith:RUE' } }

$reportDir = Join-Path $projectRoot "Saved\Automation\Reports\$mode"
$logFile = Join-Path $projectRoot "Saved\Logs\RueTests-$mode.log"
if (Test-Path $reportDir) { Remove-Item -Recurse -Force $reportDir }
New-Item -ItemType Directory -Force $reportDir, (Split-Path $logFile) | Out-Null
$galleryDir = Join-Path $projectRoot 'Saved\Screenshots\Gallery'
if ($Gallery) { New-Item -ItemType Directory -Force $galleryDir | Out-Null }
$screenshot = Join-Path $projectRoot 'Saved\Screenshots\RueRuntimeOverlay.png'
if ($Rendered -and (Test-Path $screenshot)) { Remove-Item -Force $screenshot }
# Game sessions read and write a session settings file of their own from the first frame, never the user's
# Saved\rue_user_settings.json (audit F20). A relative -RueUserSettings value is taken from the project's Saved
# folder. Each scenario then switches to its own scratch file (Rue::Tests::BeginRuntimeScenario).
$sessionSettings = Join-Path $projectRoot 'Saved\rue_user_settings_session.json'
if ($Runtime -and (Test-Path -LiteralPath $sessionSettings)) { Remove-Item -LiteralPath $sessionSettings -Force }

$arguments = @(
    "`"$uproject`""
    $(if ($Runtime) { '-game' })
    $(if ($Runtime) { '-RueUserSettings=rue_user_settings_session.json' })
    "-ExecCmds=`"Automation RunTests $Filter`""
    '-TestExit="Automation Test Queue Empty"'
    "-ReportExportPath=`"$reportDir`""
    "-abslog=`"$logFile`""
    '-unattended', '-nosplash', '-nopause', '-nosound', '-NoLogTimes'
    $(if ($Rendered) { '-windowed', '-ResX=1280', '-ResY=720', "-RueScreenshot=`"$screenshot`"" } else { '-nullrhi' })
    $(if ($Gallery) { "-RueGalleryDir=`"$galleryDir`"" })
    $ExtraArgs
    # Automation normally waits for >= 10 FPS before starting tests. The audited dev GPU renders
    # about 6 FPS, so rendered (evidence-only) runs lower the gate for this process only.
    $(if ($Rendered) { '-ini:Engine:[/Script/Engine.AutomationTestSettings]:DefaultInteractiveFramerate=1' })
) | Where-Object { $_ }
if ($Rendered) { Write-Host "Note: rendered run lowers the automation frame-rate gate to 1 FPS; this is visual evidence, not a performance test." }

Write-Host "Running $mode automation tests (filter '$Filter')"
Write-Host "  Log   : $logFile"
Write-Host "  Report: $reportDir"
$process = Start-Process -FilePath $editorCmd -ArgumentList ($arguments -join ' ') -PassThru -NoNewWindow
$null = $process.Handle # cache the handle so ExitCode is available after WaitForExit
if (-not $process.WaitForExit($TimeoutSeconds * 1000)) {
    $process.Kill()
    throw "Timed out after $TimeoutSeconds s; see $logFile"
}
Write-Host "UnrealEditor-Cmd exit code: $($process.ExitCode)"

$index = Join-Path $reportDir 'index.json'
if (-not (Test-Path $index)) {
    Write-Host "No report produced. Last log lines:"
    if (Test-Path $logFile) { Get-Content $logFile -Tail 40 }
    exit 2
}

$report = Get-Content -Raw -Encoding UTF8 $index | ConvertFrom-Json
$ran = [int]$report.succeeded + [int]$report.succeededWithWarnings + [int]$report.failed
Write-Host ("Tests: {0} succeeded, {1} succeeded with warnings, {2} failed, {3} not run" -f `
    $report.succeeded, $report.succeededWithWarnings, $report.failed, $report.notRun)

foreach ($test in $report.tests) {
    $state = "$($test.state)"
    $status = if ($state -eq 'Success') { 'PASS' } elseif ($state -eq 'Fail') { 'FAIL' } else { $state.ToUpper() }
    Write-Host ("  [{0}] {1}" -f $status, $test.fullTestPath)
    if ($state -ne 'Success') {
        foreach ($entry in $test.entries) {
            if ($entry.event.type -in 'Error', 'Warning') {
                Write-Host ("      {0}: {1}" -f $entry.event.type, $entry.event.message)
            }
        }
    }
}

if ($Rendered) {
    if ($Gallery) {
        # The gallery run does not include the scenario test that writes the overlay screenshot.
        Write-Host "Gallery: $galleryDir"
        $fpsCsv = Join-Path $galleryDir 'gallery_fps.csv'
        if (Test-Path $fpsCsv) { Get-Content $fpsCsv | ForEach-Object { Write-Host "  $_" } }
    } elseif (Test-Path $screenshot) { Write-Host "Screenshot: $screenshot" } else { Write-Host "Screenshot was not produced: $screenshot" }
}

if ($ran -eq 0) { Write-Host "No tests ran."; exit 3 }
if ([int]$report.failed -gt 0) { exit 1 }
exit 0
