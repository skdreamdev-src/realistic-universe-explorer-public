<#
.SYNOPSIS
  Runs a Blender asset script headless (DECISIONS.md ADR-007).
.DESCRIPTION
  Blender is resolved from RUE_BLENDER_EXE, then Tools/local.settings.json ("blenderExe"); never hard-coded.
  Scripts run with --factory-startup (no user preferences or add-ons) for reproducibility. Blender's whole
  output (stdout and stderr, e.g. a Python traceback) goes to Saved/Logs/RueBlender-<script>.log; the exit
  code is Blender's (3 for an uncaught Python exception, 1 when rue.finish reports a failed validation), or 1
  when Blender is not a program file (.exe, or a .cmd/.bat wrapper) or cannot be started.
.EXAMPLE
  powershell -NoProfile -ExecutionPolicy Bypass -File Tools\Blender\run_blender.ps1 Tools\Blender\scripts\make_planet_sphere_v001.py
#>
param(
    [Parameter(Mandatory = $true)][string]$Script,
    [string[]]$ScriptArgs = @()
)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

$blender = $env:RUE_BLENDER_EXE
if (-not $blender) {
    $settingsPath = Join-Path $projectRoot 'Tools\local.settings.json'
    if (Test-Path $settingsPath) { $blender = (Get-Content -Raw $settingsPath | ConvertFrom-Json).blenderExe }
}
if (-not $blender -or -not (Test-Path -LiteralPath $blender -PathType Leaf)) {
    throw "Blender not found. Set RUE_BLENDER_EXE or create Tools/local.settings.json with {`"blenderExe`": `"<path to blender.exe>`"} (see Tools/local.settings.example.json)."
}
# Any other file would be opened with its associated application (e.g. Notepad for a .txt), not run as Blender.
if (@('.exe', '.cmd', '.bat') -notcontains [IO.Path]::GetExtension($blender)) {
    throw "Blender must be a program file (blender.exe, or a .cmd/.bat wrapper), not '$blender'. Check RUE_BLENDER_EXE or Tools/local.settings.json."
}

$scriptPath = (Resolve-Path $Script).Path
$log = Join-Path $projectRoot ("Saved\Logs\RueBlender-" + [IO.Path]::GetFileNameWithoutExtension($scriptPath) + ".log")
New-Item -ItemType Directory -Force (Split-Path $log) | Out-Null
Write-Host "Blender: $blender"
Write-Host "Script : $scriptPath"
# Windows PowerShell 5.1 turns each redirected stderr line of a native program into an error record; under 'Stop'
# the first one (a traceback) would end this script, kill Blender and lose the rest of its output and its exit code.
# Under 'Continue' a program that cannot be started is only reported, so its unset exit code is checked below.
$global:LASTEXITCODE = $null
$ErrorActionPreference = 'Continue'
& $blender --background --factory-startup --python-exit-code 3 --python $scriptPath -- --project-root $projectRoot @ScriptArgs *> $log
$code = $LASTEXITCODE
$ErrorActionPreference = 'Stop'
if ($null -eq $code) {
    Write-Host "FAILED: Blender did not start ($blender): $($Error[0])"
    exit 1
}
Select-String -Path $log -Pattern '^RUE |Error|Traceback' | Select-Object -First 60 | ForEach-Object { $_.Line }
if ($code -ne 0) {
    # The end of the log holds the traceback (file, line, exception) and Blender's own error line.
    Write-Host '--- end of the log ---'
    Get-Content -Path $log -Tail 30 | ForEach-Object { Write-Host $_ }
}
Write-Host "Blender exit code: $code (log: $log)"
exit $code
