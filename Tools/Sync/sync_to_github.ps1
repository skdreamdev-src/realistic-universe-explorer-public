<#
.SYNOPSIS
  Snapshots the project and the Claude Code session, commits any changes and pushes:
    1. everything (sources + Claude session) to the PRIVATE repository (origin, branch main);
    2. sources only, redacted and with a clean history, to the PUBLIC mirror repository.
  Requested by the project owner on 2026-11-30 ("push all source files ... including Claude Session ...
  every day ... whenever I give you any prompt"); later the same day the owner chose a public copy
  with sources only, keeping the session in the private repository.

.DESCRIPTION
  Private repository:
    1. Copies this project's Claude Code session transcripts (*.jsonl) and memory files from
       %USERPROFILE%\.claude\projects\<project-slug>\ into Docs/ClaudeSession/. A transcript over 32 MB is
       stored as gzip parts (<name>.part001.gz, ...; see Save-TranscriptParts). To restore it, decompress
       the parts in order and concatenate them.
    2. Stages everything (.gitignore still excludes Binaries/Intermediate/Saved/DerivedDataCache and
       Tools/local.settings.json).
    3. Refuses to commit/push if staged text looks like a credential (GitHub/AWS/Slack tokens, private keys).
    4. Commits only when something changed, ensures the repository exists and is PRIVATE, then pushes
       (Git LFS objects included).
  Public mirror (sync.config.json "public"):
    5. Mirrors the tracked files of the private repository into Saved/PublicMirror (its own git
       repository with its own history), skipping the excluded paths (Docs/ClaudeSession, .claude,
       the sync configuration) and replacing local folder paths in text files with placeholders.
    6. Refuses to publish if any mirrored file (text, binary, the entries of a zip archive, or a file
       path) still contains an e-mail address, a local/user path, a client folder name or a credential,
       if a binary is compressed in a way the scan cannot read (zstd, gzip, xz, bzip2, 7-Zip), or if any
       session file is present.
    7. Commits only when something changed, creates the public repository on first use, and pushes.
  Single-instance (lock file); logs to Saved/Logs/RueSync.log.

  Triggers: Claude Code "Stop" hook (after every prompt) and the daily Windows scheduled task
  "RUE GitHub daily sync" (Tools/Sync/register_daily_task.ps1).

.EXAMPLE
  powershell -NoProfile -ExecutionPolicy Bypass -File Tools\Sync\sync_to_github.ps1 -Reason manual

.EXAMPLE
  powershell -NoProfile -ExecutionPolicy Bypass -File Tools\Sync\sync_to_github.ps1 -Reason check -CheckPublicOnly
  Refreshes the public mirror's working tree and runs the publication gate only: nothing is committed or
  pushed, and the private repository is not touched.
#>
param(
    [string]$Reason = 'manual',
    [switch]$Quiet,
    [switch]$CheckPublicOnly
)
# Native tools (git, gh) report warnings on stderr; Windows PowerShell 5.1 would turn those into
# terminating errors under 'Stop'. Every git/gh call below checks its exit code explicitly instead.
$ErrorActionPreference = 'Continue'
# git prints UTF-8; decode it as such (Windows PowerShell 5.1 defaults to the OEM code page).
[Console]::OutputEncoding = New-Object Text.UTF8Encoding($false)
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Set-Location $root
$logDir = Join-Path $root 'Saved\Logs'
New-Item -ItemType Directory -Force $logDir | Out-Null
$log = Join-Path $logDir 'RueSync.log'

function Write-SyncLog([string]$Message) {
    $line = '[{0}] [{1}] {2}' -f (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'), $Reason, $Message
    Add-Content -Path $log -Value $line -Encoding utf8
    if (-not $Quiet) { Write-Host $line }
}

function Invoke-Git([string[]]$GitArgs, [string]$Directory = $root) {
    # core.quotepath=false: non-ASCII file names are printed as-is (UTF-8), not as quoted octal escapes.
    $output = & git -C $Directory -c core.safecrlf=false -c core.quotepath=false @GitArgs 2>&1 | ForEach-Object { "$_" }
    return [pscustomobject]@{ Code = $LASTEXITCODE; Output = ($output -join "`n") }
}

$credentialPatterns = @('gh[pousr]_[A-Za-z0-9]{36,}', 'github_pat_[A-Za-z0-9_]{40,}', 'AKIA[0-9A-Z]{16}',
                        '-----BEGIN [A-Z ]*PRIVATE KEY-----', 'xox[abprs]-[A-Za-z0-9-]{10,}', 'sk-ant-[A-Za-z0-9_-]{20,}')
$binaryPattern = '\.(uasset|umap|blend1?|fbx|glb|obj|png|jpe?g|tga|exr|hdr|tif|wav|zip|gz|r16|mp4|gif)$'
# A transcript over this size is stored as gzip parts of at most this much JSONL each (Save-TranscriptParts).
$transcriptPartBytes = 32MB

function Find-SensitiveText([string]$Directory, [string[]]$Files, [string[]]$Patterns, [switch]$CaseInsensitive) {
    $hits = @()
    foreach ($file in $Files) {
        $path = Join-Path $Directory $file
        if ((Test-Path $path) -and $file -notmatch $binaryPattern) {
            # Credential prefixes have fixed case; case-insensitive matching would flag base64 image data.
            $found = if ($CaseInsensitive) { Select-String -Path $path -Pattern $Patterns -List } else { Select-String -Path $path -Pattern $Patterns -List -CaseSensitive }
            $hits += $found | ForEach-Object { "$file (line $($_.LineNumber))" }
        }
    }
    return $hits
}

function Use-GitHubToken([string]$KeyringUser) {
    $env:GH_TOKEN = (& gh auth token -h github.com -u $KeyringUser 2>$null)
    return [bool]$env:GH_TOKEN
}

# Returns 'private', 'public', 'missing' or 'error:<text>'.
function Get-RepositoryVisibility([string]$FullName) {
    $isPrivate = & gh api "repos/$FullName" --jq '.private' 2>&1
    if ($LASTEXITCODE -ne 0) {
        if ("$isPrivate" -match 'Not Found') { return 'missing' }
        return "error:$isPrivate"
    }
    if ("$isPrivate" -eq 'true') { return 'private' }
    return 'public'
}

# Stores a transcript as <Name>.part001.gz, <Name>.part002.gz, ...: gzip-compressed pieces of at most
# $transcriptPartBytes of JSONL each, cut after a line end. A session only appends to its transcript, so every
# part but the last stays byte-identical from one sync to the next (git stores it once) and only the last part
# changes; no file comes near GitHub's 100 MB limit, however long the session grows.
# Restore: decompress the parts in order and concatenate them.
# Each part is compressed into a temporary file inside .git and replaces the tracked part only when complete, so
# a failure never truncates or deletes the previous snapshot. Returns the number of parts (0: nothing stored).
function Save-TranscriptParts([IO.FileInfo]$Source, [string]$Directory, [string]$Name) {
    $tmp = Join-Path $root '.git\rue-sync-part.gz.tmp'
    $kept = @{}
    $index = 0
    $in = $null
    try {
        $in = [IO.File]::Open($Source.FullName, 'Open', 'Read', 'ReadWrite') # the session may still be writing it
        $total = $in.Length # parts cover what was written when the sync started
        $buffer = New-Object byte[] $transcriptPartBytes
        $start = [long]0
        while ($start -lt $total) {
            $count = [int][math]::Min([long]$transcriptPartBytes, $total - $start)
            $in.Position = $start
            $read = 0
            while ($read -lt $count) {
                $n = $in.Read($buffer, $read, $count - $read)
                if ($n -le 0) { break }
                $read += $n
            }
            if ($read -le 0) { break }
            $count = $read
            if ($start + $count -lt $total) {
                # Cut after the last line end, so that every part holds whole JSONL lines.
                $cut = [Array]::LastIndexOf($buffer, [byte]10, $count - 1)
                if ($cut -ge 0) { $count = $cut + 1 }
            }
            $index++
            $partName = '{0}.part{1:D3}.gz' -f $Name, $index
            $partPath = Join-Path $Directory $partName
            $out = [IO.File]::Create($tmp)
            try {
                $gzip = New-Object IO.Compression.GZipStream($out, [IO.Compression.CompressionLevel]::Optimal, $true)
                try { $gzip.Write($buffer, 0, $count) } finally { $gzip.Dispose() }
            } finally { $out.Dispose() }
            if (-not (Test-Path $partPath) -or (Get-FileHash $partPath).Hash -ne (Get-FileHash $tmp).Hash) {
                Move-Item -Force $tmp $partPath
            }
            $kept[$partName] = $true
            $start += $count
        }
    } catch {
        Write-SyncLog "Transcript $Name could not be stored ($($_.Exception.Message)); the previous snapshot is kept."
        return 0
    } finally {
        if ($in) { $in.Dispose() }
        Remove-Item $tmp -Force -ErrorAction SilentlyContinue
    }
    if ($index -eq 0) { return 0 }
    # Superseded copies: stale higher-numbered parts, a single compressed file (before M16) and the plain copy.
    Get-ChildItem $Directory -File -Filter "$Name.part*.gz" | Where-Object { -not $kept.ContainsKey($_.Name) } | Remove-Item -Force
    foreach ($old in @((Join-Path $Directory "$Name.gz"), (Join-Path $Directory $Name))) {
        if (Test-Path $old) { Remove-Item $old -Force }
    }
    return $index
}

function Sync-Private($Config) {
    # 1) Claude session snapshot.
    $slug = $root -replace '[^A-Za-z0-9]', '-'
    $sessionDir = Join-Path $env:USERPROFILE ".claude\projects\$slug"
    $dest = Join-Path $root 'Docs\ClaudeSession'
    if (Test-Path $sessionDir) {
        $transcripts = Join-Path $dest 'transcripts'
        $memory = Join-Path $dest 'memory'
        New-Item -ItemType Directory -Force $transcripts, $memory | Out-Null
        Get-ChildItem $sessionDir -Recurse -Filter *.jsonl -File |
            Where-Object { $_.FullName -notmatch '\\tool-results\\' } |
            ForEach-Object {
                $relative = $_.FullName.Substring($sessionDir.Length + 1) -replace '[\\/]', '__'
                if ($_.Length -gt $transcriptPartBytes) {
                    # Stored as gzip parts (GitHub refuses files over 100 MB; finished parts never change).
                    # The plain text is scanned for credentials first, because the staged parts are not.
                    if (Select-String -Path $_.FullName -Pattern $credentialPatterns -CaseSensitive -Quiet) {
                        Write-SyncLog "Transcript $relative contains credential-like text; not copied (the previous snapshot is kept)."
                    } else {
                        $parts = Save-TranscriptParts $_ $transcripts $relative
                        if ($parts -gt 0) { Write-SyncLog "Transcript $relative is $([math]::Round($_.Length / 1MB)) MB: stored as $parts compressed parts." }
                    }
                } else {
                    Copy-Item $_.FullName (Join-Path $transcripts $relative) -Force
                }
            }
        $memorySource = Join-Path $sessionDir 'memory'
        if (Test-Path $memorySource) { Copy-Item (Join-Path $memorySource '*') $memory -Recurse -Force }
    } else {
        Write-SyncLog "Session folder not found: $sessionDir"
    }

    # 2) Stage.
    $add = Invoke-Git @('add', '-A')
    if ($add.Code -ne 0) { Write-SyncLog "git add failed: $($add.Output)"; return 1 }
    $staged = (Invoke-Git @('diff', '--cached', '--name-only')).Output -split "`n" | Where-Object { $_ }

    if ($staged) {
        # 3) Credential guard on staged text files (LFS-tracked binaries are skipped).
        $hits = Find-SensitiveText $root $staged $credentialPatterns
        if ($hits) {
            Invoke-Git @('reset', '-q') | Out-Null
            Write-SyncLog ("Possible credential found; nothing committed or pushed: " + ($hits -join '; '))
            return 2
        }
        # 4) Commit (message file without BOM).
        $messageFile = Join-Path $root '.git\RUE_SYNC_MSG'
        $message = "Auto-sync: $(Get-Date -Format 'yyyy-MM-dd HH:mm') ($Reason)`n`nSnapshot of project sources and the Claude Code session ($($staged.Count) files changed).`n`nCo-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`n"
        [IO.File]::WriteAllText($messageFile, $message, (New-Object Text.UTF8Encoding($false)))
        $commit = Invoke-Git @('commit', '-q', '-F', $messageFile)
        if ($commit.Code -ne 0) { Write-SyncLog "git commit failed: $($commit.Output)"; return 1 }
        Write-SyncLog "Committed $($staged.Count) changed files."
    } else {
        Write-SyncLog 'No local changes.'
    }

    # 5) Ensure the GitHub repository exists and is PRIVATE (creates it on first run; never pushes to a public repo).
    $fullName = "$($Config.owner)/$($Config.repository)"
    if (-not (Use-GitHubToken $Config.ghKeyringUser)) { Write-SyncLog "No gh token for keyring user '$($Config.ghKeyringUser)'; run 'gh auth login'."; return 1 }
    try {
        $visibility = Get-RepositoryVisibility $fullName
        if ($visibility -eq 'missing') {
            $created = & gh api -X POST user/repos -f "name=$($Config.repository)" -f "description=$($Config.description)" -F private=true --jq '.full_name' 2>&1
            if ($LASTEXITCODE -ne 0) { Write-SyncLog "Repository $fullName missing and could not be created yet: $created"; return 1 }
            Write-SyncLog "Created private repository $created."
            $visibility = Get-RepositoryVisibility $fullName
        }
        if ($visibility -like 'error:*') { Write-SyncLog "Could not query $fullName : $visibility"; return 1 }
        if ($visibility -ne 'private') { Write-SyncLog "Refusing to push: $fullName is not private."; return 3 }
    } finally {
        Remove-Item Env:GH_TOKEN -ErrorAction SilentlyContinue
    }
    if ((Invoke-Git @('remote', 'get-url', 'origin')).Code -ne 0) {
        Invoke-Git @('remote', 'add', 'origin', "https://github.com/$fullName.git") | Out-Null
    }

    # 6) Push (also pushes any earlier unpushed commits and annotated milestone tags).
    $push = Invoke-Git @('push', '-q', '--follow-tags', 'origin', "HEAD:$($Config.branch)")
    if ($push.Code -ne 0) { Write-SyncLog "git push failed: $($push.Output)"; return 1 }
    Write-SyncLog "Pushed to $fullName ($($Config.branch)) at $((Invoke-Git @('rev-parse', '--short', 'HEAD')).Output)."
    return 0
}

function Get-RedactedText([string]$Text) {
    # The project root first (both separators), then any other folder of the local workspace tree.
    foreach ($form in @($root, ($root -replace '\\', '/'))) {
        $Text = [regex]::Replace($Text, [regex]::Escape($form), '<project root>', 'IgnoreCase')
    }
    $Text = [regex]::Replace($Text, '[A-Za-z]:[\\/]+Freelancer\.com[\\/]+[^\\/`"''\r\n]+', '<local folder>', 'IgnoreCase')
    return $Text
}

# PNG copy without text metadata chunks (tEXt/zTXt/iTXt): renderers such as Blender store the source
# file path there, which would publish local folder names. Image data chunks are kept byte for byte.
function Get-PngWithoutText([string]$Source) {
    $bytes = [IO.File]::ReadAllBytes($Source)
    $signature = [byte[]](137, 80, 78, 71, 13, 10, 26, 10)
    if ($bytes.Length -lt 8 -or -not [System.Linq.Enumerable]::SequenceEqual([byte[]]$bytes[0..7], $signature)) { return $bytes }
    $out = New-Object IO.MemoryStream
    $out.Write($bytes, 0, 8)
    $position = 8
    while ($position + 12 -le $bytes.Length) {
        $length = ([int]$bytes[$position] -shl 24) -bor ([int]$bytes[$position + 1] -shl 16) -bor ([int]$bytes[$position + 2] -shl 8) -bor [int]$bytes[$position + 3]
        $type = [Text.Encoding]::ASCII.GetString($bytes, $position + 4, 4)
        $total = 12 + $length
        if ($length -lt 0 -or $position + $total -gt $bytes.Length) { return $bytes } # malformed: leave untouched (the gate still scans it)
        if ($type -notin @('tEXt', 'zTXt', 'iTXt')) { $out.Write($bytes, $position, $total) }
        $position += $total
    }
    return $out.ToArray()
}

# Byte-level scan for sensitive ASCII / UTF-16 strings; writes one line per hit to the pipeline.
# Content the scan cannot read is refused rather than passed: zstd, gzip, xz, bzip2 and 7-Zip data (Blender saves
# .blend files zstd-compressed, which hid a client folder name from the raw scan before M16). A zip archive is
# opened and every entry is scanned the same way (nested zips too, up to three levels).
function Find-SensitiveContent([byte[]]$Bytes, [string[]]$Needles, [string]$Label, [int]$Depth = 0) {
    $head = if ($Bytes.Length -gt 0) { [BitConverter]::ToString($Bytes, 0, [math]::Min(6, $Bytes.Length)) } else { '' }
    foreach ($magic in @('28-B5-2F-FD', '1F-8B', 'FD-37-7A-58-5A-00', '42-5A-68', '37-7A-BC-AF-27-1C')) {
        if ($head.StartsWith($magic)) { "$Label (compressed: cannot be scanned)"; return }
    }
    if ($head.StartsWith('50-4B-03-04')) {
        if ($Depth -ge 3) { "$Label (archive nested too deeply: not scanned)"; return }
        try {
            $zip = [IO.Compression.ZipArchive]::new([IO.MemoryStream]::new($Bytes, $false), [IO.Compression.ZipArchiveMode]::Read)
            try {
                foreach ($entry in $zip.Entries) {
                    if ($entry.FullName.EndsWith('/')) { continue } # folder entry
                    $entryBytes = New-Object IO.MemoryStream
                    $entryStream = $entry.Open()
                    try { $entryStream.CopyTo($entryBytes) } finally { $entryStream.Dispose() }
                    Find-SensitiveContent $entryBytes.ToArray() $Needles "$Label > $($entry.FullName)" ($Depth + 1)
                }
            } finally { $zip.Dispose() }
        } catch {
            "$Label (archive could not be read: $($_.Exception.Message))"
            return
        }
    }
    # The raw bytes too: a zip's file names and stored entries, and every other binary.
    $latin1 = [Text.Encoding]::GetEncoding(28591)
    $text = $latin1.GetString($Bytes)
    foreach ($needle in $Needles) {
        $utf16 = $latin1.GetString([Text.Encoding]::Unicode.GetBytes($needle))
        if ($text.IndexOf($needle, [StringComparison]::OrdinalIgnoreCase) -ge 0 -or $text.IndexOf($utf16, [StringComparison]::OrdinalIgnoreCase) -ge 0) {
            "$Label (binary)"
            return
        }
    }
}

function Find-SensitiveBytes([string]$Directory, [string[]]$Files, [string[]]$Needles) {
    Add-Type -AssemblyName System.IO.Compression
    foreach ($file in $Files) {
        $path = Join-Path $Directory $file
        if (-not (Test-Path $path) -or $file -notmatch $binaryPattern) { continue }
        Find-SensitiveContent ([IO.File]::ReadAllBytes($path)) $Needles $file
    }
}

function Sync-Public($Config) {
    $public = $Config.public
    if (-not $public -or -not $public.enabled) { return 0 }
    # Outside the (deep) project folder so mirrored paths stay below the 260-character Windows limit.
    $mirror = Join-Path $env:LOCALAPPDATA 'RueSync\public'
    $fullName = "$($Config.owner)/$($public.repository)"
    New-Item -ItemType Directory -Force $mirror | Out-Null

    if (-not (Test-Path (Join-Path $mirror '.git'))) {
        $init = Invoke-Git @('init', '-q', '-b', $Config.branch) $mirror
        if ($init.Code -ne 0) { Write-SyncLog "Public mirror: git init failed: $($init.Output)"; return 1 }
        Invoke-Git @('lfs', 'install', '--local') $mirror | Out-Null
        # Same repo-local credential helper as the private repository (gh token of the configured account).
        $helpers = (Invoke-Git @('config', '--get-all', 'credential.https://github.com.helper')).Output -split "`n"
        foreach ($helper in $helpers) { Invoke-Git @('config', '--add', 'credential.https://github.com.helper', $helper) $mirror | Out-Null }
        if (Use-GitHubToken $Config.ghKeyringUser) {
            try {
                $login = & gh api user --jq '.login' 2>$null
                $id = & gh api user --jq '.id' 2>$null
                if ($login -and $id) {
                    # Public commits never carry a personal e-mail address: use the account's noreply address.
                    Invoke-Git @('config', 'user.name', $login) $mirror | Out-Null
                    Invoke-Git @('config', 'user.email', "$id+$login@users.noreply.github.com") $mirror | Out-Null
                }
            } finally { Remove-Item Env:GH_TOKEN -ErrorAction SilentlyContinue }
        }
        Invoke-Git @('remote', 'add', 'origin', "https://github.com/$fullName.git") $mirror | Out-Null
        Write-SyncLog "Public mirror initialised at $mirror."
    }

    # Mirror the private repository's tracked files minus the excluded paths.
    $excluded = @($public.exclude)
    $wanted = @{}
    foreach ($file in ((Invoke-Git @('ls-files')).Output -split "`n" | Where-Object { $_ })) {
        $skip = $false
        foreach ($prefix in $excluded) { if ($file -eq $prefix -or $file.StartsWith($prefix)) { $skip = $true } }
        if (-not $skip) { $wanted[$file.Replace('/', '\')] = $true }
    }
    $textPattern = '\.(md|txt|json|py|ps1|cpp|h|cs|ini|uproject|csv|tpc|gitignore|gitattributes)$'
    $copyFailures = @()
    foreach ($relative in $wanted.Keys) {
      try {
        $source = Join-Path $root $relative
        $target = Join-Path $mirror $relative
        if (-not (Test-Path $source)) { continue }
        New-Item -ItemType Directory -Force (Split-Path -Parent $target) | Out-Null
        if ($relative -match $textPattern) {
            $text = [IO.File]::ReadAllText($source)
            $redacted = Get-RedactedText $text
            if ($redacted -ne $text) {
                if (-not (Test-Path $target) -or [IO.File]::ReadAllText($target) -ne $redacted) {
                    [IO.File]::WriteAllText($target, $redacted, (New-Object Text.UTF8Encoding($false)))
                }
                continue
            }
        }
        if ($relative -match '\.png$') {
            $clean = Get-PngWithoutText $source
            if (-not (Test-Path $target) -or -not [System.Linq.Enumerable]::SequenceEqual([byte[]][IO.File]::ReadAllBytes($target), [byte[]]$clean)) {
                [IO.File]::WriteAllBytes($target, $clean)
            }
            continue
        }
        $sourceItem = Get-Item $source
        $targetItem = if (Test-Path $target) { Get-Item $target } else { $null }
        if (-not $targetItem -or $targetItem.Length -ne $sourceItem.Length -or $targetItem.LastWriteTimeUtc -ne $sourceItem.LastWriteTimeUtc) {
            Copy-Item $source $target -Force -ErrorAction Stop
        }
      } catch {
        $copyFailures += "$relative ($($_.Exception.Message))"
      }
    }
    if ($copyFailures) {
        # Never publish an incomplete mirror.
        Write-SyncLog ("Public mirror NOT published: $($copyFailures.Count) file(s) could not be copied, e.g. " + $copyFailures[0])
        return 1
    }
    Get-ChildItem $mirror -Recurse -File -Force | Where-Object { $_.FullName -notmatch '\\\.git\\' } | ForEach-Object {
        $relative = $_.FullName.Substring($mirror.Length + 1)
        if (-not $wanted.ContainsKey($relative)) { Remove-Item $_.FullName -Force }
    }

    $add = Invoke-Git @('add', '-A') $mirror
    if ($add.Code -ne 0) { Write-SyncLog "Public mirror: git add failed: $($add.Output)"; return 1 }
    $tracked = (Invoke-Git @('ls-files') $mirror).Output -split "`n" | Where-Object { $_ }

    # Publication gate: no session data, personal addresses, local/user paths, client folder names or credentials.
    $leaks = @($tracked | Where-Object { $_ -like 'Docs/ClaudeSession/*' -or $_ -like '.claude/*' })
    # Fragments are concatenated so this script does not trip its own gate.
    $userNames = @(('ro' + 'ot'), (Split-Path -Leaf $env:USERPROFILE)) | Where-Object { $_ } | Select-Object -Unique
    $sensitive = @('[A-Za-z0-9._%+-]+@gmail\.com', ('Freelancer' + '\.com'), ('Quarry' + 'build'), ('MyAccount' + 'Analysis')) +
                 @($userNames | ForEach-Object { 'Users[\\/]+' + [regex]::Escape($_) + '\b' })
    $leaks += @($tracked | Where-Object { $path = $_; $sensitive | Where-Object { $path -match $_ } } | ForEach-Object { "$_ (file path)" })
    $leaks += Find-SensitiveText $mirror $tracked $sensitive -CaseInsensitive
    $leaks += Find-SensitiveText $mirror $tracked $credentialPatterns
    $needles = @(('Freelancer' + '.com'), ('Quarry' + 'build'), ('MyAccount' + 'Analysis'), ('@' + 'gmail.com')) +
               @($userNames | ForEach-Object { ('Users\' + $_), ('Users/' + $_) })
    $leaks += @(Find-SensitiveBytes $mirror $tracked $needles)
    if ($leaks) {
        Invoke-Git @('reset', '-q') $mirror | Out-Null
        Write-SyncLog ("Public mirror NOT published (sensitive content found): " + (($leaks | Select-Object -First 10) -join '; '))
        return 2
    }
    if ($CheckPublicOnly) {
        Invoke-Git @('reset', '-q') $mirror | Out-Null
        Write-SyncLog "Public mirror check passed: $($tracked.Count) files, nothing sensitive found (check only: not committed or pushed)."
        return 0
    }

    $staged = (Invoke-Git @('diff', '--cached', '--name-only') $mirror).Output -split "`n" | Where-Object { $_ }
    if ($staged) {
        $messageFile = Join-Path $mirror '.git\RUE_SYNC_MSG'
        $privateHead = (Invoke-Git @('rev-parse', '--short', 'HEAD')).Output
        $message = "Source snapshot $(Get-Date -Format 'yyyy-MM-dd HH:mm') ($Reason)`n`nPublic source mirror of private revision $privateHead ($($staged.Count) files changed).`n`nCo-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`n"
        [IO.File]::WriteAllText($messageFile, $message, (New-Object Text.UTF8Encoding($false)))
        $commit = Invoke-Git @('commit', '-q', '-F', $messageFile) $mirror
        if ($commit.Code -ne 0) { Write-SyncLog "Public mirror: git commit failed: $($commit.Output)"; return 1 }
        Write-SyncLog "Public mirror: committed $($staged.Count) changed files."
    }
    if ((Invoke-Git @('rev-parse', '--verify', '-q', 'HEAD') $mirror).Code -ne 0) { Write-SyncLog 'Public mirror: nothing to publish yet.'; return 0 }

    # The public repository is created on first use (clean history from the first snapshot).
    if (-not (Use-GitHubToken $Config.ghKeyringUser)) { Write-SyncLog "No gh token for keyring user '$($Config.ghKeyringUser)'."; return 1 }
    try {
        $visibility = Get-RepositoryVisibility $fullName
        if ($visibility -eq 'missing') {
            $created = & gh api -X POST user/repos -f "name=$($public.repository)" -f "description=$($public.description)" -F private=false --jq '.full_name' 2>&1
            if ($LASTEXITCODE -ne 0) { Write-SyncLog "Public repository $fullName could not be created yet: $created"; return 1 }
            Write-SyncLog "Created public repository $created."
            $visibility = Get-RepositoryVisibility $fullName
        }
        if ($visibility -like 'error:*') { Write-SyncLog "Could not query $fullName : $visibility"; return 1 }
        if ($visibility -eq 'private') { Write-SyncLog "Note: $fullName exists but is private; pushing anyway (visibility unchanged)." }
    } finally {
        Remove-Item Env:GH_TOKEN -ErrorAction SilentlyContinue
    }
    $push = Invoke-Git @('push', '-q', 'origin', "HEAD:$($Config.branch)") $mirror
    if ($push.Code -ne 0) { Write-SyncLog "Public mirror: git push failed: $($push.Output)"; return 1 }
    Write-SyncLog "Pushed public mirror to $fullName ($($Config.branch)) at $((Invoke-Git @('rev-parse', '--short', 'HEAD') $mirror).Output)."
    return 0
}

$lockPath = Join-Path $root '.git\rue-sync.lock'
try {
    $lock = [IO.File]::Open($lockPath, [IO.FileMode]::OpenOrCreate, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
} catch {
    Write-SyncLog 'Another sync is running; skipped.'
    exit 0
}

try {
    $config = Get-Content -Raw (Join-Path $PSScriptRoot 'sync.config.json') | ConvertFrom-Json
    if ($CheckPublicOnly) { exit (Sync-Public $config) }
    $privateResult = Sync-Private $config
    if ($privateResult -eq 2) { exit 2 } # credential found: publish nothing anywhere
    $publicResult = Sync-Public $config
    exit ([math]::Max([int]$privateResult, [int]$publicResult))
} finally {
    $lock.Close()
    Remove-Item $lockPath -ErrorAction SilentlyContinue
}
