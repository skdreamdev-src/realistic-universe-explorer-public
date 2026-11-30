<#
.SYNOPSIS
  Runs a Blender asset script headless (DECISIONS.md ADR-007).
.DESCRIPTION
  Blender is resolved from RUE_BLENDER_EXE, then Tools/local.settings.json ("blenderExe"); never hard-coded.
  Scripts run with --factory-startup (no user preferences or add-ons) for reproducibility.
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
if (-not $blender -or -not (Test-Path $blender)) {
    throw "Blender not found. Set RUE_BLENDER_EXE or create Tools/local.settings.json with {`"blenderExe`": `"<path to blender.exe>`"} (see Tools/local.settings.example.json)."
}

$scriptPath = (Resolve-Path $Script).Path
$log = Join-Path $projectRoot ("Saved\Logs\RueBlender-" + [IO.Path]::GetFileNameWithoutExtension($scriptPath) + ".log")
New-Item -ItemType Directory -Force (Split-Path $log) | Out-Null
Write-Host "Blender: $blender"
Write-Host "Script : $scriptPath"
& $blender --background --factory-startup --python-exit-code 3 --python $scriptPath -- --project-root $projectRoot @ScriptArgs *> $log
$code = $LASTEXITCODE
Select-String -Path $log -Pattern '^RUE |Error|Traceback' | Select-Object -First 60 | ForEach-Object { $_.Line }
Write-Host "Blender exit code: $code (log: $log)"
exit $code
