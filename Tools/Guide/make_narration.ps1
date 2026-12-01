<#
.SYNOPSIS
  Speaks every segment of Tools/Guide/video_script.json with the Windows speech synthesiser (offline,
  System.Speech) into Saved/VideoGuide/audio/<id>.wav (22,050 Hz, 16-bit mono) and writes
  Saved/VideoGuide/timing.json: each segment's narration length, which the capture tour
  (RUE.Runtime.VideoTour) and the composer (compose_video.py) use to time the video.
#>
param([string]$Voice = '')
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Speech
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$script = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'video_script.json')) | ConvertFrom-Json
$out = Join-Path $root 'Saved\VideoGuide'
$audio = Join-Path $out 'audio'
New-Item -ItemType Directory -Force $audio | Out-Null
$synth = New-Object System.Speech.Synthesis.SpeechSynthesizer
$name = if ($Voice) { $Voice } else { $script.voice }
try { $synth.SelectVoice($name) } catch { Write-Host "Voice '$name' not available; using the default voice." }
$synth.Rate = 0
$format = New-Object System.Speech.AudioFormat.SpeechAudioFormatInfo(22050, [System.Speech.AudioFormat.AudioBitsPerSample]::Sixteen, [System.Speech.AudioFormat.AudioChannel]::Mono)
$segments = @()
foreach ($segment in $script.segments) {
    $wav = Join-Path $audio ($segment.id + '.wav')
    $synth.SetOutputToWaveFile($wav, $format)
    $synth.Speak($segment.narration)
    $synth.SetOutputToNull()
    $bytes = (Get-Item $wav).Length - 44
    $seconds = [Math]::Round($bytes / (22050 * 2), 3)
    $segments += [ordered]@{ id = $segment.id; capture = $segment.capture; seconds = $seconds }
    Write-Host ("{0,-14} {1,6:N2} s" -f $segment.id, $seconds)
}
$synth.Dispose()
$timing = [ordered]@{ fps = $script.fps; voice = $name; segments = $segments }
$json = $timing | ConvertTo-Json -Depth 4
[IO.File]::WriteAllText((Join-Path $out 'timing.json'), $json, (New-Object System.Text.UTF8Encoding($false)))
$total = 0.0
foreach ($s in $segments) { $total += $s.seconds }
Write-Host ("Narration: {0} segments, {1:N1} s" -f $segments.Count, $total)
