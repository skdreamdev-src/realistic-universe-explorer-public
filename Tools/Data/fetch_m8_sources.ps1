<#
.SYNOPSIS
  Downloads the raw source documents for M8 (advanced simulation) into Data/Sources/m8 and writes
  a manifest (URL, UTC retrieval time, SHA-256, size):
  - IERS leap-second table (UTC <-> TAI), for the UTC display;
  - NSSDC planetary fact sheet (mean temperatures: the "Avg Temp" data row);
  - NASA/GSFC eclipse catalogue tables 2021-2030 (F. Espenak), as test vectors for the eclipse finder;
  - NASA/GSFC Five Millennium Catalog of Solar Eclipses 2001-2100 (Espenak & Meeus), for the greatest-eclipse
    point, gamma, path width and central duration (M10 eclipse paths);
  - Hipparcos main catalogue (ESA 1997, VizieR I/239) stars brighter than V = 6.5, for the real night sky
    (with proper motions since M10);
  - SIMBAD (CDS) J2000 ICRS positions of six high-proper-motion bright stars: independent test vectors
    for the proper-motion propagation (M10);
  - IAU Catalog of Star Names (WGSN, compiled by E. Mamajek), to name the bright stars;
  - JPL Horizons geocentric Moon state vectors, daily 1950-2050 (four 25-year requests), for the
    tabulated lunar ephemeris used by the eclipse finder and the Moon's placement.

  -Only <names> fetches just those files and keeps the other manifest entries.

.NOTES
  Only public astronomy services are contacted; no credentials or personal data are sent. VizieR is
  queried through the CfA mirror (the main CDS host did not answer). Re-running replaces the files;
  each download goes to Saved\RueDownloads\m8\<file>.part first (git-ignored) and must reach the
  Content-Length the server announces, so a failed or cut-short one leaves the previous file in place.
#>
param(
    [string]$VizierHost = 'https://vizier.cfa.harvard.edu',
    # The CDS host answers 404 for sim-tap; this SIMBAD mirror serves the same TAP service.
    [string]$SimbadTap = 'https://simbad.idia.ac.za/simbad/sim-tap',
    [string[]]$Only = @()
)
$ErrorActionPreference = 'Stop'
# 'powershell -File' passes '-Only a,b' as one string: split it.
$Only = @($Only | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$out = Join-Path $root 'Data\Sources\m8'
# Partial downloads stay in the git-ignored Saved\, so one left by a killed run is never committed with the sources.
$partDir = Join-Path $root 'Saved\RueDownloads\m8'
New-Item -ItemType Directory -Force $out, $partDir | Out-Null

$hipparcosUrl = "$VizierHost/viz-bin/asu-tsv?-source=I/239/hip_main&-out=HIP,RAICRS,DEICRS,Vmag,Plx,e_Plx,B-V,pmRA,pmDE&Vmag=%3C6.5&-out.max=unlimited"
$sources = [ordered]@{}
$sources['iers_leap_second.dat'] = 'https://hpiers.obspm.fr/iers/bul/bulc/Leap_Second.dat'
$sources['nssdc_planetary_factsheet.html'] = 'https://nssdc.gsfc.nasa.gov/planetary/factsheet/'
$sources['nasa_solar_eclipses_2021_2030.html'] = 'https://eclipse.gsfc.nasa.gov/SEdecade/SEdecade2021.html'
$sources['nasa_lunar_eclipses_2021_2030.html'] = 'https://eclipse.gsfc.nasa.gov/LEdecade/LEdecade2021.html'
# M10: Five Millennium Canon catalogue 2001-2100 (Espenak & Meeus): greatest-eclipse latitude, longitude, gamma, path width, central duration.
$sources['nasa_solar_eclipse_catalog_2001_2100.html'] = 'https://eclipse.gsfc.nasa.gov/SEcat5/SE2001-2100.html'
$sources['hipparcos_v6.5.tsv'] = $hipparcosUrl
$sources['iau_csn.txt'] = 'https://www.pas.rochester.edu/~emamajek/WGSN/IAU-CSN.txt'
# M10: Arcturus, 61 Cyg A, Groombridge 1830, eps Ind, omi02 Eri, mu Cas (SIMBAD basic.ra/dec: ICRS, epoch J2000).
$simbadQuery = "SELECT i.id, b.main_id, b.ra, b.dec, b.pmra, b.pmdec, b.coo_bibcode FROM basic AS b JOIN ident AS i ON i.oidref = b.oid " +
    "WHERE i.id IN ('HIP 69673', 'HIP 104214', 'HIP 57939', 'HIP 108870', 'HIP 19849', 'HIP 5336') ORDER BY id"
$sources['simbad_high_pm_j2000.tsv'] = "$SimbadTap/sync?REQUEST=doQuery&LANG=ADQL&FORMAT=tsv&QUERY=$([uri]::EscapeDataString($simbadQuery))"

# Moon (301) relative to Earth (399): geometric states, ecliptic & mean equinox of J2000, TDB, daily.
foreach ($span in @(@('1950-01-01', '1975-01-01'), @('1975-01-01', '2000-01-01'), @('2000-01-01', '2025-01-01'), @('2025-01-01', '2050-01-01'))) {
    $query = @(
        "format=text", "COMMAND='301'", "OBJ_DATA='NO'", "MAKE_EPHEM='YES'", "EPHEM_TYPE='VECTORS'",
        "CENTER='500@399'", "REF_PLANE='ECLIPTIC'", "REF_SYSTEM='ICRF'", "VEC_TABLE='2'",
        "VEC_CORR='NONE'", "OUT_UNITS='KM-S'", "CSV_FORMAT='YES'", "TIME_TYPE='TDB'",
        "START_TIME='$($span[0])'", "STOP_TIME='$($span[1])'", "STEP_SIZE='1 d'"
    ) -join '&'
    $sources["horizons_moon_$($span[0].Substring(0, 4))_$($span[1].Substring(0, 4)).txt"] = "https://ssd.jpl.nasa.gov/api/horizons.api?$query"
}

$manifestPath = Join-Path $out 'manifest.json'
$manifest = [ordered]@{ generatedBy = 'Tools/Data/fetch_m8_sources.ps1'; files = @() }
if ($Only.Count -gt 0 -and (Test-Path $manifestPath)) {
    $previous = [IO.File]::ReadAllText($manifestPath) | ConvertFrom-Json
    $manifest.files = @($previous.files | Where-Object { $Only -notcontains ($_.file -replace '^Data/Sources/m8/', '') })
}
foreach ($name in $sources.Keys) {
    if ($Only.Count -gt 0 -and $Only -notcontains $name) { continue }
    $url = $sources[$name]
    $path = Join-Path $out $name
    Write-Host "GET $name"
    # Downloaded to Saved\RueDownloads\m8\<file>.part and moved into place only when complete: an interrupted transfer
    # never replaces the tracked file, whose SHA-256 the manifest still records (and leaves no .part behind). Windows
    # PowerShell 5.1 reports success when a server closes the connection early, so the size is compared with the
    # response's Content-Length (-PassThru returns the response; these files are small).
    $part = Join-Path $partDir "$name.part"
    try {
        $response = Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $part -TimeoutSec 300 -PassThru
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
        file = "Data/Sources/m8/$name"
        url = $url
        retrievedUtc = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ')
        sha256 = (Get-FileHash $path -Algorithm SHA256).Hash.ToLowerInvariant()
        bytes = $item.Length
    }
    Start-Sleep -Milliseconds 500 # be polite to the services
}
$manifest | ConvertTo-Json -Depth 4 | Out-File -Encoding utf8 $manifestPath
Write-Host "Wrote $manifestPath ($($manifest.files.Count) files)"
