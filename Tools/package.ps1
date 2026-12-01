<#
.SYNOPSIS
  Packages UniverseExplorer for Win64 with the engine's BuildCookRun (M9), into Saved\Packaged
  (a local verification build; publishing a release needs the owner's approval).

.DESCRIPTION
  Builds, cooks, stages, paks and archives the game. The loose JSON data under Content/Data is
  staged by DefaultGame.ini (DirectoriesToAlwaysStageAsUFS, ADR-012). Afterwards, -Smoke runs the
  packaged game headless (-nullrhi) with the runtime scenario tests and reads their report, so the
  packaged build is verified like the development build.

.EXAMPLE
  powershell -NoProfile -ExecutionPolicy Bypass -File Tools\package.ps1
  powershell -NoProfile -ExecutionPolicy Bypass -File Tools\package.ps1 -Configuration Shipping
  powershell -NoProfile -ExecutionPolicy Bypass -File Tools\package.ps1 -SkipPackage -Smoke
#>
param(
    [ValidateSet('Development', 'Shipping')][string]$Configuration = 'Development',
    [string]$EngineDir = $(if ($env:RUE_ENGINE_DIR) { $env:RUE_ENGINE_DIR } else { 'C:\Program Files\Epic Games\UE_5.8' }),
    [switch]$SkipPackage,
    [switch]$Smoke,
    [string]$SmokeFilter = 'StartsWith:RUE.Runtime.SolarSystemScenario'
)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$uproject = Join-Path $projectRoot 'UniverseExplorer.uproject'
$runUat = Join-Path $EngineDir 'Engine\Build\BatchFiles\RunUAT.bat'
$archive = Join-Path $projectRoot "Saved\Packaged\$Configuration"
$log = Join-Path $projectRoot "Saved\Logs\RuePackage-$Configuration.log"
New-Item -ItemType Directory -Force (Split-Path $log), $archive | Out-Null

if (-not $SkipPackage) {
    if (-not (Test-Path $runUat)) { throw "RunUAT.bat not found at '$runUat'. Set -EngineDir or RUE_ENGINE_DIR." }
    Write-Host "Packaging Win64 $Configuration -> $archive (log: $log)"
    & $runUat BuildCookRun "-project=$uproject" -noP4 -platform=Win64 "-clientconfig=$Configuration" -build -cook -stage -pak -archive `
        "-archivedirectory=$archive" -unattended -utf8output -nocompileeditor "-ubtargs=-WaitMutex" *> $log
    $code = $LASTEXITCODE
    Select-String -Path $log -Pattern 'BUILD SUCCESSFUL|BUILD FAILED|AutomationTool exiting with ExitCode|Error:' | Select-Object -Last 8 | ForEach-Object { $_.Line }
    Write-Host "RunUAT exit code: $code"
    if ($code -ne 0) { exit $code }
}

$exe = Get-ChildItem -Path $archive -Recurse -Filter 'UniverseExplorer*.exe' | Where-Object { $_.Name -notmatch 'CrashReport' } | Select-Object -First 1
if (-not $exe) { throw "No packaged executable under $archive" }
$size = (Get-ChildItem -Path $archive -Recurse -File | Measure-Object -Property Length -Sum).Sum
Write-Host ("Packaged: {0} ({1:N0} MB in total)" -f $exe.FullName, ($size / 1MB))

if ($Smoke) {
    if ($Configuration -eq 'Shipping') { throw 'The smoke test needs a Development build (automation is compiled out of Shipping).' }
    $reportDir = Join-Path $projectRoot 'Saved\Automation\Reports\Packaged'
    $smokeLog = Join-Path $projectRoot 'Saved\Logs\RueTests-Packaged.log'
    if (Test-Path $reportDir) { Remove-Item -Recurse -Force $reportDir }
    New-Item -ItemType Directory -Force $reportDir | Out-Null
    Write-Host "Smoke test: $($exe.Name) -nullrhi, filter '$SmokeFilter'"
    $arguments = @('-nullrhi', '-unattended', '-nosplash', '-nopause', '-nosound', '-NoLogTimes',
        "-ExecCmds=`"Automation RunTests $SmokeFilter; Quit`"", "-ReportExportPath=`"$reportDir`"", "-abslog=`"$smokeLog`"")
    $process = Start-Process -FilePath $exe.FullName -ArgumentList $arguments -PassThru -Wait -WindowStyle Hidden
    Write-Host "Packaged game exit code: $($process.ExitCode)"
    $index = Join-Path $reportDir 'index.json'
    if (-not (Test-Path $index)) { Write-Host "No automation report (see $smokeLog)"; exit 2 }
    $report = [IO.File]::ReadAllText($index) | ConvertFrom-Json
    Write-Host ("Smoke tests: {0} succeeded, {1} failed, {2} not run" -f $report.succeeded, $report.failed, $report.notRun)
    foreach ($test in $report.tests) { Write-Host ("  [{0}] {1}" -f $(if ($test.state -eq 'Success') { 'PASS' } else { 'FAIL' }), $test.fullTestPath) }
    if ($report.failed -gt 0 -or $report.succeeded -eq 0) { exit 1 }
}
exit 0
