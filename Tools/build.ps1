<#
.SYNOPSIS
  Builds a UniverseExplorer target with UnrealBuildTool (via the engine's Build.bat).

.EXAMPLE
  powershell -NoProfile -ExecutionPolicy Bypass -File Tools\build.ps1
  powershell -NoProfile -ExecutionPolicy Bypass -File Tools\build.ps1 -Target UniverseExplorer -Configuration Development

.NOTES
  Engine location defaults to the audited UE 5.8 launcher install; override with -EngineDir
  or the RUE_ENGINE_DIR environment variable. Exit code is UBT's exit code.

  UBT refuses to build while any Live Coding session runs for the same executable, and every project on
  the launcher engine shares UnrealEditor.exe: another project's open editor would block this build.
  The guard is kept when this project's own Live Coding session runs (it could load half-built modules);
  otherwise it is skipped with -NoHotReloadFromIDE (M15).
#>
param(
    [string]$Target = 'UniverseExplorerEditor',
    [string]$Platform = 'Win64',
    [string]$Configuration = 'Development',
    [string]$EngineDir = $(if ($env:RUE_ENGINE_DIR) { $env:RUE_ENGINE_DIR } else { 'C:\Program Files\Epic Games\UE_5.8' })
)

$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent $PSScriptRoot
$uproject = Join-Path $projectRoot 'UniverseExplorer.uproject'
$buildBat = Join-Path $EngineDir 'Engine\Build\BatchFiles\Build.bat'

if (-not (Test-Path $buildBat)) { throw "Build.bat not found at '$buildBat'. Set -EngineDir or RUE_ENGINE_DIR." }
if (-not (Test-Path $uproject)) { throw "Project file not found at '$uproject'." }

Write-Host "Building $Target $Platform $Configuration"
Write-Host "  Engine : $EngineDir"
Write-Host "  Project: $uproject"

$extra = @()
$liveCoding = @(Get-CimInstance Win32_Process -Filter "Name = 'LiveCodingConsole.exe'" -ErrorAction SilentlyContinue)
if ($liveCoding.Count -gt 0 -and -not ($liveCoding | Where-Object { $_.CommandLine -match 'ProjectName="?UniverseExplorer"?' })) {
    Write-Host "  Live Coding runs for another project only: its guard is skipped (-NoHotReloadFromIDE)"
    $extra += '-NoHotReloadFromIDE'
}

& $buildBat $Target $Platform $Configuration "-Project=$uproject" -WaitMutex @extra
$code = $LASTEXITCODE
Write-Host "UBT exit code: $code"
exit $code
