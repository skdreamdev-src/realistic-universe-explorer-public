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
  are sent. -Only <names> refetches single files. -UseCache keeps files already in the cache (hashed
  again; their download time is the file's write time).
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

$manifestPath = Join-Path $out 'manifest.json'
$manifest = [ordered]@{ generatedBy = 'Tools/Data/fetch_relief_sources.ps1'; cache = 'Raw files are not stored in the repository: re-run this script to download and verify them.'; files = @() }
if ($Only.Count -gt 0 -and (Test-Path $manifestPath)) {
    $previous = [IO.File]::ReadAllText($manifestPath) | ConvertFrom-Json
    $manifest.files = @($previous.files | Where-Object { $Only -notcontains $_.name })
}
foreach ($name in $sources.Keys) {
    if ($Only.Count -gt 0 -and $Only -notcontains $name) { continue }
    $source = $sources[$name]
    $dir = Join-Path $CacheDir ([IO.Path]::GetFileNameWithoutExtension($name) + [IO.Path]::GetExtension($name).Replace('.', '_')) # one directory per download
    New-Item -ItemType Directory -Force $dir | Out-Null
    $path = Join-Path $dir $name
    if ($UseCache -and (Test-Path $path)) {
        Write-Host "CACHED $name"
        $retrieved = (Get-Item $path).LastWriteTimeUtc
    }
    else {
        Write-Host "GET $name"
        Invoke-WebRequest -UseBasicParsing -Uri $source.url -OutFile $path -TimeoutSec 3600
        $retrieved = (Get-Date).ToUniversalTime()
    }
    $manifest.files += [ordered]@{
        name = $name
        url = $source.url
        credit = $source.credit
        license = $source.license
        retrievedUtc = $retrieved.ToString('yyyy-MM-ddTHH:mm:ssZ')
        sha256 = (Get-FileHash $path -Algorithm SHA256).Hash.ToLowerInvariant()
        bytes = (Get-Item $path).Length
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
