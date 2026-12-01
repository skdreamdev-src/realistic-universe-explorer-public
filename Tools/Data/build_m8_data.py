"""Builds the M8 data files from the documents fetched by Tools/Data/fetch_m8_sources.ps1 (run: python -I).

Outputs:
  Content/Data/Time/leap_seconds.json             IERS leap-second table (UTC display)
  Content/Data/Catalogs/bright_stars.json         Hipparcos stars V < 6.5, compact (the real night sky)
  Content/Data/Catalogs/named_stars.json          IAU-named bright stars as a schema-v2 dataset (search, inspector)
  Data/TestVectors/nasa_eclipses_2021_2030.json   NASA/GSFC eclipse catalogue (eclipse-finder validation)
  Content/Data/Ephemerides/moon_geocentric_1950_2050.json  JPL Horizons daily geocentric Moon states (tabulated ephemeris)
  Data/Reports/m8_import_report.md

Every value comes from a fetched file (hashes checked against the manifest); this file is ASCII only.
"""

import hashlib
import html
import json
import math
import re
import sys
from pathlib import Path

GENERATOR = "Tools/Data/build_m8_data.py"
VERSION = "1.1.0"  # 1.1.0: tabulated Moon ephemeris
ROOT = Path(__file__).resolve().parents[2]
SOURCES = ROOT / "Data" / "Sources" / "m8"
PARSEC_M = 648000.0 / math.pi * 149597870700.0
J2000_JD = 2451545.0
MONTHS = {m: i + 1 for i, m in enumerate("Jan Feb Mar Apr May Jun Jul Aug Sep Oct Nov Dec".split())}
VIZIER_LICENSE = ("Hipparcos Catalogue (ESA 1997, ESA SP-1200), via VizieR (CDS, Strasbourg; Ochsenbein et al. 2000): free use "
                  "with acknowledgement.")
NASA_TERMS = "NASA/GSFC eclipse predictions by Fred Espenak (US Government work); credit the source."


def fail(message):
    print(f"ERROR: {message}", file=sys.stderr)
    sys.exit(1)


def load_manifest():
    manifest = json.loads((SOURCES / "manifest.json").read_text(encoding="utf-8-sig"))
    entries = {}
    for entry in manifest["files"]:
        path = ROOT / entry["file"]
        if hashlib.sha256(path.read_bytes()).hexdigest() != entry["sha256"]:
            fail(f"{entry['file']} does not match its manifest SHA-256 (re-run the fetch script)")
        entries[Path(entry["file"]).name] = entry
    return entries


def jd_from_calendar(year, month, day_fraction):
    """Julian date of a Gregorian calendar date (day may carry a fraction)."""
    if month <= 2:
        year -= 1
        month += 12
    a = year // 100
    b = 2 - a + a // 4
    return math.floor(365.25 * (year + 4716)) + math.floor(30.6001 * (month + 1)) + day_fraction + b - 1524.5


def provenance(entry, name, identifier, license_text, unit, frame, epoch, notes):
    return {"sourceName": name, "sourceIdentifier": identifier, "sourceUrl": entry["url"] if len(entry["url"]) < 200 else entry["url"].split("?")[0],
            "retrievalDate": entry["retrievedUtc"], "license": license_text, "originalUnit": unit, "referenceFrame": frame,
            "referenceEpoch": epoch, "transformationNotes": notes}


def build_leap_seconds(manifest, report):
    entry = manifest["iers_leap_second.dat"]
    text = (SOURCES / "iers_leap_second.dat").read_text(encoding="utf-8", errors="replace")
    expires = re.search(r"File expires on\s+(.+)", text)
    rows = []
    for line in text.splitlines():
        match = re.match(r"\s*(\d+\.\d+)\s+(\d+)\s+(\d+)\s+(\d{4})\s+(\d+)\s*$", line)
        if match:
            mjd, day, month, year, offset = match.groups()
            rows.append({"mjd": float(mjd), "date": f"{int(year):04d}-{int(month):02d}-{int(day):02d}", "taiMinusUtcS": int(offset)})
    if len(rows) < 28 or rows[0]["taiMinusUtcS"] != 10:
        fail("leap-second table looks incomplete")
    out = {
        "schema": "rue.leap-seconds", "schemaVersion": 1,
        "description": "TAI - UTC since 1972 (IERS Bulletin C). TT = TAI + 32.184 s. Outside this table UTC is not defined; the app then shows an estimate.",
        "expires": expires.group(1).strip() if expires else "",
        "generator": {"script": GENERATOR, "version": VERSION},
        "source": provenance(entry, "IERS Earth Orientation Center, Leap_Second.dat (Bulletin C)", "Leap_Second.dat", "IERS products are free to use; credit the IERS.",
                             "s", "n/a", "UTC dates", "Copied as published."),
        "entries": rows,
    }
    path = ROOT / "Content" / "Data" / "Time" / "leap_seconds.json"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(out, indent=2) + "\n", encoding="utf-8")
    report.append(f"- Leap seconds: {len(rows)} entries, last {rows[-1]['date']} (TAI-UTC = {rows[-1]['taiMinusUtcS']} s); file expires {out['expires']}.")


def parse_eclipses(text, kinds):
    plain = re.sub(r"\s+", " ", re.sub(r"<[^>]+>", " ", html.unescape(text)))
    pattern = r"(\d{4}) (" + "|".join(MONTHS) + r") (\d{2}) (\d{2}):(\d{2}):(\d{2}) (" + "|".join(kinds) + r")\b"
    out = []
    for year, month, day, hh, mm, ss, kind in re.findall(pattern, plain):
        jd_td = jd_from_calendar(int(year), MONTHS[month], int(day) + (int(hh) + int(mm) / 60 + int(ss) / 3600) / 24)
        out.append({"dateTd": f"{year}-{MONTHS[month]:02d}-{day}T{hh}:{mm}:{ss}", "kind": kind.lower(),
                    "secondsSinceJ2000Td": round((jd_td - J2000_JD) * 86400.0, 3)})
    return out


def build_eclipses(manifest, report):
    solar = parse_eclipses((SOURCES / "nasa_solar_eclipses_2021_2030.html").read_text(encoding="utf-8", errors="replace"),
                           ["Total", "Annular", "Hybrid", "Partial"])
    lunar = parse_eclipses((SOURCES / "nasa_lunar_eclipses_2021_2030.html").read_text(encoding="utf-8", errors="replace"),
                           ["Total", "Partial", "Penumbral"])
    if len(solar) < 18 or len(lunar) < 18:
        fail(f"eclipse tables look incomplete ({len(solar)} solar, {len(lunar)} lunar)")
    out = {
        "description": "Greatest-eclipse times (Terrestrial Dynamical Time, TD ~ TDB) and types, 2021-2030, from the NASA/GSFC eclipse catalogue.",
        "source": {"solar": manifest["nasa_solar_eclipses_2021_2030.html"]["url"], "lunar": manifest["nasa_lunar_eclipses_2021_2030.html"]["url"],
                   "license": NASA_TERMS},
        "solar": solar, "lunar": lunar,
    }
    path = ROOT / "Data" / "TestVectors" / "nasa_eclipses_2021_2030.json"
    path.write_text(json.dumps(out, indent=2) + "\n", encoding="utf-8")
    report.append(f"- Eclipse test vectors: {len(solar)} solar and {len(lunar)} lunar eclipses (2021-2030).")


def hermite(p0, v0, p1, v1, h, s):
    """Cubic Hermite interpolation at fraction s of an interval of length h (positions and velocities)."""
    h00, h10, h01, h11 = 2 * s**3 - 3 * s**2 + 1, s**3 - 2 * s**2 + s, -2 * s**3 + 3 * s**2, s**3 - s**2
    return [h00 * a + h10 * h * b + h01 * c + h11 * h * d for a, b, c, d in zip(p0, v0, p1, v1)]


def build_moon_table(manifest, report):
    files = sorted(name for name in manifest if name.startswith("horizons_moon_"))
    if len(files) != 4:
        fail(f"expected 4 Horizons Moon files, found {len(files)}")
    rows = {}
    for name in files:
        text = (SOURCES / name).read_text(encoding="utf-8", errors="replace")
        if "Target body name: Moon (301)" not in text or "Center body name: Earth (399)" not in text or "Reference frame : Ecliptic of J2000.0" not in text:
            fail(f"{name}: unexpected target, centre or frame")
        body = text.split("$$SOE", 1)[1].split("$$EOE", 1)[0]
        for line in body.strip().splitlines():
            cells = [c.strip() for c in line.split(",")]
            jd = float(cells[0])
            values = [float(c) * 1e3 for c in cells[2:8]]  # km, km/s -> m, m/s
            rows[round(jd * 2) / 2] = values
    jds = sorted(rows)
    for a, b in zip(jds, jds[1:]):
        if abs(b - a - 1.0) > 1e-9:
            fail(f"Moon table gap between JD {a} and {b}")
    # Interpolation error estimate: predict day i+1 from days i and i+2 (2-day Hermite) and scale by 2^4.
    worst = 0.0
    for i in range(0, len(jds) - 2, 7):
        p0, p2 = rows[jds[i]], rows[jds[i + 2]]
        mid = hermite(p0[:3], p0[3:], p2[:3], p2[3:], 2 * 86400.0, 0.5)
        worst = max(worst, math.dist(mid, rows[jds[i + 1]][:3]) / 16.0)
    entry = manifest[files[0]]
    out = {
        "schema": "rue.ephemeris-table", "schemaVersion": 1,
        "description": "Geocentric Moon positions and velocities, daily, from JPL Horizons (DE441). Interpolated with cubic Hermite polynomials at runtime.",
        "body": "moon", "center": "earth", "referenceFrame": "ecliptic-j2000", "timeScale": "TDB",
        "startSecondsSinceJ2000": round((jds[0] - J2000_JD) * 86400.0, 3), "stepS": 86400.0, "count": len(jds),
        "interpolation": "cubic-hermite", "estimatedMaxInterpolationErrorM": round(worst, 1),
        "classification": "observed",
        "generator": {"script": GENERATOR, "version": VERSION},
        "source": provenance(entry, "JPL Horizons (DE441) geometric state vectors, Moon (301) relative to Earth (399)",
                             ", ".join(files), "Factual data published by NASA/JPL (US Government); no usage restrictions stated for factual values. Credit the source.",
                             "km, km/s", "Ecliptic of J2000.0", "TDB", "km -> m (rounded to 1 m), km/s -> m/s (rounded to 1e-6 m/s); duplicate boundary rows merged."),
        "columns": ["xM", "yM", "zM", "vxMPerS", "vyMPerS", "vzMPerS"],
        "rows": [[round(v[0]), round(v[1]), round(v[2]), round(v[3], 6), round(v[4], 6), round(v[5], 6)] for v in (rows[jd] for jd in jds)],
    }
    path = ROOT / "Content" / "Data" / "Ephemerides" / "moon_geocentric_1950_2050.json"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(out, separators=(",", ":")) + chr(10), encoding="utf-8")
    report.append(f"- Moon table: {len(jds)} daily states JD {jds[0]} to {jds[-1]}; estimated cubic-Hermite error at 1-day spacing <= {worst:.0f} m.")


def parse_float(text):
    text = text.strip()
    return float(text) if text else None


def build_stars(manifest, report):
    entry = manifest["hipparcos_v6.5.tsv"]
    stars = {}
    for line in (SOURCES / "hipparcos_v6.5.tsv").read_text(encoding="utf-8", errors="replace").splitlines():
        if line.startswith("#") or not line.strip() or not re.match(r"\s*\d", line):
            continue
        cells = line.split("\t")
        if len(cells) < 7:
            continue
        hip, ra, dec, vmag, plx, eplx, bv = (c.strip() for c in cells[:7])
        if not (hip and ra and dec and vmag):
            continue
        stars[int(hip)] = [int(hip), float(ra), float(dec), float(vmag), parse_float(plx), parse_float(eplx), parse_float(bv)]
    if len(stars) < 8000:
        fail(f"only {len(stars)} Hipparcos stars parsed")
    rows = [stars[k] for k in sorted(stars)]
    catalog = {
        "schema": "rue.star-catalog", "schemaVersion": 1,
        "catalogId": "rue.bright-stars.hipparcos",
        "description": "Stars brighter than V = 6.5 from the Hipparcos Catalogue: the real naked-eye sky. Positions ICRS at epoch J1991.25 "
                       "(proper motion not applied); distance from parallax where it is reliable.",
        "limitingMagnitudeV": 6.5,
        "generator": {"script": GENERATOR, "version": VERSION},
        "source": provenance(entry, "Hipparcos Catalogue, ESA 1997 (VizieR I/239/hip_main)", "Vmag < 6.5; HIP, RAICRS, DEICRS, Vmag, Plx, e_Plx, B-V",
                             VIZIER_LICENSE, "deg, mag, mas", "ICRS", "J1991.25", "Copied as published; null where the catalogue has no value."),
        "columns": ["hip", "raDeg", "decDeg", "vmag", "parallaxMas", "parallaxErrorMas", "bv"],
        "rows": rows,
    }
    path = ROOT / "Content" / "Data" / "Catalogs" / "bright_stars.json"
    path.write_text(json.dumps(catalog, separators=(",", ":")) + "\n", encoding="utf-8")

    # IAU names for the stars in the catalogue.
    csn_entry = manifest["iau_csn.txt"]
    named = []
    for line in (SOURCES / "iau_csn.txt").read_text(encoding="utf-8", errors="replace").splitlines():
        if line.startswith("#") or len(line) < 40:
            continue
        tail = re.search(r"\s(\d+|_)\s+(\d+|_)\s+(\d+\.\d+)\s+(-?\d+\.\d+)\s+(\d{4}-\d{2}-\d{2})", line)
        if not tail or tail.group(1) == "_":
            continue
        hip = int(tail.group(1))
        if hip not in stars:
            continue
        name = line[:18].strip()
        tokens = line[36:].split()
        constellation = next((t for t in tokens[2:6] if re.fullmatch(r"[A-Z][a-z]{2}", t)), "")
        named.append((name, hip, constellation))
    objects = []
    seen = set()
    for name, hip, constellation in sorted(named, key=lambda n: n[1]):
        if hip in seen:
            continue
        seen.add(hip)
        _, ra, dec, vmag, plx, eplx, _ = stars[hip]
        if plx is None or plx <= 0.0:
            continue
        distance_pc = 1000.0 / plx
        astrometry = {
            "referenceFrame": "icrs", "rightAscensionRad": math.radians(ra), "declinationRad": math.radians(dec),
            "distanceM": distance_pc * PARSEC_M, "classification": "derived",
            "source": provenance(entry, "Hipparcos Catalogue, ESA 1997 (VizieR I/239)", f"HIP {hip}", VIZIER_LICENSE, "deg, mas", "ICRS", "J1991.25",
                                 f"Distance = 1000 / parallax ({plx} mas) pc; position at J1991.25, proper motion not applied."),
        }
        if eplx is not None:
            astrometry["distanceUncertaintyM"] = distance_pc * min(eplx / plx, 10.0) * PARSEC_M
        objects.append({
            "id": f"hip.{hip}", "name": name, "objectType": "star", "parentId": None, "classification": "observed",
            "tags": ["star", "named-star", "hipparcos"] + ([constellation.lower()] if constellation else []),
            "source": provenance(csn_entry, "IAU Catalog of Star Names (WGSN; compiled by E. Mamajek)", f"{name} = HIP {hip}",
                                 "IAU WGSN names (factual); credit the IAU WGSN.", "-", "-", "-", "Name only."),
            "astrometry": astrometry,
            "photometry": {"apparentMagnitudeV": vmag, "classification": "observed",
                           "source": provenance(entry, "Hipparcos Catalogue, ESA 1997 (VizieR I/239)", f"HIP {hip} Vmag", VIZIER_LICENSE, "mag", "-", "-", "Copied.")},
        })
    dataset = {
        "schemaVersion": 2, "datasetId": "rue.named-stars.hipparcos", "classification": "observed",
        "description": "Bright stars with IAU names (positions, parallax distances and V magnitudes from Hipparcos).",
        "epoch": "J1991.25 (Hipparcos positions, ICRS)",
        "generator": {"script": GENERATOR, "version": VERSION},
        "source": provenance(entry, "Hipparcos Catalogue (ESA 1997) and IAU Catalog of Star Names", "I/239 + IAU-CSN", VIZIER_LICENSE, "deg, mas, mag", "ICRS", "J1991.25", "See the import report."),
        "notes": ["This research has made use of the VizieR catalogue access tool, CDS, Strasbourg (Ochsenbein et al. 2000).",
                  "Star names: IAU Working Group on Star Names (WGSN)."],
        "objects": objects,
    }
    (ROOT / "Content" / "Data" / "Catalogs" / "named_stars.json").write_text(json.dumps(dataset, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    with_parallax = sum(1 for r in rows if r[4] is not None and r[4] > 0 and r[5] is not None and r[5] < 0.5 * r[4])
    report.append(f"- Bright stars: {len(rows)} Hipparcos stars with V < 6.5 ({with_parallax} with parallax better than 50%); "
                  f"{len(objects)} carry an IAU name.")


def main():
    manifest = load_manifest()
    report = ["# M8 data import report", "", f"Generator: `{GENERATOR}` {VERSION}; sources in `Data/Sources/m8/manifest.json`.", ""]
    build_leap_seconds(manifest, report)
    build_eclipses(manifest, report)
    build_stars(manifest, report)
    build_moon_table(manifest, report)
    report += ["", "Mean temperatures and J2000 state vectors are added to the solar-system catalog by `Tools/Data/build_solar_system_catalog.py` 1.1.0."]
    (ROOT / "Data" / "Reports" / "m8_import_report.md").write_text("\n".join(report) + "\n", encoding="utf-8")
    print("\n".join(report))


if __name__ == "__main__":
    main()
