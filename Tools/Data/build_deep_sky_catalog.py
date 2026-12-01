"""Builds the M7 galaxy-scale data from retrieved source documents only (run: python -I).

Inputs (Data/Sources/deep_sky/, fetched by Tools/Data/fetch_deep_sky_sources.ps1):
  simbad_basic.json, simbad_distance.json, simbad_flux.json  SIMBAD TAP responses
  arxiv_*.html                                               abstracts stating R0, z_sun, the 10 pc census
  bhg2016_excerpts.json                                      quoted excerpts of Bland-Hawthorn & Gerhard (2016)
  arxiv_1805.12590_hollands2018.html                         abstract stating the local white-dwarf density (M11)
  arxiv_0706.3894_kalirai2008.html                           abstract with the low-mass initial-final mass point (M11)
  montreal_wd_cooling_mass_0.60.txt                          Montreal 0.60 Msun white-dwarf cooling table (M11)
  manifest.json                                              URL, retrieval time and SHA-256 of each file
Also (M11): Data/Sources/m8/hipparcos_v6.5.tsv, checked against Data/Sources/m8/manifest.json, for the
local red-giant luminosity function.

Outputs:
  Content/Data/Catalogs/deep_sky.json                        schema-v2 catalog with astrometry/photometry/morphology blocks
  Content/Data/Profiles/rue.profile.galaxy.milkyway.json     Milky Way model parameters for the galaxy generator
  Data/Reports/deep_sky_import_report.md                     what was selected and why

Every value is parsed from a source file; nothing is typed in by hand except the selection rules
below (which object, which published distance) and illustrative presentation choices, which are
classified "fictional" or "approximate". The script fails if a selected value is missing.
"""

import hashlib
import html
import json
import math
import re
import sys
from pathlib import Path

GENERATOR = "Tools/Data/build_deep_sky_catalog.py"
VERSION = "1.2.0"  # 1.1.0 (M8): realSkyLimitingMagnitude; 1.2.0 (M11): evolved-star populations (evolvedStars)

ROOT = Path(__file__).resolve().parents[2]
SOURCES = ROOT / "Data" / "Sources" / "deep_sky"
M8_SOURCES = ROOT / "Data" / "Sources" / "m8"
CATALOG_OUT = ROOT / "Content" / "Data" / "Catalogs" / "deep_sky.json"
PROFILE_OUT = ROOT / "Content" / "Data" / "Profiles" / "rue.profile.galaxy.milkyway.json"
REPORT_OUT = ROOT / "Data" / "Reports" / "deep_sky_import_report.md"

# IAU 2015 Resolution B2: 1 pc = 648000/pi au, 1 au = 149597870700 m (exact).
PARSEC_M = 648000.0 / math.pi * 149597870700.0
ARCMIN_RAD = math.pi / (180.0 * 60.0)
DEG_RAD = math.pi / 180.0
UNIT_PC = {"pc": 1.0, "kpc": 1.0e3, "Mpc": 1.0e6}

SIMBAD_URL = "https://simbad.cds.unistra.fr/simbad/ (TAP queried through the CDS mirror simbad.idia.ac.za)"
SIMBAD_LICENSE = ("SIMBAD database, CDS, Strasbourg Astronomical Observatory, France (Wenger et al. 2000, A&AS 143, 9): "
                  "free use with this acknowledgement. Values are factual measurements credited to the cited publications.")

# Selection rules (the only hand-chosen inputs). distance: the SIMBAD mesDistance entry (bibcode) used,
# preferring geometric/primary-indicator measurements with stated uncertainties. vmag: whether the
# SIMBAD V flux describes the whole object (False for M57, whose V entry is its central star).
OBJECTS = [
    dict(id="m31", simbad="M  31", name="Andromeda Galaxy (M31)", type="galaxy", model="spiral",
         distance="2021ApJ...920...84L", vmag=True, tags=["galaxy", "spiral", "local-group", "messier"]),
    dict(id="m33", simbad="M  33", name="Triangulum Galaxy (M33)", type="galaxy", model="spiral",
         distance="2023ApJ...951..118B", vmag=True, tags=["galaxy", "spiral", "local-group", "messier"]),
    dict(id="lmc", simbad="NAME LMC", name="Large Magellanic Cloud", type="galaxy", model="irregular",
         distance="2010ApJ...715..277B", vmag=True, tags=["galaxy", "irregular", "local-group", "satellite"]),
    dict(id="smc", simbad="NAME SMC", name="Small Magellanic Cloud", type="galaxy", model="irregular",
         distance="2005MNRAS.357..304H", vmag=True, tags=["galaxy", "irregular", "local-group", "satellite"]),
    dict(id="ngc6822", simbad="NGC  6822", name="Barnard's Galaxy (NGC 6822)", type="galaxy", model="irregular",
         distance="2010ApJ...715..277B", vmag=True, tags=["galaxy", "irregular", "local-group"]),
    dict(id="m51", simbad="M  51", name="Whirlpool Galaxy (M51)", type="galaxy", model="spiral",
         distance="2010ApJS..190..233M", vmag=True, tags=["galaxy", "spiral", "messier"]),
    dict(id="m104", simbad="M 104", name="Sombrero Galaxy (M104)", type="galaxy", model="lenticular",
         distance="2025ApJ...978...77B", vmag=True, tags=["galaxy", "lenticular", "messier"]),
    dict(id="m87", simbad="M  87", name="Virgo A (M87)", type="galaxy", model="elliptical",
         distance="2013AJ....146...86T", vmag=True, tags=["galaxy", "elliptical", "virgo-cluster", "messier"]),
    dict(id="m42", simbad="M  42", name="Orion Nebula (M42)", type="nebula", model="emission-nebula",
         distance="2020A&A...633A..51Z", vmag=False, tags=["nebula", "emission", "h-ii", "messier"]),
    dict(id="ngc3372", simbad="NGC  3372", name="Carina Nebula (NGC 3372)", type="nebula", model="emission-nebula",
         distance="2019ApJ...870...32K", vmag=False, tags=["nebula", "emission", "h-ii"]),
    dict(id="m57", simbad="M  57", name="Ring Nebula (M57)", type="nebula", model="planetary-nebula",
         distance="2020yCat.1350....0G", vmag=False, tags=["nebula", "planetary", "messier"]),
    dict(id="m1", simbad="M   1", name="Crab Nebula (M1)", type="nebula", model="supernova-remnant",
         distance="1973PASP...85..579T", vmag=False, tags=["nebula", "supernova-remnant", "messier"]),
    dict(id="m45", simbad="Cl Melotte   22", query="M  45", name="Pleiades (M45)", type="cluster", model="open-cluster",
         distance="2021MNRAS.504..356D", vmag=False, tags=["cluster", "open-cluster", "messier"]),
    dict(id="ngc5139", simbad="NGC  5139", name="Omega Centauri (NGC 5139)", type="cluster", model="globular-cluster",
         distance="2015ApJ...812..149W", vmag=False, tags=["cluster", "globular-cluster"]),
]

# Objects without a SIMBAD angular size get an illustrative visual radius (classified fictional).
ILLUSTRATIVE_RADIUS_PC = {"ngc3372": 40.0}
# Absolute V magnitude of the Sun (Willmer 2018, ApJS 236, 47: 4.81; 4.83 is the common rounded value).
SUN_ABSOLUTE_V = 4.81

# Hipparcos ICRS -> Galactic rotation (ESA 1997, The Hipparcos Catalogue Vol. 1, Sect. 1.5.3, eq. 1.5.11).
ICRS_TO_GALACTIC = [
    [-0.0548755604162154, -0.8734370902348850, -0.4838350155487132],
    [0.4941094278755837, -0.4448296299600112, 0.7469822444972189],
    [-0.8676661490190047, -0.1980763734312015, 0.4559837761750669],
]


# --- M11: evolved-star populations ------------------------------------------------------------------
# Torres (2010, AJ 140, 1158, arXiv:1008.3913), Tables 1 and 2: Flower's (1996) relations as corrected
# and reprinted there. log Teff from B-V for main-sequence stars, subgiants and giants; BC_V from log Teff
# in three ranges. On this scale BC_V(Sun) = -0.08 (Torres 2010, Sect. 3).
TORRES_LOGTEFF_FROM_BV = [3.979145106714099, -0.654992268598245, 1.740690042385095, -4.608815154057166,
                          6.792599779944473, -5.396909891322525, 2.192970376522490, -0.359495739295671]
TORRES_BCV = [
    (None, 3.70, [-0.190537291496456e+05, 0.155144866764412e+05, -0.421278819301717e+04, 0.381476328422343e+03]),
    (3.70, 3.90, [-0.370510203809015e+05, 0.385672629965804e+05, -0.150651486316025e+05, 0.261724637119416e+04,
                  -0.170623810323864e+03]),
    (3.90, None, [-0.118115450538963e+06, 0.137145973583929e+06, -0.636233812100225e+05, 0.147412923562646e+05,
                  -0.170587278406872e+04, 0.788731721804990e+02]),
]
SUN_TEFF_K = 5772.0          # IAU 2015 Resolution B3 nominal solar effective temperature
IAU_SUN_MBOL = 4.74          # IAU 2015 Resolution B2 nominal solar bolometric absolute magnitude
SOLAR_MASS_GM = 1.3271244e20  # IAU 2015 B3 nominal solar mass parameter (m^3 s^-2)
SOLAR_RADIUS_M = 6.957e8      # IAU 2015 B3 nominal solar radius
G_SI = 6.67430e-11            # CODATA 2018

# Red-giant selection from the Hipparcos stars brighter than V = 6.5 (the only hand-chosen inputs): red
# (B-V >= 0.75) and luminous (M_V <= 2.5), so the main sequence (M_V ~ 5.5 at B-V 0.75) is far below; B-V
# above 1.8 leaves the colour calibration's range. Within 100 pc the catalogue is complete for these stars
# up to the distance where they reach V = 6.5, which the 1/V_max estimator uses; extinction is neglected.
HIPPARCOS_LIMIT_V = 6.5
GIANT_MIN_BV, GIANT_MAX_BV = 0.75, 1.80
GIANT_MAX_ABS_V = 2.5
GIANT_MAX_DISTANCE_PC = 100.0
GIANT_MAX_PARALLAX_REL_ERROR = 0.2
GIANT_BIN_DEX = 0.25


def m8_file(name):
    """Bytes of a Data/Sources/m8 file after checking it against that folder's manifest."""
    manifest = json.loads((M8_SOURCES / "manifest.json").read_text(encoding="utf-8-sig"))
    entry = next((e for e in manifest["files"] if Path(e["file"]).name == name), None)
    if entry is None:
        fail(f"{name} is not in Data/Sources/m8/manifest.json")
    data = (M8_SOURCES / name).read_bytes()
    if hashlib.sha256(data).hexdigest() != entry["sha256"]:
        fail(f"Data/Sources/m8/{name} does not match its manifest SHA-256 (re-run Tools/Data/fetch_m8_sources.ps1)")
    return data, entry


def polynomial(coefficients, x):
    return sum(c * x ** i for i, c in enumerate(coefficients))


def log_teff_from_bv(bv):
    return polynomial(TORRES_LOGTEFF_FROM_BV, bv)


def bolometric_correction_v(log_teff):
    for lo, hi, coefficients in TORRES_BCV:
        if (lo is None or log_teff >= lo) and (hi is None or log_teff < hi):
            return polynomial(coefficients, log_teff)
    fail(f"no BC_V range for log Teff {log_teff}")


def effective_volume_pc3(radius_pc, sun_height_pc, scale_height_pc):
    """Volume of a sphere round the Sun weighted by the thin disc's vertical density relative to the Sun's."""
    shells = 400
    total = 0.0
    for i in range(shells):
        z = -radius_pc + (i + 0.5) * 2.0 * radius_pc / shells
        area = math.pi * (radius_pc * radius_pc - z * z)
        total += area * math.exp(-(abs(sun_height_pc + z) - abs(sun_height_pc)) / scale_height_pc) * 2.0 * radius_pc / shells
    return total


def derive_giant_luminosity_function(sun_height_pc, scale_height_pc):
    """Local red-giant number density per 0.25 dex of luminosity from Hipparcos (1/V_max, effective volumes)."""
    data, entry = m8_file("hipparcos_v6.5.tsv")
    rows = []
    for line in data.decode("utf-8").splitlines():
        parts = line.split("\t")
        if line.startswith("#") or len(parts) < 7 or not parts[0].strip().isdigit():
            continue
        try:
            vmag, plx, eplx, bv = (float(parts[i]) for i in (3, 4, 5, 6))
        except ValueError:
            continue  # no V, parallax or colour
        rows.append((vmag, plx, eplx, bv))
    sun_mbol = SUN_ABSOLUTE_V + bolometric_correction_v(math.log10(SUN_TEFF_K))
    stats = {"rows": len(rows), "naked_eye_with_parallax": 0, "naked_eye_giants": 0, "selected": 0, "too_red": 0}
    bins = {}
    density = 0.0
    for vmag, plx, eplx, bv in rows:
        if plx <= 0.0:
            continue
        distance = 1000.0 / plx
        abs_v = vmag - 5.0 * math.log10(distance / 10.0)
        stats["naked_eye_with_parallax"] += 1
        if bv < GIANT_MIN_BV or abs_v > GIANT_MAX_ABS_V:
            continue
        stats["naked_eye_giants"] += 1
        if distance > GIANT_MAX_DISTANCE_PC or eplx / plx > GIANT_MAX_PARALLAX_REL_ERROR:
            continue
        if bv > GIANT_MAX_BV:
            stats["too_red"] += 1
            continue
        stats["selected"] += 1
        log_teff = log_teff_from_bv(bv)
        mbol = abs_v + bolometric_correction_v(log_teff)
        log_l = -0.4 * (mbol - sun_mbol)
        d_max = min(GIANT_MAX_DISTANCE_PC, 10.0 ** ((HIPPARCOS_LIMIT_V - abs_v + 5.0) / 5.0))
        weight = 1.0 / effective_volume_pc3(d_max, sun_height_pc, scale_height_pc)
        density += weight
        index = math.floor(log_l / GIANT_BIN_DEX + 1e-9)
        bins.setdefault(index, []).append((weight, log_teff))
    if stats["selected"] < 100:
        fail(f"only {stats['selected']} giants selected from Hipparcos")
    out = []
    for index in sorted(bins):
        members = bins[index]
        mean = sum(lt for _, lt in members) / len(members)
        sigma = math.sqrt(sum((lt - mean) ** 2 for _, lt in members) / len(members))
        out.append({
            "index": index,
            "logLuminosityMinSolar": round(index * GIANT_BIN_DEX, 6),
            "logLuminosityMaxSolar": round((index + 1) * GIANT_BIN_DEX, 6),
            "densityPerPc3": sum(w for w, _ in members),
            "stars": len(members),
            "logTemperatureMeanK": round(mean, 5),
            "logTemperatureSigma": round(sigma, 5),
        })
    return out, density, stats, entry, sun_mbol


def montreal_cooling_rows():
    """Rows (age > 0) of the pure-hydrogen grid of the Montreal 0.60 Msun cooling table."""
    text = (SOURCES / "montreal_wd_cooling_mass_0.60.txt").read_text(encoding="utf-8")
    lines = text.splitlines()
    if len(lines) < 3 or "0.60 Mo" not in lines[0] or "Pure-hydrogen" not in lines[0]:
        fail("montreal_wd_cooling_mass_0.60.txt: unexpected first grid header")
    header = lines[1].split()
    if header[:4] != ["Teff", "log", "g", "Mbol"] or header[-1] != "Age":
        fail("montreal_wd_cooling_mass_0.60.txt: unexpected column header")
    rows = []
    for line in lines[2:]:
        if "Mo" in line:
            break  # the next grid (pure helium) starts
        parts = line.split()
        if not parts:
            continue
        teff, logg, mbol, age = float(parts[0]), float(parts[1]), float(parts[2]), float(parts[-1])
        if age > 0.0:
            rows.append((teff, logg, mbol, age))
    rows.sort(key=lambda r: r[3])
    if len(rows) < 20:
        fail("montreal_wd_cooling_mass_0.60.txt: too few rows")
    # Check the bolometric zero point: L from Mbol and R from log g must reproduce each row's Teff.
    worst = 0.0
    for teff, logg, mbol, age in rows:
        radius = math.sqrt(0.6 * SOLAR_MASS_GM / (10.0 ** logg * 1.0e-2)) / SOLAR_RADIUS_M
        luminosity = 10.0 ** (-0.4 * (mbol - IAU_SUN_MBOL))
        worst = max(worst, abs(SUN_TEFF_K * (luminosity / radius ** 2) ** 0.25 / teff - 1.0))
    if worst > 0.02:
        fail(f"Montreal table: Teff from Mbol and log g differs by {worst:.1%} (bolometric zero point?)")
    return rows, worst


def match_text(value, error):
    """'4.49 +/- 0.38 x 10^-3' style text for a value and its uncertainty."""
    exponent = math.floor(math.log10(abs(value)))
    return f"({value / 10 ** exponent:.3g} +/- {error / 10 ** exponent:.2g}) x 10^{exponent}"


def fail(message):
    print(f"ERROR: {message}", file=sys.stderr)
    sys.exit(1)


def load_manifest():
    manifest = json.loads((SOURCES / "manifest.json").read_text(encoding="utf-8-sig"))
    by_file = {}
    for entry in manifest["files"]:
        path = ROOT / entry["file"]
        digest = hashlib.sha256(path.read_bytes()).hexdigest()
        if digest != entry["sha256"]:
            fail(f"{entry['file']} does not match its manifest SHA-256 (re-run the fetch script)")
        by_file[Path(entry["file"]).name] = entry
    return by_file


def tap_rows(name):
    document = json.loads((SOURCES / name).read_text(encoding="utf-8-sig"))
    columns = [column["name"] for column in document["metadata"]]
    return [dict(zip(columns, row)) for row in document["data"]]


def abstract_text(name):
    page = (SOURCES / name).read_text(encoding="utf-8")
    match = re.search(r'<blockquote class="abstract[^"]*">(.*?)</blockquote>', page, re.S)
    if not match:
        fail(f"no abstract in {name}")
    return html.unescape(re.sub(r"<[^>]+>", " ", match.group(1)))


def galactic_lb_deg(ra_rad, dec_rad):
    v = [math.cos(dec_rad) * math.cos(ra_rad), math.cos(dec_rad) * math.sin(ra_rad), math.sin(dec_rad)]
    g = [sum(ICRS_TO_GALACTIC[r][c] * v[c] for c in range(3)) for r in range(3)]
    l = math.degrees(math.atan2(g[1], g[0])) % 360.0
    b = math.degrees(math.asin(max(-1.0, min(1.0, g[2]))))
    return l, b


def provenance(name, identifier, retrieved, unit, notes, uncertainty=None, url=SIMBAD_URL, license_text=SIMBAD_LICENSE,
               frame="ICRS", epoch="J2000.0"):
    source = {
        "sourceName": name,
        "sourceIdentifier": identifier,
        "sourceUrl": url,
        "retrievalDate": retrieved,
        "license": license_text,
        "originalUnit": unit,
        "referenceFrame": frame,
        "referenceEpoch": epoch,
        "transformationNotes": notes,
    }
    if uncertainty:
        source["uncertainty"] = uncertainty
    return source


def main():
    manifest = load_manifest()
    retrieved_simbad = manifest["simbad_basic.json"]["retrievedUtc"]
    basic = {row["id"]: row for row in tap_rows("simbad_basic.json")}
    distances = tap_rows("simbad_distance.json")
    fluxes = tap_rows("simbad_flux.json")

    report = [
        "# Deep-sky import report (M7)",
        "",
        f"Generator: `{GENERATOR}` {VERSION}. Sources: `Data/Sources/deep_sky/manifest.json` (SIMBAD retrieved {retrieved_simbad}).",
        "",
        "| ID | Name | SIMBAD | RA, Dec (deg) | l, b (deg) | Distance (selected) | Angular size | Visual radius | V |",
        "|---|---|---|---|---|---|---|---|---|",
    ]

    objects = []
    for spec in OBJECTS:
        row = basic.get(spec.get("query", spec["simbad"]))
        if row is None:
            fail(f"{spec['simbad']}: not in simbad_basic.json")
        ra_rad = row["ra"] * DEG_RAD
        dec_rad = row["dec"] * DEG_RAD

        candidates = [d for d in distances if d["id"] == spec.get("query", spec["simbad"]) and d["bibcode"] == spec["distance"]]
        if len(candidates) == 0:
            fail(f"{spec['id']}: distance {spec['distance']} not in simbad_distance.json")
        # Several rows from one paper (e.g. per-method values): take the first with an uncertainty.
        candidates.sort(key=lambda d: (d["plus_err"] is None, d["method"] or ""))
        distance = candidates[0]
        scale = UNIT_PC[distance["unit"].strip()]
        distance_pc = distance["dist"] * scale
        plus = abs(distance["plus_err"]) * scale if distance["plus_err"] is not None else None
        minus = abs(distance["minus_err"]) * scale if distance["minus_err"] is not None else None
        uncertainty_text = (f"+{distance['plus_err']}/-{abs(distance['minus_err']) if distance['minus_err'] is not None else '?'} "
                            f"{distance['unit'].strip()} (SIMBAD mesDistance)") if plus is not None else "not stated in SIMBAD mesDistance"

        astrometry = {
            "referenceFrame": "icrs",
            "rightAscensionRad": ra_rad,
            "declinationRad": dec_rad,
            "distanceM": distance_pc * PARSEC_M,
            "classification": "observed",
            "source": provenance(
                "SIMBAD basic (ICRS position) and mesDistance (published distance)",
                f"{row['main_id'].strip()}; position {row['coo_bibcode']}; distance {distance['bibcode']} "
                f"({distance['dist']} {distance['unit'].strip()}, method {distance['method'] or 'not stated'})",
                retrieved_simbad, f"deg; {distance['unit'].strip()}",
                "RA/Dec deg->rad; distance -> m with 1 pc = 3.0856775814913673e16 m (IAU 2015 B2).",
                uncertainty_text),
        }
        if plus is not None or minus is not None:
            astrometry["distanceUncertaintyM"] = max(plus or 0.0, minus or 0.0) * PARSEC_M

        record = {
            "id": spec["id"],
            "name": spec["name"],
            "objectType": spec["type"],
            "parentId": None,
            "classification": "observed",
            "tags": spec["tags"],
            "source": provenance("SIMBAD", row["main_id"].strip(), retrieved_simbad, "-",
                                 f"SIMBAD object type '{row['otype'].strip()}'."),
            "astrometry": astrometry,
        }

        # Photometry: integrated V magnitude when SIMBAD's V flux describes the whole object.
        vmag_text = "-"
        if spec["vmag"]:
            flux = [f for f in fluxes if f["id"] == spec.get("query", spec["simbad"]) and f["filter"] == "V"]
            if not flux:
                fail(f"{spec['id']}: no V flux")
            flux = flux[0]
            record["photometry"] = {
                "apparentMagnitudeV": flux["flux"],
                "classification": "observed",
                "source": provenance("SIMBAD flux (V)", f"{row['main_id'].strip()}; {flux['bibcode']}", retrieved_simbad, "mag (V)",
                                     "Integrated V magnitude as listed by SIMBAD.",
                                     f"+/-{flux['flux_err']} mag" if flux["flux_err"] is not None else None),
            }
            vmag_text = f"{flux['flux']}"

        # Morphology: SIMBAD angular dimensions (arcmin) give the visual radius at the selected distance.
        major = row["galdim_majaxis"]
        minor = row["galdim_minaxis"]
        if major is not None:
            major_rad = major * ARCMIN_RAD
            minor_rad = (minor if minor is not None else major) * ARCMIN_RAD
            radius_pc = distance_pc * math.tan(0.5 * major_rad)
            morphology = {
                "model": spec["model"],
                "angularMajorAxisRad": major_rad,
                "angularMinorAxisRad": minor_rad,
                "visualRadiusM": radius_pc * PARSEC_M,
                "classification": "derived",
                "source": provenance("SIMBAD basic (galdim)", f"{row['main_id'].strip()}; {row['galdim_bibcode']}", retrieved_simbad,
                                     "arcmin, deg", "Visual radius = distance x tan(major axis / 2); arcmin->rad. "
                                     "The particle appearance generated from this block is illustrative."),
            }
            if row["galdim_angle"] is not None:
                morphology["positionAngleRad"] = row["galdim_angle"] * DEG_RAD
            size_text = f"{major}' x {minor if minor is not None else major}'" + (f", PA {row['galdim_angle']}" if row["galdim_angle"] is not None else "")
        else:
            radius_pc = ILLUSTRATIVE_RADIUS_PC.get(spec["id"])
            if radius_pc is None:
                fail(f"{spec['id']}: no angular size and no illustrative radius")
            morphology = {
                "model": spec["model"],
                "visualRadiusM": radius_pc * PARSEC_M,
                "classification": "fictional",
                "source": provenance("Illustrative presentation (no angular size in SIMBAD)", spec["id"], retrieved_simbad, "pc",
                                     "Nominal visual radius chosen for presentation only.", license_text="Project-authored.",
                                     url="", frame="-", epoch="-"),
            }
            size_text = "not in SIMBAD"
        record["morphology"] = morphology
        objects.append(record)

        l, b = galactic_lb_deg(ra_rad, dec_rad)
        report.append(f"| `{spec['id']}` | {spec['name']} | {row['main_id'].strip()} | {row['ra']:.5f}, {row['dec']:.5f} | {l:.3f}, {b:.3f} | "
                      f"{distance['dist']} {distance['unit'].strip()} ({distance['bibcode']}, {uncertainty_text}) | {size_text} | "
                      f"{radius_pc:,.1f} pc | {vmag_text} |")

    # --- Milky Way: centre at Sgr A* (SIMBAD) at R0 (GRAVITY 2019, from the retrieved abstract) --------------------
    gravity = abstract_text("arxiv_1904.05721_gravity2019.html")
    match = re.search(r"R0\s*=\s*(\d+)\s*\+-\s*(\d+)\(stat\.\)\s*\+-\s*(\d+)\(sys\.\)\s*pc", gravity)
    if not match:
        fail("R0 not found in the GRAVITY 2019 abstract")
    r0_pc, r0_stat, r0_sys = (float(match.group(i)) for i in (1, 2, 3))
    bovy = abstract_text("arxiv_1809.03507_bennett_bovy2019.html")
    match = re.search(r"z_\\odot\s*=\s*([\d.]+)\s*\\pm\s*([\d.]+)", bovy)
    if not match:
        fail("z_sun not found in the Bennett & Bovy 2019 abstract")
    zsun_pc, zsun_err = float(match.group(1)), float(match.group(2))
    reyle = abstract_text("arxiv_2104.14972_reyle2021.html")
    match = re.search(r"catalogue of (\d+) stars, brown dwarfs, and exoplanets in (\d+) systems, within (\d+) pc", reyle)
    if not match:
        fail("10 pc census not found in the Reyle et al. 2021 abstract")
    census_objects, census_systems, census_radius = int(match.group(1)), int(match.group(2)), float(match.group(3))
    system_density = census_systems / (4.0 / 3.0 * math.pi * census_radius ** 3)

    excerpts = json.loads((SOURCES / "bhg2016_excerpts.json").read_text(encoding="utf-8-sig"))
    ex = excerpts["excerpts"]

    def excerpt_number(key, pattern):
        found = re.search(pattern, ex[key])
        if not found:
            fail(f"BHG2016 excerpt {key} does not contain {pattern}")
        return float(found.group(1)), float(found.group(2))

    # Non-ASCII characters of the excerpts are built from code points: this file stays ASCII-only.
    pm, ring, minus = chr(0x00B1), chr(0x2218), chr(0x2212)
    thin_length = excerpt_number("thinDiskScaleLength", r"([\d.]+) " + pm + r" ([\d.]+) [^,]*kpc, thin disk radial")
    thin_height = excerpt_number("thinDiskScaleHeight", r"([\d.]+) " + pm + r" ([\d.]+) [^,]*pc, thin disk vertical")
    thick_height = excerpt_number("thickDiskScaleHeight", r"([\d.]+) " + pm + r" ([\d.]+) [^,]*pc, thick disk vertical")
    thick_length = excerpt_number("thickDiskScaleLength", r"([\d.]+) " + pm + r" ([\d.]+) [^,]*kpc, thick disk radial")
    thick_fraction = excerpt_number("thickDiskLocalDensity", r"([\d.]+) % " + pm + r" ([\d.]+) %")
    bulge_fraction = excerpt_number("bulgeMassFraction", r"= ([\d.]+) " + pm + r" ([\d.]+)")
    bar_length = excerpt_number("longBarHalfLength", r"([\d.]+) " + pm + r" ([\d.]+) [^,]*kpc")
    bar_angle = re.search(r"(\d+) " + ring + " " + minus + r" (\d+) " + ring, ex["longBarAngle"])
    if not bar_angle:
        fail("bar angle range not found in the BHG2016 excerpt")
    bar_angle_min, bar_angle_max = float(bar_angle.group(1)), float(bar_angle.group(2))

    sgr = basic.get("NAME Sgr A*")
    if sgr is None:
        fail("Sgr A* not in simbad_basic.json")
    gravity_entry = manifest["arxiv_1904.05721_gravity2019.html"]
    bhg_url = excerpts["url"]
    disk_radius_pc = 6.0 * thin_length[0] * 1000.0  # illustrative visual extent: six thin-disc scale lengths

    milky_way = {
        "id": "milky-way",
        "name": "Milky Way",
        "objectType": "galaxy",
        "parentId": None,
        "classification": "observed",
        "tags": ["galaxy", "barred-spiral", "local-group", "home"],
        "source": provenance("SIMBAD (Sgr A*) and GRAVITY Collaboration (2019)", "NAME Sgr A*", retrieved_simbad, "-",
                             "The galaxy's centre is placed at Sgr A*; its stars are a procedural model (profile rue.profile.galaxy.milkyway)."),
        "astrometry": {
            "referenceFrame": "icrs",
            "rightAscensionRad": sgr["ra"] * DEG_RAD,
            "declinationRad": sgr["dec"] * DEG_RAD,
            "distanceM": r0_pc * PARSEC_M,
            "distanceUncertaintyM": math.hypot(r0_stat, r0_sys) * PARSEC_M,
            "classification": "observed",
            "source": provenance("SIMBAD basic (Sgr A* position); GRAVITY Collaboration 2019, A&A 625, L10 (R0)",
                                 f"NAME Sgr A*; position {sgr['coo_bibcode']}; R0 from arXiv:1904.05721 abstract",
                                 gravity_entry["retrievedUtc"], "deg; pc",
                                 "RA/Dec deg->rad; R0 pc -> m (IAU 2015 B2). Uncertainty: stat and sys added in quadrature.",
                                 f"+/-{r0_stat:g} (stat) +/-{r0_sys:g} (sys) pc", url="https://arxiv.org/abs/1904.05721",
                                 license_text="Published measurement (factual value); credit GRAVITY Collaboration (2019)."),
        },
        "morphology": {
            "model": "barred-spiral",
            "visualRadiusM": disk_radius_pc * PARSEC_M,
            "classification": "approximate",
            "source": provenance("Bland-Hawthorn & Gerhard 2016 (thin-disc scale length)", "arXiv:1602.07702", excerpts["retrievedUtc"], "kpc",
                                 f"Visual extent = 6 x thin-disc scale length ({thin_length[0]} kpc).", url=bhg_url,
                                 license_text="Published measurement (factual value); credit the authors.", frame="Galactocentric", epoch="-"),
        },
    }
    objects.insert(0, milky_way)
    l, b = galactic_lb_deg(sgr["ra"] * DEG_RAD, sgr["dec"] * DEG_RAD)
    report.insert(6, f"| `milky-way` | Milky Way | Sgr A* | {sgr['ra']:.5f}, {sgr['dec']:.5f} | {l:.3f}, {b:.3f} | "
                     f"{r0_pc:g} pc (GRAVITY 2019, +/-{r0_stat:g} stat +/-{r0_sys:g} sys) | - | {disk_radius_pc:,.0f} pc (6 x R_t) | - |")

    catalog = {
        "schemaVersion": 2,
        "datasetId": "rue.deep-sky.simbad",
        "classification": "observed",
        "description": ("Real galaxies, nebulae and star clusters placed from SIMBAD positions and published distances (M7). "
                        "Positions, distances, angular sizes and V magnitudes are sourced; the particle imagery generated "
                        "from the morphology blocks is illustrative."),
        "epoch": "J2000.0 (ICRS positions); distances as published",
        "generator": {"script": GENERATOR, "version": VERSION},
        "source": provenance("SIMBAD astronomical database (CDS)", "TAP tables basic, mesDistance, flux", retrieved_simbad, "deg, pc/kpc/Mpc, mag",
                             "See Data/Reports/deep_sky_import_report.md."),
        "notes": [
            "This research has made use of the SIMBAD database, CDS, Strasbourg Astronomical Observatory, France (Wenger et al. 2000).",
            "Distances: one published measurement per object, selected in Tools/Data/build_deep_sky_catalog.py (OBJECTS).",
            "Morphology blocks drive illustrative particle imagery; only their angular sizes, position angles and the derived visual radii are data.",
        ],
        "objects": objects,
    }
    CATALOG_OUT.write_text(json.dumps(catalog, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    def parameter(value, unit, classification, source):
        return {"value": value, "unit": unit, "classification": classification, "source": source}

    # --- M11: evolved stars ------------------------------------------------------------------------------
    hollands = abstract_text("arxiv_1805.12590_hollands2018.html")
    match = re.search(r"space-density to be \$\(([\d.]+)\\pm([\d.]+)\)\\times10\^\{(-\d+)\}\$ pc", hollands)
    if not match:
        fail("white-dwarf space density not found in the Hollands et al. 2018 abstract")
    wd_density = float(match.group(1)) * 10.0 ** int(match.group(3))
    wd_density_err = float(match.group(2)) * 10.0 ** int(match.group(3))
    kalirai = abstract_text("arxiv_0706.3894_kalirai2008.html")
    match = re.search(r"M_initial = ([\d.]+) Msun main-sequence stars forming M_final = ([\d.]+) Msun", kalirai)
    if not match:
        fail("low-mass initial-final mass point not found in the Kalirai et al. 2008 abstract")
    ifmr_check_initial, ifmr_check_final = float(match.group(1)), float(match.group(2))
    ifmr_slope, ifmr_intercept = 0.109, 0.394  # Kalirai et al. 2008, ApJ 676, 594: linear fit (Sect. 5)
    ifmr_at_check = ifmr_slope * ifmr_check_initial + ifmr_intercept
    if abs(ifmr_at_check - ifmr_check_final) > 0.02:
        fail(f"IFMR fit gives {ifmr_at_check:.3f} Msun at {ifmr_check_initial} Msun; the abstract says {ifmr_check_final}")
    giant_bins, giant_density, giant_stats, hip_entry, sun_mbol = derive_giant_luminosity_function(zsun_pc, thin_height[0])
    cooling_rows, cooling_worst = montreal_cooling_rows()
    montreal_entry = manifest["montreal_wd_cooling_mass_0.60.txt"]
    hollands_entry = manifest["arxiv_1805.12590_hollands2018.html"]
    evolved = {
        "classification": "approximate",
        "note": ("M11 evolved-star populations, added to the main-sequence systems of the structural model (whose IDs and "
                 "stars are unchanged): red giants with the local luminosity function measured from Hipparcos, and white "
                 "dwarfs with the Gaia local density, the Kalirai initial-final mass relation and the Montreal cooling "
                 "sequence. Both follow the systems' spatial density. Masses, ages and planetary survival come from a "
                 "simple population model (constant star formation over the disc age; main-sequence lifetime t = "
                 "t_sun M / L(M) with the star profile's zero-age luminosity; giants and later phases last "
                 "postMainSequenceLifetimeFraction of it). Neutron stars, black holes and supergiants are not modelled."),
        "model": {
            "imfSlope": parameter(2.3, "-", "approximate", "Kroupa 2001, MNRAS 322, 231: dN/dM ~ M^-2.3 above 0.5 Msun (as the star profile)"),
            "diskAgeGyr": parameter(10.0, "Gyr", "approximate", "Model assumption: constant star formation over a 10 Gyr old disc (round value, not fitted)"),
            "sunMainSequenceLifetimeGyr": parameter(10.0, "Gyr", "approximate", "Standard round value for the Sun's main-sequence lifetime; t(M) = t_sun M / L(M)"),
            "postMainSequenceLifetimeFraction": parameter(0.1, "-", "approximate", "Model assumption: giant and later phases last about a tenth of the main-sequence lifetime"),
            "maxWhiteDwarfProgenitorMassSolar": parameter(8.0, "Msun", "approximate", "Stars above about 8 Msun leave neutron stars or black holes (not modelled)"),
            "initialFinalMassSlope": parameter(ifmr_slope, "-", "derived",
                                               f"Kalirai et al. 2008, ApJ 676, 594 (arXiv:0706.3894): M_final = {ifmr_slope} M_initial + {ifmr_intercept} Msun; "
                                               f"gives {ifmr_at_check:.3f} Msun at the abstract's point M_initial = {ifmr_check_initial:g} Msun (measured {ifmr_check_final:g})"),
            "initialFinalMassInterceptSolar": parameter(ifmr_intercept, "Msun", "derived", "Kalirai et al. 2008 (see initialFinalMassSlope)"),
            "chandrasekharMassSolar": parameter(1.44, "Msun", "approximate", "Shape of the zero-temperature mass-radius relation (Nauenberg 1972, ApJ 175, 417), scaled to the Montreal 0.60 Msun radius"),
            "whiteDwarfLocalDensityPerPc3": parameter(wd_density, "pc^-3", "observed",
                                                      f"Hollands et al. 2018, MNRAS 480, 3942 (arXiv:1805.12590): {match_text(wd_density, wd_density_err)} pc^-3 from the Gaia DR2 20 pc sample"),
            "giantEngulfmentStellarRadii": parameter(3.0, "-", "approximate", "Tides draw in planets orbiting within a few stellar radii of a giant (Villaver & Livio 2009, ApJ 705, L81)"),
            "whiteDwarfClearedRadiusAu": parameter(3.0, "au", "approximate", "Planets within a few au are engulfed on the asymptotic giant branch (Mustill & Villaver 2012, ApJ 761, 121)"),
        },
        "whiteDwarfCooling": {
            "massSolar": 0.6,
            "classification": "derived",
            "source": (f"Montreal white-dwarf cooling table, 0.60 Msun pure-hydrogen grid (P. Bergeron, {montreal_entry['url']}; "
                       f"evolutionary models of Bedard et al. 2020, ApJ 901, 93), retrieved {montreal_entry['retrievedUtc']}. "
                       f"log L = -0.4 (Mbol - {IAU_SUN_MBOL}); rows with a cooling age only. Other masses: L scales with M at fixed "
                       f"age (Mestel 1952) and R with the Nauenberg (1972) relation."),
            "rows": [{"ageGyr": age / 1.0e9, "logLuminositySolar": round(-0.4 * (mbol - IAU_SUN_MBOL), 5), "logSurfaceGravityCgs": logg,
                      "temperatureK": teff} for teff, logg, mbol, age in cooling_rows],
        },
        "giantLuminosityFunction": {
            "classification": "derived",
            "binWidthDex": GIANT_BIN_DEX,
            "source": (f"Hipparcos Catalogue (ESA 1997, VizieR I/239), {hip_entry['file']} retrieved {hip_entry['retrievedUtc']}: "
                       f"stars with V < {HIPPARCOS_LIMIT_V}, {GIANT_MIN_BV} <= B-V <= {GIANT_MAX_BV}, M_V <= {GIANT_MAX_ABS_V}, within "
                       f"{GIANT_MAX_DISTANCE_PC:g} pc (parallax error < {GIANT_MAX_PARALLAX_REL_ERROR:.0%}). Density per bin by 1/V_max, "
                       f"V_max weighted by the thin disc's vertical profile (scale height {thin_height[0]:g} pc, z_sun {zsun_pc:g} pc). "
                       f"Teff from B-V and BC_V from Teff: Torres 2010, AJ 140, 1158 (Flower 1996 relations); M_bol,sun = "
                       f"{sun_mbol:.3f} on that scale."),
            "bins": giant_bins,
        },
    }

    bhg_source = f"Bland-Hawthorn & Gerhard 2016, ARA&A 54, 529 (arXiv:1602.07702), quoted in Data/Sources/deep_sky/bhg2016_excerpts.json"
    profile = {
        "schema": "rue.galaxy-profile",
        "schemaVersion": 1,
        "profileId": "rue.galaxy.milkyway",
        "profileVersion": 1,
        "description": ("Procedural Milky Way: star systems drawn from a published structural model (thin and thick exponential "
                        "discs, a bar/bulge holding 30% of the stars) and the M6 star profile. Individual stars are procedural, "
                        "not a star catalog; spiral arms and colours are illustrative."),
        "generator": {"script": GENERATOR, "version": VERSION},
        "structure": {
            "galacticCentreDistancePc": parameter(r0_pc, "pc", "observed",
                                                  f"GRAVITY Collaboration 2019, A&A 625, L10 (arXiv:1904.05721): R0 = {r0_pc:g} +/- {r0_stat:g} (stat) +/- {r0_sys:g} (sys) pc"),
            "sunHeightPc": parameter(zsun_pc, "pc", "observed",
                                     f"Bennett & Bovy 2019, MNRAS 482, 1417 (arXiv:1809.03507): z_sun = {zsun_pc:g} +/- {zsun_err:g} pc"),
            "localSystemDensityPerPc3": parameter(system_density, "pc^-3", "derived",
                                                  f"Reyle et al. 2021, A&A 650, A201 (arXiv:2104.14972): {census_systems} systems ({census_objects} objects) within {census_radius:g} pc; "
                                                  f"density = systems / (4/3 pi r^3)"),
            "thinDiskScaleLengthPc": parameter(thin_length[0] * 1000.0, "pc", "approximate", f"{bhg_source}: R_t = {thin_length[0]} +/- {thin_length[1]} kpc"),
            "thinDiskScaleHeightPc": parameter(thin_height[0], "pc", "approximate", f"{bhg_source}: z_t = {thin_height[0]:g} +/- {thin_height[1]:g} pc"),
            "thickDiskScaleLengthPc": parameter(thick_length[0] * 1000.0, "pc", "approximate", f"{bhg_source}: R_T = {thick_length[0]} +/- {thick_length[1]} kpc"),
            "thickDiskScaleHeightPc": parameter(thick_height[0], "pc", "approximate", f"{bhg_source}: z_T = {thick_height[0]:g} +/- {thick_height[1]:g} pc"),
            "thickDiskLocalDensityRatio": parameter(thick_fraction[0] / 100.0, "-", "approximate", f"{bhg_source}: f_rho = {thick_fraction[0]:g}% +/- {thick_fraction[1]:g}%"),
            "bulgeFraction": parameter(bulge_fraction[0], "-", "approximate",
                                       f"{bhg_source}: stellar mass in the bulge region / total = {bulge_fraction[0]} +/- {bulge_fraction[1]} (applied to star counts)"),
            "barHalfLengthPc": parameter(bar_length[0] * 1000.0, "pc", "approximate", f"{bhg_source}: long-bar half-length {bar_length[0]} +/- {bar_length[1]} kpc"),
            "barAngleDeg": parameter(0.5 * (bar_angle_min + bar_angle_max), "deg", "approximate",
                                     f"{bhg_source}: long-bar angle {bar_angle_min:g}-{bar_angle_max:g} deg (mid-range used); near side in the first Galactic quadrant"),
            "barScaleHeightPc": parameter(180.0, "pc", "approximate", f"{bhg_source}: thin long-bar scale height 180 pc"),
            "diskOuterRadiusPc": parameter(disk_radius_pc, "pc", "fictional", "Illustrative truncation at six thin-disc scale lengths."),
        },
        "spiralArms": {
            "count": 4,
            "pitchDeg": 12.0,
            "amplitude": 0.6,
            "classification": "fictional",
            "note": ("Illustrative logarithmic four-arm pattern modulating the thin disc only; not a fit to the Galaxy's arms. "
                     "The pattern phase is chosen so the modulation equals its azimuthal mean at the Sun, keeping the sourced local density."),
        },
        "population": {
            "seed": 2026113,
            "limitingMagnitude": 6.5,
            "maxGenerationRadiusPc": 700.0,
            "minCellEdgePc": 2.0,
            "proximityRadiusPc": 5.0,
            "sunExclusionRadiusPc": 1.0,
            "realSkyLimitingMagnitude": 6.5,
            "integratedLightParticles": 50000,
            "classification": "fictional",
            "note": ("Rendering budget: stars are generated around the camera only where a star of their luminosity is brighter than "
                     "limitingMagnitude (no extinction), within maxGenerationRadiusPc; all stars within proximityRadiusPc are generated. "
                     "The rest of the Galaxy is shown as integrated light. Procedural stars that would appear brighter than "
                     "realSkyLimitingMagnitude from the Sun are left out: the real stars of the night sky (Hipparcos) take their place."),
        },
        "evolvedStars": evolved,
    }
    PROFILE_OUT.write_text(json.dumps(profile, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    report += [
        "",
        "## Selection rules",
        "",
        "- Positions: SIMBAD `basic` (ICRS, J2000), with the coordinate bibcode recorded per object.",
        "- Distances: one SIMBAD `mesDistance` entry per object, chosen in `OBJECTS` (primary indicators or parallaxes with stated uncertainties where SIMBAD has them). The LMC entry has no stated uncertainty in SIMBAD.",
        "- V magnitudes: integrated values for galaxies only. The SIMBAD V entry for M57 is its central star, so it is not used; nebulae and clusters have no sourced integrated brightness (their brightness is illustrative).",
        "- Visual radius: distance x tan(major axis / 2) from SIMBAD `galdim`. The Carina Nebula has no SIMBAD size: a nominal 40 pc radius is marked `fictional`.",
        "",
        "## Milky Way profile",
        "",
        f"- R0 = {r0_pc:g} pc (GRAVITY 2019 abstract); z_sun = {zsun_pc:g} pc (Bennett & Bovy 2019 abstract).",
        f"- Local system density = {census_systems} / (4/3 pi {census_radius:g}^3) = {system_density:.5f} pc^-3 (Reyle et al. 2021 abstract).",
        f"- Thin disc {thin_length[0]} kpc / {thin_height[0]:g} pc; thick disc {thick_length[0]} kpc / {thick_height[0]:g} pc at {thick_fraction[0]:g}% local density; "
        f"bulge fraction {bulge_fraction[0]}; bar half-length {bar_length[0]} kpc at {0.5 * (bar_angle_min + bar_angle_max):g} deg (BHG2016 excerpts).",
        "- Spiral arms, colours and the rendering budget are illustrative (`fictional`).",
        "",
        "## Evolved stars (M11)",
        "",
        f"- White dwarfs: local density {wd_density:.3g} +/- {wd_density_err:.2g} pc^-3 (Hollands et al. 2018 abstract), "
        f"{wd_density / system_density:.1%} of the local system density. Reyle et al.'s systems already include white-dwarf systems, "
        f"so the total local density is high by up to that share; the main-sequence normalisation is kept so every existing star ID stays valid.",
        f"- Initial-final mass relation 0.109 M_i + 0.394 Msun (Kalirai et al. 2008) gives {ifmr_at_check:.3f} Msun at the abstract's "
        f"measured point ({ifmr_check_initial:g} -> {ifmr_check_final:g} Msun).",
        f"- Cooling: {len(cooling_rows)} rows of the Montreal 0.60 Msun hydrogen sequence, {cooling_rows[0][3] / 1e9:.2e}-{cooling_rows[-1][3] / 1e9:.2f} Gyr; "
        f"Teff recomputed from Mbol and log g agrees with the table within {cooling_worst:.2%}.",
        f"- Red giants: Hipparcos has {giant_stats['naked_eye_giants']} red giants among its {giant_stats['naked_eye_with_parallax']} "
        f"stars brighter than V = {HIPPARCOS_LIMIT_V} with a parallax ({giant_stats['naked_eye_giants'] / giant_stats['naked_eye_with_parallax']:.0%}). "
        f"{giant_stats['selected']} lie within {GIANT_MAX_DISTANCE_PC:g} pc ({giant_stats['too_red']} redder than B-V = {GIANT_MAX_BV} left out); "
        f"their 1/V_max density is {giant_density:.3g} pc^-3 ({giant_density / system_density:.2%} of the local system density).",
        "",
        "| log L bin (Lsun) | Stars | Density (pc^-3) | Mean Teff (K) |",
        "|---|---|---|---|",
    ] + [f"| {b['logLuminosityMinSolar']:.2f}-{b['logLuminosityMaxSolar']:.2f} | {b['stars']} | {b['densityPerPc3']:.3g} | "
         f"{10 ** b['logTemperatureMeanK']:.0f} |" for b in giant_bins]
    REPORT_OUT.write_text("\n".join(report) + "\n", encoding="utf-8")
    print(f"Wrote {CATALOG_OUT.relative_to(ROOT)} ({len(objects)} objects), {PROFILE_OUT.relative_to(ROOT)}, {REPORT_OUT.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
