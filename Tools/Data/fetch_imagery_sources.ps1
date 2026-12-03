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
  credentials or personal data are sent. -Only <names> refetches single files. -UseCache keeps a file
  already in the cache only if it matches its entry in the existing manifest (URL, size and SHA-256),
  and keeps that entry's retrieval time; any other cached file, e.g. one left by an interrupted
  download, is fetched again. Downloads go to <file>.part and are moved into place only when complete,
  and no shorter than the Content-Length the server announces (a warning says when none is announced).
  A manifest that cannot be read stops -UseCache and -Only; a full fetch without them rebuilds it.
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
$manifest = [ordered]@{ generatedBy = 'Tools/Data/fetch_imagery_sources.ps1'; cache = 'Raw files are not stored in the repository: re-run this script to download and verify them.'; files = @() }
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
    $dir = Join-Path $CacheDir ([IO.Path]::GetFileNameWithoutExtension($name)) # one directory per download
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
        Save-RueDownload -Url $source.url -Path $path -TimeoutSec 1800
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
