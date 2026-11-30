<#
.SYNOPSIS
  Builds a UniverseExplorer target with UnrealBuildTool (via the engine's Build.bat).

.EXAMPLE
  powershell -NoProfile -ExecutionPolicy Bypass -File Tools\build.ps1
  powershell -NoProfile -ExecutionPolicy Bypass -File Tools\build.ps1 -Target UniverseExplorer -Configuration Development

.NOTES
  Engine location defaults to the audited UE 5.8 launcher install; override with -EngineDir
  or the RUE_ENGINE_DIR environment variable. Exit code is UBT's exit code.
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

& $buildBat $Target $Platform $Configuration "-Project=$uproject" -WaitMutex
$code = $LASTEXITCODE
Write-Host "UBT exit code: $code"
exit $code
