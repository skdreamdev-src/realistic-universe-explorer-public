<#
.SYNOPSIS
  Packages UniverseExplorer for Win64 with the engine's BuildCookRun (M9), into Saved\Packaged
  (a local verification build; publishing a release needs the owner's approval).

.DESCRIPTION
  Builds, cooks, stages, paks and archives the game. The loose JSON data under Content/Data is
  staged by DefaultGame.ini (DirectoriesToAlwaysStageAsUFS, ADR-012). Afterwards, -Smoke runs the
  packaged game headless (-nullrhi) with the runtime scenario tests and reads their report, so the
  packaged build is verified like the development build.

  -LaunchCheck (any configuration, M10) starts the packaged game rendered in a 1280x720 window,
  checks that it is still running after -LaunchSeconds, saves a screenshot of its window to
  Saved\Packaged\<configuration>-launch.png, closes it and looks for crash reports. Shipping builds
  have no automation, so this is their check. -Zip writes Saved\Packaged\UniverseExplorer-<version>-Win64-<configuration>.zip.

.EXAMPLE
  powershell -NoProfile -ExecutionPolicy Bypass -File Tools\package.ps1
  powershell -NoProfile -ExecutionPolicy Bypass -File Tools\package.ps1 -Configuration Shipping
  powershell -NoProfile -ExecutionPolicy Bypass -File Tools\package.ps1 -SkipPackage -Smoke
  powershell -NoProfile -ExecutionPolicy Bypass -File Tools\package.ps1 -Configuration Shipping -LaunchCheck -Zip -Version 1.0.0
#>
param(
    [ValidateSet('Development', 'Shipping')][string]$Configuration = 'Development',
    [string]$EngineDir = $(if ($env:RUE_ENGINE_DIR) { $env:RUE_ENGINE_DIR } else { 'C:\Program Files\Epic Games\UE_5.8' }),
    [switch]$SkipPackage,
    [switch]$Smoke,
    [string]$SmokeFilter = 'StartsWith:RUE.Runtime',
    [switch]$LaunchCheck,
    [int]$LaunchSeconds = 40,
    [switch]$Zip,
    [string]$Version = '1.0.0'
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
    & $runUat -WaitForUATMutex BuildCookRun "-project=$uproject" -noP4 -platform=Win64 "-clientconfig=$Configuration" -build -cook -stage -pak -archive `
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

if ($LaunchCheck) {
    $gameRoot = Split-Path -Parent $exe.FullName
    $crashDir = Join-Path $gameRoot 'UniverseExplorer\Saved\Crashes'
    $crashesBefore = @(if (Test-Path $crashDir) { Get-ChildItem $crashDir -Directory })
    # The root UniverseExplorer.exe is a small bootstrap that starts the real binary: watch the game itself.
    $gameExe = Get-ChildItem -Path (Join-Path $gameRoot 'UniverseExplorer\Binaries\Win64') -Filter 'UniverseExplorer*.exe' -ErrorAction SilentlyContinue |
        Where-Object { $_.Name -notmatch 'CrashReport' } | Select-Object -First 1
    if (-not $gameExe) { throw "No game binary under UniverseExplorer\Binaries\Win64 of the package" }
    Write-Host "Launch check: $($gameExe.Name) rendered, 1280x720 windowed, $LaunchSeconds s"
    $process = Start-Process -FilePath $gameExe.FullName -ArgumentList @('-windowed', '-ResX=1280', '-ResY=720', '-nosound', '-unattended') -PassThru
    Start-Sleep -Seconds $LaunchSeconds
    $process.Refresh()
    if ($process.HasExited) { Write-Host "FAILED: the game exited after less than $LaunchSeconds s (exit code $($process.ExitCode))"; exit 3 }
    Write-Host "Running after $LaunchSeconds s (working set $([math]::Round($process.WorkingSet64 / 1MB)) MB)"
    # Screenshot of the game window. PrintWindow with PW_RENDERFULLCONTENT reads the window itself
    # (DirectX content included), so it also works where the desktop cannot be copied. Best effort:
    # a failed screenshot is reported but does not fail the check.
    $shot = Join-Path $projectRoot "Saved\Packaged\$Configuration-launch.png"
    try {
        Add-Type -AssemblyName System.Drawing
        Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class RueWindow {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hWnd, out RECT rect);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr hWnd, IntPtr hdc, uint flags);
}
'@
        $handle = $process.MainWindowHandle
        if ($handle -eq [IntPtr]::Zero) { throw 'no main window handle' }
        $rect = New-Object RueWindow+RECT
        [void][RueWindow]::GetWindowRect($handle, [ref]$rect)
        $width = $rect.Right - $rect.Left; $height = $rect.Bottom - $rect.Top
        if ($width -le 0 -or $height -le 0) { throw "empty window rectangle ${width}x${height}" }
        $bitmap = New-Object System.Drawing.Bitmap $width, $height
        $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
        $hdc = $graphics.GetHdc()
        $printed = [RueWindow]::PrintWindow($handle, $hdc, 2)
        $graphics.ReleaseHdc($hdc)
        if (-not $printed) { throw 'PrintWindow failed' }
        $bitmap.Save($shot, [System.Drawing.Imaging.ImageFormat]::Png)
        $graphics.Dispose(); $bitmap.Dispose()
        Write-Host "Screenshot: $shot (${width}x${height}, window title '$($process.MainWindowTitle.Trim())')"
    } catch { Write-Host "No screenshot: $($_.Exception.Message)" }
    [void]$process.CloseMainWindow()
    if (-not $process.WaitForExit(20000)) { Write-Host 'Did not close within 20 s: stopping it'; $process.Kill(); $process.WaitForExit() }
    Write-Host "Closed (exit code $($process.ExitCode))"
    $crashesAfter = @(if (Test-Path $crashDir) { Get-ChildItem $crashDir -Directory })
    if ($crashesAfter.Count -gt $crashesBefore.Count) { Write-Host "FAILED: new crash report under $crashDir"; exit 4 }
    Write-Host 'Launch check passed: no crash report'
}

if ($Zip) {
    $zipPath = Join-Path $projectRoot "Saved\Packaged\UniverseExplorer-$Version-Win64-$Configuration.zip"
    if (Test-Path $zipPath) { Remove-Item -Force $zipPath }
    $gameDir = Split-Path -Parent $exe.FullName
    # Ship the game only: never the local Saved folder (settings, logs) created by a launch check.
    $staging = Join-Path $projectRoot "Saved\Packaged\zip-$Configuration"
    if (Test-Path $staging) { Remove-Item -Recurse -Force $staging }
    New-Item -ItemType Directory -Force $staging | Out-Null
    Copy-Item -Recurse -Path (Join-Path $gameDir '*') -Destination $staging
    Get-ChildItem -Path $staging -Recurse -Directory -Filter 'Saved' | Remove-Item -Recurse -Force
    # Debug symbols stay local: players do not need them, and they record the build machine's source paths.
    Get-ChildItem -Path $staging -Recurse -File -Filter '*.pdb' | Remove-Item -Force
    Copy-Item (Join-Path $projectRoot 'THIRD_PARTY_NOTICES.md') $staging
    # M15: the narrated video guide (and its subtitles) beside the executable, for first-time users.
    foreach ($guide in @('RealisticUniverseExplorer_VideoGuide.mp4', 'RealisticUniverseExplorer_VideoGuide.srt')) {
        $guidePath = Join-Path $projectRoot "Docs\Guide\$guide"
        if (Test-Path $guidePath) { Copy-Item $guidePath $staging } else { Write-Host "WARNING: $guide not found (Tools/Guide/README.md makes it)" }
    }
    # Windows' bsdtar writes standard zip entries (forward slashes); Compress-Archive in PowerShell 5.1
    # stores backslashes, which some extractors turn into odd file names.
    $tar = Join-Path $env:SystemRoot 'System32\tar.exe'
    if (Test-Path $tar) {
        Push-Location $staging
        try { & $tar -a -c -f $zipPath * ; if ($LASTEXITCODE -ne 0) { throw "tar failed ($LASTEXITCODE)" } } finally { Pop-Location }
    } else {
        Compress-Archive -Path (Join-Path $staging '*') -DestinationPath $zipPath -CompressionLevel Optimal
    }
    Remove-Item -Recurse -Force $staging
    $hash = (Get-FileHash $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
    Write-Host ("Zip: {0} ({1:N0} MB), SHA-256 {2}" -f $zipPath, ((Get-Item $zipPath).Length / 1MB), $hash)
}
exit 0
