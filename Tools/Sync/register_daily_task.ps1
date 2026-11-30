<#
.SYNOPSIS
  Registers (or updates) the per-user Windows scheduled task "RUE GitHub daily sync", which runs
  Tools/Sync/sync_to_github.ps1 once a day (21:00 local; runs at the next opportunity if missed).
  Runs only while the user is signed in (no stored password). Remove with:
    Unregister-ScheduledTask -TaskName 'RUE GitHub daily sync' -Confirm:$false
#>
param([string]$At = '21:00')
$ErrorActionPreference = 'Stop'
$script = Join-Path $PSScriptRoot 'sync_to_github.ps1'
$action = New-ScheduledTaskAction -Execute 'powershell.exe' `
    -Argument ("-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File `"$script`" -Reason daily -Quiet") `
    -WorkingDirectory (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$trigger = New-ScheduledTaskTrigger -Daily -At $At
$settings = New-ScheduledTaskSettingsSet -StartWhenAvailable -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries `
    -ExecutionTimeLimit (New-TimeSpan -Minutes 30) -MultipleInstances IgnoreNew
$principal = New-ScheduledTaskPrincipal -UserId ([Security.Principal.WindowsIdentity]::GetCurrent().Name) -LogonType Interactive -RunLevel Limited
Register-ScheduledTask -TaskName 'RUE GitHub daily sync' -Description 'Realistic Universe Explorer: commit and push project + Claude session to the private GitHub repo (requested by the project owner).' `
    -Action $action -Trigger $trigger -Settings $settings -Principal $principal -Force | Out-Null
$task = Get-ScheduledTask -TaskName 'RUE GitHub daily sync'
Write-Host ("Registered '{0}': state={1}, next run={2}" -f $task.TaskName, $task.State, (Get-ScheduledTaskInfo -TaskName $task.TaskName).NextRunTime)
