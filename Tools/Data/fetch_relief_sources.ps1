<#
.SYNOPSIS
  Downloads the public-domain global elevation models used for terrain relief (M13) into the local
  imagery cache and writes Data/Sources/relief/manifest.json (URL, UTC retrieval time, SHA-256, size,
  licence) and the short quoted statements of each model's datum and units.

.NOTES
  Sources (all public domain, credit requested):
    Moon     NASA Goddard SVS 4720, CGI Moon Kit: LRO LOLA elevation, 16 pixels/degree, float km (66 MB)
    Mars     NASA PDS Geosciences Node: MGS MOLA MEGDR topography, 16 pixels/degree, int16 m, and its PDS label (33 MB)
    Mercury  USGS Astrogeology: Mercury MESSENGER global DEM, 665 m/pixel, int16 m (GeoTIFF, 531 MB)
  Like the M12 maps, the raw files stay in a cache outside the repository (default
  %LOCALAPPDATA%\RueImagery); the repository keeps their hashes and the products written by
  Tools/Data/build_relief.py. Only public services are contacted; no credentials or personal data
  are sent. -Only <names> refetches single files. -UseCache keeps a file already in the cache only if
  it matches its entry in the existing manifest (URL, size and SHA-256), and keeps that entry's
  retrieval time; any other cached file, e.g. one left by an interrupted download, is fetched again.
  Downloads go to <file>.part and are moved into place only when complete, and no shorter than the
  Content-Length the server announces (a warning says when none is announced). A manifest that cannot
  be read stops -UseCache and -Only; a full fetch without them rebuilds it.
#>
param(
    [string]$CacheDir = (Join-Path $env:LOCALAPPDATA 'RueImagery'),
    [string[]]$Only = @(),
    [switch]$UseCache
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue' # Invoke-WebRequest is far slower with the progress bar
# 'powershell -File' passes '-Only a,b' as one string: split it.
$Only = @($Only | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$out = Join-Path $root 'Data\Sources\relief'
New-Item -ItemType Directory -Force $out, $CacheDir | Out-Null

$nasa = 'NASA data, public domain (NASA media usage guidelines); credit the source named here.'
$pds = 'NASA Planetary Data System archive product, public domain; credit the MGS MOLA Science Team and the PDS Geosciences Node.'
$usgs = 'USGS Astrogeology Science Center product, public domain (use constraints: none); credit USGS and the mission.'
$sources = [ordered]@{
    'moon_lola_ldem_16.tif' = @{ url = 'https://svs.gsfc.nasa.gov/vis/a000000/a004700/a004720/ldem_16.tif'; credit = 'NASA Goddard SVS 4720, CGI Moon Kit (E. Wright): LRO LOLA gridded elevation, 16 pixels/degree (NASA/GSFC LOLA Science Team)'; license = $nasa }
    'mars_mola_megt90n000eb.img' = @{ url = 'https://pds-geosciences.wustl.edu/mgs/mgs-m-mola-5-megdr-l3-v1/mgsl_300x/meg016/megt90n000eb.img'; credit = 'MGS MOLA Mission Experiment Gridded Data Record MEGT90N000EB, topography 16 pixels/degree (NASA PDS Geosciences Node; MOLA Science Team, D. E. Smith et al.)'; license = $pds }
    'mars_mola_megt90n000eb.lbl' = @{ url = 'https://pds-geosciences.wustl.edu/mgs/mgs-m-mola-5-megdr-l3-v1/mgsl_300x/meg016/megt90n000eb.lbl'; credit = 'PDS label of MEGT90N000EB (NASA PDS Geosciences Node)'; license = $pds }
    'mercury_messenger_usgs_dem_665m_v2.tif' = @{ url = 'https://planetarymaps.usgs.gov/mosaic/Mercury_Messenger_USGS_DEM_Global_665m_v2.tif'; credit = 'USGS Astrogeology Science Center: Mercury MESSENGER Global DEM 665 m v2 (K. Becker et al. 2016; NASA/JHU APL/Carnegie Institution of Washington)'; license = $usgs }
}
foreach ($name in $Only) {
    if (-not $sources.Contains($name) -and $name -ne 'relief_excerpts.json') { throw "Unknown source file '$name'" }
}

# Downloads to <file>.part and moves it into place only when the transfer is complete, so an interrupted download
# never reaches the cache path. Windows PowerShell 5.1 can report success when a server closes the connection
# early, so the size is also compared with the Content-Length that the server announces for the file.
function Save-RueDownload([string]$Url, [string]$Path, [int]$TimeoutSec) {
    $part = "$Path.part"
    try {
        $expected = [long]-1
        try {
            $announced = (Invoke-WebRequest -UseBasicParsing -Method Head -Uri $Url -TimeoutSec 120).Headers['Content-Length']
            if ($announced) { $expected = [long]$announced }
            else { Write-Warning "No Content-Length announced for ${Url}: the download's size cannot be checked" }
        }
        catch { Write-Warning "No Content-Length for ${Url} ($($_.Exception.Message)): the download's size cannot be checked" }
        Invoke-WebRequest -UseBasicParsing -Uri $Url -OutFile $part -TimeoutSec $TimeoutSec
        $received = (Get-Item -LiteralPath $part).Length
        if ($expected -ge 0 -and $received -lt $expected) { throw "Incomplete download of ${Url}: $received of $expected bytes" }
        Move-Item -LiteralPath $part -Destination $Path -Force
    }
    finally {
        if (Test-Path -LiteralPath $part) { Remove-Item -LiteralPath $part -Force }
    }
}

$manifestPath = Join-Path $out 'manifest.json'
$manifest = [ordered]@{ generatedBy = 'Tools/Data/fetch_relief_sources.ps1'; cache = 'Raw files are not stored in the repository: re-run this script to download and verify them.'; files = @() }
# The previous run's entries: -UseCache keeps a cached file only if it is the one its entry describes.
$recorded = @{}
if (Test-Path $manifestPath) {
    try { $previous = [IO.File]::ReadAllText($manifestPath) | ConvertFrom-Json }
    catch {
        # -UseCache and -Only depend on the old entries; a full fetch needs none, so it can rebuild a broken manifest.
        if ($UseCache -or $Only.Count -gt 0) { throw "Cannot read $manifestPath ($($_.Exception.Message)): run without -UseCache and -Only to rebuild it" }
        Write-Warning "Cannot read $manifestPath ($($_.Exception.Message)): this full fetch rebuilds it"
        $previous = $null
    }
    if ($null -ne $previous) {
        foreach ($entry in @($previous.files)) { if ($entry.name) { $recorded[[string]$entry.name] = $entry } }
        if ($Only.Count -gt 0) { $manifest.files = @($previous.files | Where-Object { $Only -notcontains $_.name }) }
    }
}
foreach ($name in $sources.Keys) {
    if ($Only.Count -gt 0 -and $Only -notcontains $name) { continue }
    $source = $sources[$name]
    $dir = Join-Path $CacheDir ([IO.Path]::GetFileNameWithoutExtension($name) + [IO.Path]::GetExtension($name).Replace('.', '_')) # one directory per download
    New-Item -ItemType Directory -Force $dir | Out-Null
    $path = Join-Path $dir $name
    $known = $recorded[$name]
    $hash = $null
    if ($UseCache -and (Test-Path -LiteralPath $path)) {
        if ($null -eq $known) { Write-Warning "$name is not in the manifest, so the cached file cannot be checked: fetching it again" }
        elseif ($known.url -ne $source.url -or (Get-Item -LiteralPath $path).Length -ne [long]$known.bytes) {
            Write-Warning "$name in the cache does not match its manifest entry (URL or size; an interrupted download?): fetching it again"
        }
        else {
            $hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
            if ($hash -ne $known.sha256) { Write-Warning "$name in the cache does not match its manifest SHA-256: fetching it again"; $hash = $null }
        }
    }
    if ($hash) {
        Write-Host "CACHED $name (matches the manifest)"
        # The cached file is the one the entry describes, so the entry's retrieval time still holds (and the manifest
        # does not change). PowerShell 7 reads that time back as a date; Windows PowerShell 5.1 as the text written.
        $retrieved = $known.retrievedUtc
        if ($retrieved -is [datetime]) { $retrieved = $retrieved.ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ') }
        if (-not $retrieved) { $retrieved = (Get-Item -LiteralPath $path).LastWriteTimeUtc.ToString('yyyy-MM-ddTHH:mm:ssZ') }
    }
    else {
        Write-Host "GET $name"
        Save-RueDownload -Url $source.url -Path $path -TimeoutSec 3600
        $retrieved = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ')
        $hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
        if ($null -ne $known -and $hash -ne $known.sha256) { Write-Warning "$name differs from the SHA-256 in the previous manifest (the source changed, or the earlier download was incomplete)" }
    }
    $manifest.files += [ordered]@{
        name = $name
        url = $source.url
        credit = $source.credit
        license = $source.license
        retrievedUtc = [string]$retrieved
        sha256 = $hash
        bytes = (Get-Item -LiteralPath $path).Length
        stored = 'local cache only'
    }
    Start-Sleep -Milliseconds 500 # be polite to the services
}

# Datum and unit statements quoted from the sources' own pages (the MOLA label and the GeoTIFF carry theirs).
if ($Only.Count -eq 0 -or $Only -contains 'relief_excerpts.json') {
    $excerpts = [ordered]@{}
    $pages = [ordered]@{
        moonUnits = @{ url = 'https://svs.gsfc.nasa.gov/api/4720'; pattern = 'centered on 0.{1,8}longitude\. Available as either floating-point TIFFs in kilometers, relative to a radius of 1737\.4 km' }
        moonDatum = @{ url = 'https://svs.gsfc.nasa.gov/api/4720'; pattern = 'The reference surface for all LRO data is a sphere of radius 1737\.4 km' }
        mercuryDatum = @{ url = 'https://astrogeology.usgs.gov/search/map/mercury_messenger_global_dem_665m'; pattern = 'smoothed the final DEM relative to a datum radius of 2439\.4 km' }
        mercuryUnits = @{ url = 'https://astrogeology.usgs.gov/search/map/mercury_messenger_global_dem_665m'; pattern = 'Vertical Coordinate System Units Meters' }
    }
    foreach ($key in $pages.Keys) {
        $tmp = Join-Path ([IO.Path]::GetTempPath()) "rue_relief_$key.txt"
        Invoke-WebRequest -UseBasicParsing -Uri $pages[$key].url -OutFile $tmp -TimeoutSec 180
        $text = ((([IO.File]::ReadAllText($tmp, [Text.Encoding]::UTF8) -replace '<[^>]+>', ' ') -replace '\\[rnt]', ' ') -replace '\s+', ' ')
        $match = [regex]::Match($text, $pages[$key].pattern)
        if (-not $match.Success) { throw "Excerpt '$key' not found at $($pages[$key].url)" }
        $excerpts[$key] = [ordered]@{ url = $pages[$key].url; sha256 = (Get-FileHash $tmp -Algorithm SHA256).Hash.ToLowerInvariant(); text = $match.Value.Trim() }
        Remove-Item $tmp
    }
    $excerptFile = Join-Path $out 'relief_excerpts.json'
    [ordered]@{
        retrievedUtc = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ')
        note = 'Short quoted statements of each elevation model''s datum and units, for traceability; the pages themselves are not stored.'
        excerpts = $excerpts
    } | ConvertTo-Json -Depth 5 | Out-File -Encoding utf8 $excerptFile
}
$manifest | ConvertTo-Json -Depth 4 | Out-File -Encoding utf8 $manifestPath
Write-Host "Wrote $manifestPath ($($manifest.files.Count) files)"
