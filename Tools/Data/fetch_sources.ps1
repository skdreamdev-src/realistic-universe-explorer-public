<#
.SYNOPSIS
  Downloads the raw astronomical source documents used to build the solar-system catalog
  and the validation test vectors. Writes Data/Sources/manifest.json (URL, UTC retrieval
  time, SHA-256, size) so every derived value can be traced back to a retrieved document.

.NOTES
  Only public NASA/JPL/NAIF/NSSDC pages and the JPL Horizons API are contacted. No credentials
  or personal data are sent. Re-running replaces the files and the manifest (new retrieval date).
  Each download goes to Saved\RueDownloads\sources\<file>.part first (git-ignored) and must reach the
  Content-Length the server announces, so a failed or cut-short one leaves the previous file in place.
#>
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$out = Join-Path $root 'Data\Sources'
New-Item -ItemType Directory -Force $out, (Join-Path $out 'horizons') | Out-Null
$partDir = Join-Path $root 'Saved\RueDownloads\sources'
New-Item -ItemType Directory -Force $partDir | Out-Null

$sources = [ordered]@{
    'jpl_ssd_approx_pos.html'   = 'https://ssd.jpl.nasa.gov/planets/approx_pos.html'
    'naif_pck00011.tpc'         = 'https://naif.jpl.nasa.gov/pub/naif/generic_kernels/pck/pck00011.tpc'
    'naif_gm_de440.tpc'         = 'https://naif.jpl.nasa.gov/pub/naif/generic_kernels/pck/gm_de440.tpc'
    'nssdc_moonfact.html'       = 'https://nssdc.gsfc.nasa.gov/planetary/factsheet/moonfact.html'
    'nssdc_satringfact.html'    = 'https://nssdc.gsfc.nasa.gov/planetary/factsheet/satringfact.html'
}

# Horizons: geometric heliocentric state vectors, ecliptic & mean equinox of J2000, TDB.
# Bodies: planet barycentres 1..8 (3 = Earth-Moon barycentre), as used by the JPL approximate
# elements; plus the Moon (301) relative to Earth (399).
$epochsJd = '2433282.5 2451545.0 2461374.5 2469807.5' # 1950-01-01, J2000.0, 2026-11-30, 2050-01-01 (TDB)
$horizonsBodies = [ordered]@{ '1' = '500@10'; '2' = '500@10'; '3' = '500@10'; '4' = '500@10'; '5' = '500@10'; '6' = '500@10'; '7' = '500@10'; '8' = '500@10'; '301' = '500@399' }
foreach ($body in $horizonsBodies.Keys) {
    $query = @(
        "format=text", "COMMAND='$body'", "OBJ_DATA='NO'", "MAKE_EPHEM='YES'", "EPHEM_TYPE='VECTORS'",
        "CENTER='$($horizonsBodies[$body])'", "REF_PLANE='ECLIPTIC'", "REF_SYSTEM='ICRF'", "VEC_TABLE='2'",
        "VEC_CORR='NONE'", "OUT_UNITS='KM-S'", "CSV_FORMAT='YES'", "TIME_TYPE='TDB'", "TLIST_TYPE='JD'",
        ("TLIST='" + [uri]::EscapeDataString($epochsJd) + "'")
    ) -join '&'
    $sources["horizons/body_$body.txt"] = "https://ssd.jpl.nasa.gov/api/horizons.api?$query"
}

# Moon osculating elements (geocentric, ecliptic J2000) every 10 days, 1990-2030: used to fit
# mean lunar elements with linear node/perigee/mean-longitude motion (see the importer).
$moonQuery = @(
    "format=text", "COMMAND='301'", "OBJ_DATA='NO'", "MAKE_EPHEM='YES'", "EPHEM_TYPE='ELEMENTS'",
    "CENTER='500@399'", "REF_PLANE='ECLIPTIC'", "REF_SYSTEM='ICRF'", "OUT_UNITS='KM-S'", "CSV_FORMAT='YES'",
    "TIME_TYPE='TDB'", "START_TIME='1990-01-01'", "STOP_TIME='2030-01-01'", "STEP_SIZE='10 d'"
) -join '&'
$sources['horizons/moon_elements_1990_2030.txt'] = "https://ssd.jpl.nasa.gov/api/horizons.api?$moonQuery"

$manifest = [ordered]@{ generatedBy = 'Tools/Data/fetch_sources.ps1'; files = @() }
foreach ($name in $sources.Keys) {
    $url = $sources[$name]
    $path = Join-Path $out $name
    Write-Host "GET $name"
    # Moved into place only when complete (audit F125): an interrupted transfer never replaces the tracked file, and
    # Windows PowerShell 5.1 reports success when a server closes the connection early, so the size is compared with
    # the response's Content-Length (-PassThru returns the response; these files are small).
    $part = Join-Path $partDir (($name -replace '[\\/]', '_') + '.part')
    try {
        $response = Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $part -TimeoutSec 120 -PassThru
        $announced = $response.Headers['Content-Length']
        $received = (Get-Item -LiteralPath $part).Length
        if ($announced -and $received -lt [long]$announced) { throw "Incomplete download of ${name}: $received of $announced bytes" }
        Move-Item -LiteralPath $part -Destination $path -Force
    }
    finally {
        if (Test-Path -LiteralPath $part) { Remove-Item -LiteralPath $part -Force }
    }
    $item = Get-Item $path
    $manifest.files += [ordered]@{
        file = "Data/Sources/$($name -replace '\\','/')"
        url = $url
        retrievedUtc = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ')
        sha256 = (Get-FileHash $path -Algorithm SHA256).Hash.ToLowerInvariant()
        bytes = $item.Length
    }
    Start-Sleep -Milliseconds 300 # be polite to the APIs
}
$manifestPath = Join-Path $out 'manifest.json'
$manifest | ConvertTo-Json -Depth 4 | Out-File -Encoding utf8 $manifestPath
Write-Host "Wrote $manifestPath ($($manifest.files.Count) files)"
