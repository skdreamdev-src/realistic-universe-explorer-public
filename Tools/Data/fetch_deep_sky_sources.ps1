<#
.SYNOPSIS
  Downloads the raw source documents for the M7 galaxy-scale data: SIMBAD records (ICRS
  coordinates, angular dimensions, published distance measurements with bibcodes) for the real
  galaxies, nebulae and star clusters, and the arXiv abstracts that state the Milky Way
  structural values used by the galaxy profile. Writes Data/Sources/deep_sky/manifest.json
  (URL, UTC retrieval time, SHA-256, size) so every derived value traces back to a document.

.NOTES
  Only public astronomy services are contacted (SIMBAD TAP via the CDS mirror at IDIA, arXiv).
  No credentials or personal data are sent. Re-running replaces the files and the manifest.
  SIMBAD acknowledgement: "This research has made use of the SIMBAD database, CDS, Strasbourg
  Astronomical Observatory, France" (Wenger et al. 2000, A&AS 143, 9).
#>
param(
    [string]$SimbadTap = 'https://simbad.idia.ac.za/simbad/sim-tap/sync'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$out = Join-Path $root 'Data\Sources\deep_sky'
New-Item -ItemType Directory -Force $out | Out-Null

# SIMBAD identifiers of the objects imported by Tools/Data/build_deep_sky_catalog.py.
$identifiers = @('M 31', 'M 33', 'NAME LMC', 'NAME SMC', 'M 51', 'M 104', 'M 87', 'NGC 6822', 'NAME Sgr A*',
    'M 42', 'NGC 3372', 'M 57', 'M 1', 'M 45', 'NGC 5139')
$in = ($identifiers | ForEach-Object { "'" + $_.Replace("'", "''") + "'" }) -join ','

$queries = [ordered]@{
    'simbad_basic.json'    = "SELECT i.id, b.main_id, b.ra, b.dec, b.coo_bibcode, b.otype, b.galdim_majaxis, b.galdim_minaxis, b.galdim_angle, b.galdim_bibcode FROM basic AS b JOIN ident AS i ON i.oidref = b.oid WHERE i.id IN ($in)"
    'simbad_distance.json' = "SELECT i.id, d.dist, d.unit, d.plus_err, d.minus_err, d.qual, d.method, d.bibcode FROM mesDistance AS d JOIN ident AS i ON i.oidref = d.oidref WHERE i.id IN ($in)"
    'simbad_flux.json'     = "SELECT i.id, f.filter, f.flux, f.flux_err, f.bibcode FROM flux AS f JOIN ident AS i ON i.oidref = f.oidref WHERE i.id IN ($in) AND f.filter IN ('V', 'B')"
}
$sources = [ordered]@{}
foreach ($name in $queries.Keys) {
    $sources[$name] = $SimbadTap + '?REQUEST=doQuery&LANG=ADQL&FORMAT=json&QUERY=' + [uri]::EscapeDataString($queries[$name])
}
# Milky Way structure: Galactic-centre distance (GRAVITY 2019), solar height (Bennett & Bovy 2019),
# disc parameters (Bland-Hawthorn & Gerhard 2016 review).
$sources['arxiv_1904.05721_gravity2019.html'] = 'https://arxiv.org/abs/1904.05721'
$sources['arxiv_1809.03507_bennett_bovy2019.html'] = 'https://arxiv.org/abs/1809.03507'
$sources['arxiv_1602.07702_bland-hawthorn_gerhard2016.html'] = 'https://arxiv.org/abs/1602.07702'
# Local density of stellar systems: the Gaia-era 10 pc census (Reyle et al. 2021).
$sources['arxiv_2104.14972_reyle2021.html'] = 'https://arxiv.org/abs/2104.14972'

$manifest = [ordered]@{ generatedBy = 'Tools/Data/fetch_deep_sky_sources.ps1'; identifiers = $identifiers; files = @() }
foreach ($name in $sources.Keys) {
    $url = $sources[$name]
    $path = Join-Path $out $name
    Write-Host "GET $name"
    Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $path -TimeoutSec 180
    $item = Get-Item $path
    $manifest.files += [ordered]@{
        file = "Data/Sources/deep_sky/$name"
        url = $url
        retrievedUtc = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ')
        sha256 = (Get-FileHash $path -Algorithm SHA256).Hash.ToLowerInvariant()
        bytes = $item.Length
    }
    Start-Sleep -Milliseconds 500 # be polite to the services
}

# The review's parameter values are in its full text, which may not be redistributed. The text is
# fetched to a temporary file only; the repository keeps its URL, SHA-256 and short quoted excerpts.
$fullTextUrl = 'https://ar5iv.labs.arxiv.org/html/1602.07702'
$tmp = Join-Path ([IO.Path]::GetTempPath()) 'rue_bhg2016_fulltext.html'
Write-Host "GET (excerpts only) $fullTextUrl"
Invoke-WebRequest -UseBasicParsing -Uri $fullTextUrl -OutFile $tmp -TimeoutSec 180
$text = ([IO.File]::ReadAllText($tmp, [Text.Encoding]::UTF8) -replace '<[^>]+>', ' ') -replace '\s+', ' '
# The plus-minus sign is built from its code point: Windows PowerShell reads scripts as ANSI.
$pm = [string][char]0x00B1
$patterns = [ordered]@{
    thinDiskScaleLength   = "2\.6 $pm 0\.5 [^,]*kpc, thin disk radial scalelength"
    thinDiskScaleHeight   = "300 $pm 50 [^,]*pc, thin disk vertical scalelength at R"
    thickDiskScaleHeight  = "900 $pm 180 [^,]*pc, thick disk vertical scalelength at R"
    thickDiskScaleLength  = "2\.0 $pm 0\.2 [^,]*kpc, thick disk radial scalelength"
    thickDiskLocalDensity = "4 % $pm 2 % [^,]*, thick / thin disk local density ratio"
    bulgeMassFraction     = "= 0\.3 $pm 0\.06"
    longBarHalfLength     = "5\.0 $pm 0\.2 [^,]*kpc[^,]* , bar half-length"
    longBarAngle          = '33\^\{\\circ\} , long bar angle'
    barNearSide           = 'The near side of the b/p bulge has its major axis in the first Galactic quadrant'
}
$excerpts = [ordered]@{}
foreach ($key in $patterns.Keys) {
    $match = [regex]::Match($text, '.{0,80}' + $patterns[$key] + '.{0,40}')
    if (-not $match.Success) { throw "Excerpt '$key' not found in $fullTextUrl; check the source before relying on the profile." }
    $excerpts[$key] = $match.Value.Trim()
}
$excerptFile = Join-Path $out 'bhg2016_excerpts.json'
[ordered]@{
    source = 'Bland-Hawthorn J., Gerhard O. (2016), ARA&A 54, 529: The Galaxy in Context (arXiv:1602.07702)'
    url = $fullTextUrl
    retrievedUtc = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ')
    fullTextSha256 = (Get-FileHash $tmp -Algorithm SHA256).Hash.ToLowerInvariant()
    note = 'Short quoted excerpts for traceability; the full text is not stored in the repository.'
    excerpts = $excerpts
} | ConvertTo-Json -Depth 4 | Out-File -Encoding utf8 $excerptFile
Remove-Item $tmp
$manifest.files += [ordered]@{
    file = 'Data/Sources/deep_sky/bhg2016_excerpts.json'
    url = $fullTextUrl
    retrievedUtc = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ')
    sha256 = (Get-FileHash $excerptFile -Algorithm SHA256).Hash.ToLowerInvariant()
    bytes = (Get-Item $excerptFile).Length
}

$manifestPath = Join-Path $out 'manifest.json'
$manifest | ConvertTo-Json -Depth 4 | Out-File -Encoding utf8 $manifestPath
Write-Host "Wrote $manifestPath ($($manifest.files.Count) files)"
