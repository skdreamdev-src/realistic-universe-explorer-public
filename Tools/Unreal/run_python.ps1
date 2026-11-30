<#
.SYNOPSIS
  Runs an Unreal editor Python script headless (PythonScriptCommandlet) against this project.
.EXAMPLE
  powershell -NoProfile -ExecutionPolicy Bypass -File Tools\Unreal\run_python.ps1 Tools\Unreal\create_materials.py
.NOTES
  Exit code is non-zero if the commandlet fails or the log contains a Python error.
#>
param(
    [Parameter(Mandatory = $true)][string]$Script,
    [string]$EngineDir = $(if ($env:RUE_ENGINE_DIR) { $env:RUE_ENGINE_DIR } else { 'C:\Program Files\Epic Games\UE_5.8' })
)
$ErrorActionPreference = 'Stop'
$projectRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$uproject = Join-Path $projectRoot 'UniverseExplorer.uproject'
$scriptPath = (Resolve-Path $Script).Path
$editorCmd = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$log = Join-Path $projectRoot ("Saved\Logs\RuePython-" + [IO.Path]::GetFileNameWithoutExtension($scriptPath) + ".log")
New-Item -ItemType Directory -Force (Split-Path $log) | Out-Null

$arguments = "`"$uproject`" -run=pythonscript -script=`"$scriptPath`" -unattended -nullrhi -nosplash -nopause -nosound -abslog=`"$log`""
Write-Host "Running $scriptPath"
$process = Start-Process -FilePath $editorCmd -ArgumentList $arguments -PassThru -NoNewWindow
$null = $process.Handle
$process.WaitForExit()
$code = $process.ExitCode
$pythonErrors = @(Select-String -Path $log -Pattern 'LogPython: Error|Traceback \(most recent call last\)')
Select-String -Path $log -Pattern 'LogPython: (RUE|Error)|Traceback|Error:' | Select-Object -First 40 | ForEach-Object { $_.Line }
Write-Host "Commandlet exit code: $code; Python errors: $($pythonErrors.Count); log: $log"
if ($code -ne 0 -or $pythonErrors.Count -gt 0) { exit 1 }
exit 0
