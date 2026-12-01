<#
.SYNOPSIS
  Downloads the public-domain global surface maps used for planetary imagery (M12) into a local
  cache and writes Data/Sources/imagery/manifest.json (URL, UTC retrieval time, SHA-256, size,
  licence) and the short quoted excerpts that state each map's projection.

.NOTES
  Sources (all public domain, credit requested):
    Earth    NASA Goddard SVS 2915, "Blue Marble" (2002) east and west hemispheres, and the 2048 global map
    Moon     NASA Goddard SVS 4720, CGI Moon Kit: LRO LROC WAC colour map with polar fill, 4096 x 2048
    Mars     USGS Astrogeology: Mars Viking global colour mosaic, 925 m/pixel (GeoTIFF, ~800 MB)
    Mercury  USGS Astrogeology: Mercury MESSENGER MDIS basemap MD3 colour mosaic, 665 m/pixel (GeoTIFF, ~800 MB)
    Jupiter  NASA/JPL/Space Science Institute: PIA07782, Cassini's best map of Jupiter (cylindrical)
  The raw files are large and freely re-downloadable, so they are kept in a cache outside the
  repository (default %LOCALAPPDATA%\RueImagery); the repository keeps their hashes and the
  derived maps written by Tools/Data/build_imagery.py. Only public services are contacted; no
  credentials or personal data are sent. -Only <names> refetches single files. -UseCache keeps files
  already in the cache (hashed again; their download time is the file's write time).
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
$out = Join-Path $root 'Data\Sources\imagery'
New-Item -ItemType Directory -Force $out, $CacheDir | Out-Null

$nasa = 'NASA imagery, public domain (NASA media usage guidelines); credit the source named here.'
$usgs = 'USGS Astrogeology Science Center product, public domain (use constraints: none); credit USGS and the mission.'
$sources = [ordered]@{
    'earth_bluemarble2002_west_4096.png' = @{ url = 'https://svs.gsfc.nasa.gov/vis/a000000/a002900/a002915/bluemarble-west-4096.png'; credit = 'NASA Goddard Space Flight Center Scientific Visualization Studio (SVS 2915), Blue Marble 2002 (R. Stockli, MODIS)'; license = $nasa }
    'earth_bluemarble2002_east_4096.png' = @{ url = 'https://svs.gsfc.nasa.gov/vis/a000000/a002900/a002915/bluemarble-east-4096.png'; credit = 'NASA Goddard Space Flight Center Scientific Visualization Studio (SVS 2915), Blue Marble 2002 (R. Stockli, MODIS)'; license = $nasa }
    'earth_bluemarble2002_global_2048.png' = @{ url = 'https://svs.gsfc.nasa.gov/vis/a000000/a002900/a002915/bluemarble-2048.png'; credit = 'NASA Goddard Space Flight Center Scientific Visualization Studio (SVS 2915), Blue Marble 2002'; license = $nasa }
    'moon_lroc_color_poles_4k.tif' = @{ url = 'https://svs.gsfc.nasa.gov/vis/a000000/a004700/a004720/lroc_color_poles_4k.tif'; credit = 'NASA Goddard SVS 4720, CGI Moon Kit (E. Wright); LRO LROC WAC Hapke-normalized mosaic (NASA/GSFC/Arizona State University)'; license = $nasa }
    'mars_viking_clrmosaic_global_925m.tif' = @{ url = 'https://planetarymaps.usgs.gov/mosaic/Mars_Viking_ClrMosaic_global_925m.tif'; credit = 'USGS Astrogeology Science Center: Mars Viking Global Color Mosaic 925 m (NASA Viking Orbiter)'; license = $usgs }
    'mercury_messenger_mdis_md3color_665m.tif' = @{ url = 'https://planetarymaps.usgs.gov/mosaic/Mercury_MESSENGER_MDIS_Basemap_MD3Color_Mosaic_Global_665m.tif'; credit = 'USGS Astrogeology Science Center: Mercury MESSENGER MDIS Basemap MD3 Color Global Mosaic 665 m (NASA/JHU APL/Carnegie Institution of Washington)'; license = $usgs }
    'jupiter_cassini_pia07782.jpg' = @{ url = 'https://assets.science.nasa.gov/content/dam/science/psd/photojournal/pia/pia07/pia07782/PIA07782.jpg'; credit = "PIA07782, Cassini's Best Maps of Jupiter (Cylindrical Map), NASA/JPL/Space Science Institute"; license = $nasa }
}
foreach ($name in $Only) {
    if (-not $sources.Contains($name) -and $name -ne 'imagery_excerpts.json') { throw "Unknown source file '$name'" }
}

$manifestPath = Join-Path $out 'manifest.json'
$manifest = [ordered]@{ generatedBy = 'Tools/Data/fetch_imagery_sources.ps1'; cache = 'Raw files are not stored in the repository: re-run this script to download and verify them.'; files = @() }
if ($Only.Count -gt 0 -and (Test-Path $manifestPath)) {
    $previous = [IO.File]::ReadAllText($manifestPath) | ConvertFrom-Json
    $manifest.files = @($previous.files | Where-Object { $Only -notcontains $_.name })
}
foreach ($name in $sources.Keys) {
    if ($Only.Count -gt 0 -and $Only -notcontains $name) { continue }
    $source = $sources[$name]
    $dir = Join-Path $CacheDir ([IO.Path]::GetFileNameWithoutExtension($name)) # one directory per download
    New-Item -ItemType Directory -Force $dir | Out-Null
    $path = Join-Path $dir $name
    if ($UseCache -and (Test-Path $path)) {
        Write-Host "CACHED $name"
        $retrieved = (Get-Item $path).LastWriteTimeUtc
    }
    else {
        Write-Host "GET $name"
        Invoke-WebRequest -UseBasicParsing -Uri $source.url -OutFile $path -TimeoutSec 1800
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

# Projection statements quoted from the sources' own pages (the GeoTIFFs carry theirs in their tags).
if ($Only.Count -eq 0 -or $Only -contains 'imagery_excerpts.json') {
    $excerpts = [ordered]@{}
    $pages = [ordered]@{
        moonProjection = @{ url = 'https://svs.gsfc.nasa.gov/api/4720'; pattern = 'The map is centered on 0.{1,8}longitude[^."]*' }
        earthDescription = @{ url = 'https://svs.gsfc.nasa.gov/api/2915'; pattern = 'seamless, true-color mosaic of every square kilometer[^."]*' }
        jupiterProjection = @{ url = 'https://science.nasa.gov/photojournal/cassinis-best-maps-of-jupiter-cylindrical-map/'; pattern = 'Pixels in the rectangular map cover equal increments of planetocentric latitude[^.]*' }
    }
    foreach ($key in $pages.Keys) {
        $tmp = Join-Path ([IO.Path]::GetTempPath()) "rue_imagery_$key.txt"
        Invoke-WebRequest -UseBasicParsing -Uri $pages[$key].url -OutFile $tmp -TimeoutSec 180
        $text = ([IO.File]::ReadAllText($tmp, [Text.Encoding]::UTF8) -replace '<[^>]+>', ' ') -replace '\s+', ' '
        $match = [regex]::Match($text, $pages[$key].pattern)
        if (-not $match.Success) { throw "Excerpt '$key' not found at $($pages[$key].url)" }
        $excerpts[$key] = [ordered]@{ url = $pages[$key].url; sha256 = (Get-FileHash $tmp -Algorithm SHA256).Hash.ToLowerInvariant(); text = $match.Value.Trim() }
        Remove-Item $tmp
    }
    $excerptFile = Join-Path $out 'imagery_excerpts.json'
    [ordered]@{
        retrievedUtc = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ')
        note = 'Short quoted statements of each map projection, for traceability; the pages themselves are not stored.'
        excerpts = $excerpts
    } | ConvertTo-Json -Depth 5 | Out-File -Encoding utf8 $excerptFile
}
$manifest | ConvertTo-Json -Depth 4 | Out-File -Encoding utf8 $manifestPath
Write-Host "Wrote $manifestPath ($($manifest.files.Count) files)"
