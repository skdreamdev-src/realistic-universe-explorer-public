"""
Builds the solar-system catalog (schema v2) and Horizons validation vectors from the raw
documents downloaded by Tools/Data/fetch_sources.ps1.

Inputs  (Data/Sources):  jpl_ssd_approx_pos.html, naif_pck00011.tpc, naif_gm_de440.tpc,
                         nssdc_satringfact.html, horizons/*.txt, manifest.json
Outputs: Content/Data/Catalogs/solar_system.json      runtime catalog (SI units, provenance)
         Data/TestVectors/horizons_state_vectors.json  C++ validation fixtures
         Data/Reports/solar_system_import_report.md    import + validation report (RUE-019)

Standard library only. Run:  python -I Tools/Data/build_solar_system_catalog.py
Deterministic: identical inputs produce identical outputs (no timestamps except the source
manifest's retrieval dates).
"""
import html
import json
import math
import re
import sys
from pathlib import Path

SCRIPT_VERSION = "1.2.0"  # 1.1.0 (M8): NSSDC mean temperatures, Horizons J2000 state vectors (N-body initial conditions; planets and the Moon); 1.2.0: rotation validity span on poles with linear terms; reference propagate() holds a/e/i outside the orbit span
ROOT = Path(__file__).resolve().parents[2]
SOURCES = ROOT / "Data" / "Sources"
# IAU 2015 Resolution B3: nominal solar effective temperature.
SUN_TEFF_K = 5772.0

AU_M = 149597870700.0                 # IAU 2012 B2, exact
DAY_S = 86400.0
JULIAN_CENTURY_S = 36525.0 * DAY_S
G_SI = 6.67430e-11                    # CODATA 2018
J2000_JD = 2451545.0
DEG = math.pi / 180.0
OBLIQUITY_J2000_RAD = 84381.448 / 3600.0 * DEG  # IAU 1976; matches JPL "Ecliptic of J2000.0"
# JPL quotes "nominal" (typical) errors; against DE441 Neptune reaches 4.5x nominal at these epochs,
# so validation accepts up to 5x nominal. Implementation fidelity is checked separately (C++ vs this model).
ACCURACY_FACTOR = 5.0
MOON_TOLERANCE_M = 2.5e7
# Validity span written on every rotation block whose pole has linear (precession) terms: J2000 +/- 20 Julian centuries
# (years 0-4000). The IAU WGCCRE quotes 0.1 deg accuracy for its models but no time span; over this span Earth's linear
# pole terms stay within EARTH_POLE_TOLERANCE_DEG of the IAU 1976 precessing mean pole (checked in build()). Outside it
# the simulation holds the linear pole terms at the span's edges and flags the time (Rue::Rotation). A block with a
# constant pole (Sun, Venus, Uranus, Neptune) gets no span: there is nothing to hold, so it is never flagged.
ROTATION_VALIDITY_CENTURIES = 20.0
EARTH_POLE_TOLERANCE_DEG = 0.15


# ----------------------------------------------------------------------------- source manifest
MANIFEST = json.loads((SOURCES / "manifest.json").read_text(encoding="utf-8-sig"))
MANIFEST_BY_FILE = {entry["file"]: entry for entry in MANIFEST["files"]}
# M8 sources (Tools/Data/fetch_m8_sources.ps1) are optional: without them the temperature blocks are omitted.
M8_MANIFEST_PATH = SOURCES / "m8" / "manifest.json"
if M8_MANIFEST_PATH.exists():
    MANIFEST_BY_FILE.update({entry["file"]: entry for entry in json.loads(M8_MANIFEST_PATH.read_text(encoding="utf-8-sig"))["files"]})


def provenance(file_name, source_name, identifier, license_note, original_unit, frame, epoch, notes):
    entry = MANIFEST_BY_FILE["Data/Sources/" + file_name]
    return {
        "sourceName": source_name,
        "sourceIdentifier": identifier,
        "sourceUrl": entry["url"] if len(entry["url"]) < 200 else entry["url"].split("?")[0],
        "retrievalDate": entry["retrievedUtc"],
        "license": license_note,
        "originalUnit": original_unit,
        "referenceFrame": frame,
        "referenceEpoch": epoch,
        "transformationNotes": notes,
    }


NASA_TERMS = ("Factual data published by NASA/JPL/NSSDC (US Government); no usage restrictions "
              "stated for factual values. Credit the source.")


# ----------------------------------------------------------------------------- parsers
def parse_standish_table1(text):
    """Table 1 of JPL 'Approximate Positions of the Planets' (E.M. Standish)."""
    start = text.index("<pre>", text.index("Table 1"))
    block = html.unescape(text[start + 5:text.index("</pre>", start)])
    rows = {}
    lines = [line for line in block.splitlines() if line.strip()]
    names = {"Mercury", "Venus", "EM Bary", "Mars", "Jupiter", "Saturn", "Uranus", "Neptune"}
    for index, line in enumerate(lines):
        name = line[:9].strip()
        if name in names:
            values = [float(v) for v in line[9:].split()]
            rates = [float(v) for v in lines[index + 1].split()]
            keys = ["a_au", "e", "i_deg", "L_deg", "varpi_deg", "node_deg"]
            rows[name] = {"value": dict(zip(keys, values)), "rate_per_cy": dict(zip(keys, rates))}
    if len(rows) != 8:
        raise ValueError(f"expected 8 planets in Table 1, found {sorted(rows)}")
    return rows


def parse_standish_accuracy(text):
    start = text.index("nominal errors")
    table = text[start:text.index("</table>", start)]
    result = {}
    for row in re.findall(r"<tr>(.*?)</tr>", table, re.S):
        cells = [re.sub(r"<[^>]+>|&[a-z]+;", "", c).strip() for c in re.findall(r"<t[dh][^>]*>(.*?)</t[dh]>", row, re.S)]
        if len(cells) == 7 and cells[0] and cells[1].isdigit():
            result[cells[0]] = {"lonArcsec": float(cells[1]), "latArcsec": float(cells[2]), "distanceKm": float(cells[3]) * 1000.0}
    return result


def parse_spice_text_kernel(text):
    """Assignments inside \\begindata blocks only (text blocks contain examples and history)."""
    data_chunks = []
    in_data = False
    for line in text.splitlines():
        stripped = line.strip()
        if stripped.startswith("\\begindata"):
            in_data = True
            continue
        if stripped.startswith("\\begintext"):
            in_data = False
            continue
        if in_data:
            data_chunks.append(line)
    data = "\n".join(data_chunks)
    variables = {}
    # Values are either a parenthesised list or a single scalar (e.g. BODY4_MAX_PHASE_DEGREE = 2).
    for name, listed, scalar in re.findall(r"([A-Z0-9_]+)\s*\+?=\s*(?:\(([^)]*)\)|([^\s(]+))", data):
        body = listed if listed else scalar
        try:
            values = [float(v.replace("D", "E").replace("d", "e")) for v in body.replace(",", " ").split()]
        except ValueError:
            continue  # non-numeric assignments (strings) are not needed here
        variables[name] = values
    return variables


def parse_ring_edges(text):
    plain = html.unescape(re.sub(r"<[^>]+>", "\n", text))
    lines = [line.strip() for line in plain.splitlines() if line.strip()]
    edges = {}
    for index, line in enumerate(lines):
        if line in ("C inner edge", "C outer edge", "B inner edge", "B outer edge", "A inner edge", "A outer edge"):
            edges[line] = float(lines[index + 1].replace(",", "")) * 1000.0
    return edges


def parse_horizons_csv(text):
    body = text[text.index("$$SOE") + 5:text.index("$$EOE")]
    rows = []
    for line in body.strip().splitlines():
        parts = [p.strip() for p in line.split(",")]
        rows.append([float(parts[0])] + [float(p) for p in parts[2:] if p])
    return rows


# ----------------------------------------------------------------------------- orbit math (reference)
def parse_nssdc_mean_temperatures(text):
    """'Mean Temperature (C)' row of the NSSDC planetary fact sheet -> {column name: degrees C}."""
    cells = [c.strip() for c in html.unescape(re.sub(r"<[^>]+>", "|", text)).split("|")]
    cells = [c for c in cells if c]
    header_index = cells.index("MERCURY")
    names = [c for c in cells[header_index:header_index + 40] if c.isupper() and c.isalpha()][:10]
    row_index = next(i for i, c in enumerate(cells) if c.startswith("Mean Temperature"))
    values = []
    for c in cells[row_index + 1:]:
        if re.fullmatch(r"-?\d+(\.\d+)?", c):
            values.append(float(c))
            if len(values) == len(names):
                break
    if len(values) != len(names):
        raise ValueError("NSSDC fact sheet: incomplete Mean Temperature row")
    return dict(zip(names, values))


def solve_kepler(mean_anomaly, e):
    m = math.remainder(mean_anomaly, 2.0 * math.pi)
    ecc_anomaly = m if e < 0.8 else math.pi * (1 if m >= 0 else -1)
    for _ in range(50):
        delta = (ecc_anomaly - e * math.sin(ecc_anomaly) - m) / (1.0 - e * math.cos(ecc_anomaly))
        ecc_anomaly -= delta
        if abs(delta) < 1e-15:
            break
    return ecc_anomaly


def propagate(orbit, t_s):
    dt = t_s - orbit["epochSecondsSinceJ2000"]
    # As Rue::Orbit::ElementsAt: the a, e and i rates are held at the validity span's edges (widened to contain the epoch).
    secular_dt = dt
    if "validFromSecondsSinceJ2000" in orbit:
        secular_dt = max(secular_dt, min(0.0, orbit["validFromSecondsSinceJ2000"] - orbit["epochSecondsSinceJ2000"]))
    if "validToSecondsSinceJ2000" in orbit:
        secular_dt = min(secular_dt, max(0.0, orbit["validToSecondsSinceJ2000"] - orbit["epochSecondsSinceJ2000"]))
    a = orbit["semiMajorAxisM"] + orbit.get("semiMajorAxisRateMPerS", 0.0) * secular_dt
    e = orbit["eccentricity"] + orbit.get("eccentricityRatePerS", 0.0) * secular_dt
    inc = orbit["inclinationRad"] + orbit.get("inclinationRateRadPerS", 0.0) * secular_dt
    node = orbit["longitudeOfAscendingNodeRad"] + orbit.get("longitudeOfAscendingNodeRateRadPerS", 0.0) * dt
    argp = orbit["argumentOfPeriapsisRad"] + orbit.get("argumentOfPeriapsisRateRadPerS", 0.0) * dt
    n = orbit["meanMotionRadPerS"]
    mean_anomaly = orbit["meanAnomalyAtEpochRad"] + n * dt
    ecc_anomaly = solve_kepler(mean_anomaly, e)
    x = a * (math.cos(ecc_anomaly) - e)
    y = a * math.sqrt(1.0 - e * e) * math.sin(ecc_anomaly)
    co, so, cn, sn, ci, si = math.cos(argp), math.sin(argp), math.cos(node), math.sin(node), math.cos(inc), math.sin(inc)
    return (
        (co * cn - so * sn * ci) * x + (-so * cn - co * sn * ci) * y,
        (co * sn + so * cn * ci) * x + (-so * sn + co * cn * ci) * y,
        (so * si) * x + (co * si) * y,
    )


def jd_from_calendar(year, month, day):
    if month <= 2:
        year -= 1
        month += 12
    a = year // 100
    b = 2 - a + a // 4
    return math.floor(365.25 * (year + 4716)) + math.floor(30.6001 * (month + 1)) + day + b - 1524.5


def seconds_since_j2000(jd):
    return (jd - J2000_JD) * DAY_S


def lon_lat_dist(v):
    x, y, z = v
    r = math.sqrt(x * x + y * y + z * z)
    return math.atan2(y, x), math.asin(z / r), r


def angle_diff(a, b):
    return abs(math.remainder(a - b, 2.0 * math.pi))


def earth_pole_deviation_deg(pck, t_cy):
    """Angle between Earth's linear IAU pole and the mean pole of date from the IAU 1976 precession (Lieske et al. 1977,
    as in Source/UniverseExplorer/Simulation/RueEclipseGround.cpp) at t_cy Julian centuries from J2000."""
    ra, dec = pck["BODY399_POLE_RA"], pck["BODY399_POLE_DEC"]
    alpha = (ra[0] + ra[1] * t_cy) * DEG
    delta = (dec[0] + dec[1] * t_cy) * DEG
    linear = (math.cos(delta) * math.cos(alpha), math.cos(delta) * math.sin(alpha), math.sin(delta))
    arcsec = DEG / 3600.0
    zeta = (2306.2181 * t_cy + 0.30188 * t_cy ** 2 + 0.017998 * t_cy ** 3) * arcsec
    theta = (2004.3109 * t_cy - 0.42665 * t_cy ** 2 - 0.041833 * t_cy ** 3) * arcsec
    # Third row of P = R3(-z) R2(theta) R3(-zeta): the pole of date in J2000 equatorial axes (z drops out).
    mean = (math.sin(theta) * math.cos(zeta), -math.sin(theta) * math.sin(zeta), math.cos(theta))
    cos_angle = sum(a * b for a, b in zip(linear, mean))
    return math.degrees(math.acos(max(-1.0, min(1.0, cos_angle))))


# ----------------------------------------------------------------------------- build
def build():
    approx_html = (SOURCES / "jpl_ssd_approx_pos.html").read_text(encoding="utf-8")
    table1 = parse_standish_table1(approx_html)
    accuracy = parse_standish_accuracy(approx_html)
    pck = parse_spice_text_kernel((SOURCES / "naif_pck00011.tpc").read_text(encoding="utf-8", errors="replace"))
    gm = parse_spice_text_kernel((SOURCES / "naif_gm_de440.tpc").read_text(encoding="utf-8", errors="replace"))
    rings = parse_ring_edges((SOURCES / "nssdc_satringfact.html").read_text(encoding="utf-8", errors="replace"))

    valid_from = seconds_since_j2000(jd_from_calendar(1800, 1, 1))
    valid_to = seconds_since_j2000(jd_from_calendar(2051, 1, 1))
    # The rotation validity span must keep Earth's linear pole close to the precessing mean pole (worst at the edges).
    pole_deviation_deg = max(earth_pole_deviation_deg(pck, t) for t in (-ROTATION_VALIDITY_CENTURIES, ROTATION_VALIDITY_CENTURIES))

    standish_prov = lambda name: provenance(
        "jpl_ssd_approx_pos.html", "JPL Solar System Dynamics: Approximate Positions of the Planets (E.M. Standish), Table 1",
        f"Table 1, row '{name}'", NASA_TERMS, "au, deg, au/Cy, deg/Cy", "Mean ecliptic and equinox of J2000", "J2000.0 (JD 2451545.0 TDB)",
        "a[m] = a[au]*149597870700; angles deg->rad; omega = varpi - Omega; M0 = L - varpi; "
        "mean motion n = (dL/dt - dvarpi/dt); rates per Julian century -> per second (/3155760000). "
        "Valid 1800-2050 AD per source.")
    pck_prov = lambda naif_id: provenance(
        "naif_pck00011.tpc", "NAIF generic PCK pck00011.tpc (IAU WGCCRE 2015 rotation elements, radii)",
        f"BODY{naif_id}_POLE_RA/POLE_DEC/PM/RADII", NASA_TERMS, "deg, deg/Cy, deg/day, km", "ICRF (J2000 equator)",
        "J2000.0 TDB", "Linear terms plus periodic nutation/precession terms (BODYnnn_NUT_PREC_RA/DEC/PM with the system ' BODYn_NUT_PREC_ANGLES phase polynomials); quadratic PM terms omitted. "
        "Angles deg->rad; rates per century or per day -> per second; radii km->m; mean radius = (a*b*c)^(1/3).")
    gm_prov = lambda naif_id: provenance(
        "naif_gm_de440.tpc", "NAIF generic PCK gm_de440.tpc (DE440 GM values)", f"BODY{naif_id}_GM", NASA_TERMS,
        "km^3/s^2", "n/a", "n/a", "GM km^3/s^2 -> m^3/s^2 (x1e9); mass = GM / G with G = 6.67430e-11 (CODATA 2018), derived.")

    # Presentation (illustrative, authored here; not science): sRGB colours and style hints.
    presentation = {
        "sol": {"style": "star", "colorSrgb": "#FFF2D6", "secondaryColorSrgb": "#FFB86B"},
        "mercury": {"style": "rocky", "colorSrgb": "#8F8A84", "secondaryColorSrgb": "#5E5A55"},
        "venus": {"style": "cloudy", "colorSrgb": "#E8D6A7", "secondaryColorSrgb": "#C9AE73", "atmosphereSrgb": "#F5E6B8", "atmosphereStrength": 0.6},
        "earth": {"style": "earthlike", "colorSrgb": "#2E5FA8", "secondaryColorSrgb": "#4E7A3A", "atmosphereSrgb": "#6EA8FF", "atmosphereStrength": 0.8},
        "moon": {"style": "rocky", "colorSrgb": "#9A9A96", "secondaryColorSrgb": "#6C6C68"},
        "mars": {"style": "rocky", "colorSrgb": "#B8542A", "secondaryColorSrgb": "#7A3218", "atmosphereSrgb": "#E8A27A", "atmosphereStrength": 0.25},
        "jupiter": {"style": "gas-giant", "colorSrgb": "#D9C7A2", "secondaryColorSrgb": "#A4744E", "atmosphereSrgb": "#F0E2C4", "atmosphereStrength": 0.3},
        "saturn": {"style": "gas-giant", "colorSrgb": "#E3D3A4", "secondaryColorSrgb": "#C2A56C", "atmosphereSrgb": "#F3E7C6", "atmosphereStrength": 0.3},
        "uranus": {"style": "ice-giant", "colorSrgb": "#A6DCE6", "secondaryColorSrgb": "#8CC6D2", "atmosphereSrgb": "#C9F0F5", "atmosphereStrength": 0.4},
        "neptune": {"style": "ice-giant", "colorSrgb": "#4A6FE0", "secondaryColorSrgb": "#3456B8", "atmosphereSrgb": "#7FA0FF", "atmosphereStrength": 0.4},
    }

    planets = [
        # id, name, Table-1 row, NAIF body id, Horizons target used for validation, tags
        ("mercury", "Mercury", "Mercury", 199, "1", ["planet", "terrestrial"]),
        ("venus", "Venus", "Venus", 299, "2", ["planet", "terrestrial", "retrograde-rotation"]),
        ("earth", "Earth", "EM Bary", 399, "3", ["planet", "terrestrial", "habitable-zone"]),
        ("mars", "Mars", "Mars", 499, "4", ["planet", "terrestrial"]),
        ("jupiter", "Jupiter", "Jupiter", 599, "5", ["planet", "gas-giant"]),
        ("saturn", "Saturn", "Saturn", 699, "6", ["planet", "gas-giant", "rings"]),
        ("uranus", "Uranus", "Uranus", 799, "7", ["planet", "ice-giant", "retrograde-rotation"]),
        ("neptune", "Neptune", "Neptune", 899, "8", ["planet", "ice-giant"]),
    ]

    def physical(obj, naif_id):
        radii_km = pck[f"BODY{naif_id}_RADII"]
        obj["radii"] = {"equatorialAM": radii_km[0] * 1e3, "equatorialBM": radii_km[1] * 1e3, "polarM": radii_km[2] * 1e3}
        obj["meanRadiusM"] = (radii_km[0] * radii_km[1] * radii_km[2]) ** (1.0 / 3.0) * 1e3
        gm_si = gm[f"BODY{naif_id}_GM"][0] * 1e9
        obj["gravitationalParameterM3S2"] = gm_si
        obj["massKg"] = gm_si / G_SI
        obj["source"] = {**pck_prov(naif_id), "sourceIdentifier": f"BODY{naif_id}_RADII; BODY{naif_id}_GM (gm_de440.tpc)",
                         "transformationNotes": "Radii from pck00011 (km->m, mean radius = (a*b*c)^(1/3)); " + gm_prov(naif_id)["transformationNotes"]}

    def periodic_terms(naif_id):
        """IAU periodic (nutation/precession) terms: RA += a*sin(theta), Dec += d*cos(theta), W += w*sin(theta)."""
        system = naif_id // 100 if naif_id >= 100 else None
        coefficients = [pck.get(f"BODY{naif_id}_NUT_PREC_{kind}", []) for kind in ("RA", "DEC", "PM")]
        if system is None or not any(any(c != 0.0 for c in values) for values in coefficients):
            return []
        angles = pck[f"BODY{system}_NUT_PREC_ANGLES"]
        stride = int(pck.get(f"BODY{system}_MAX_PHASE_DEGREE", [1])[0]) + 1
        terms = []
        for index in range(len(angles) // stride):
            ra, dec, pm = (values[index] if index < len(values) else 0.0 for values in coefficients)
            if ra == 0.0 and dec == 0.0 and pm == 0.0:
                continue
            phase = angles[index * stride:(index + 1) * stride] + [0.0, 0.0]
            terms.append({
                "phaseRad": phase[0] * DEG,
                "phaseRateRadPerS": phase[1] * DEG / JULIAN_CENTURY_S,
                "phaseQuadraticRadPerS2": (phase[2] if stride > 2 else 0.0) * DEG / JULIAN_CENTURY_S ** 2,
                "raAmplitudeRad": ra * DEG,
                "decAmplitudeRad": dec * DEG,
                "pmAmplitudeRad": pm * DEG,
            })
        return terms

    def rotation(naif_id):
        ra = pck[f"BODY{naif_id}_POLE_RA"]
        dec = pck[f"BODY{naif_id}_POLE_DEC"]
        pm = pck[f"BODY{naif_id}_PM"]
        terms = periodic_terms(naif_id)
        source = pck_prov(naif_id)
        span = {}
        if ra[1] != 0.0 or dec[1] != 0.0:
            span = {"validFromSecondsSinceJ2000": -ROTATION_VALIDITY_CENTURIES * JULIAN_CENTURY_S,
                    "validToSecondsSinceJ2000": ROTATION_VALIDITY_CENTURIES * JULIAN_CENTURY_S}
            source["transformationNotes"] += (
                f" Validity span J2000 +/- {ROTATION_VALIDITY_CENTURIES:g} Julian centuries (project choice: the IAU quotes 0.1 deg accuracy "
                f"without a span; over it Earth's linear pole stays within {EARTH_POLE_TOLERANCE_DEG:g} deg of the IAU 1976 precession). "
                "Outside it the linear pole terms are held at the span's edges; W and the periodic terms keep running.")
        return {
            "model": "iau-linear",
            "referenceFrame": "icrf",
            "epochSecondsSinceJ2000": 0.0,
            "poleRightAscensionRad": ra[0] * DEG,
            "poleRightAscensionRateRadPerS": ra[1] * DEG / JULIAN_CENTURY_S,
            "poleDeclinationRad": dec[0] * DEG,
            "poleDeclinationRateRadPerS": dec[1] * DEG / JULIAN_CENTURY_S,
            "primeMeridianRad": pm[0] * DEG,
            "rotationRateRadPerS": pm[1] * DEG / DAY_S,
            **({"periodicTerms": terms} if terms else {}),
            **span,
            "classification": "approximate",
            "source": source,
        }

    # M8: mean temperatures (NSSDC fact sheet; 1-bar level for the giants) and the Sun's nominal Teff.
    factsheet = SOURCES / "m8" / "nssdc_planetary_factsheet.html"
    temperatures_c = parse_nssdc_mean_temperatures(factsheet.read_text(encoding="utf-8", errors="replace")) if factsheet.exists() else {}

    def temperature_block(column, kind):
        return {
            "meanK": round(temperatures_c[column] + 273.15, 2),
            "kind": kind,
            "classification": "observed",
            "source": provenance("m8/nssdc_planetary_factsheet.html", "NSSDCA Planetary Fact Sheet (D.R. Williams)",
                                 f"'Mean Temperature (C)' row, column {column}", NASA_TERMS, "degC", "n/a", "n/a",
                                 "degC -> K (+273.15). NSSDC gives the mean surface temperature for solid bodies and the "
                                 "temperature at the 1-bar pressure level for the giant planets."),
        }

    def state_vector(horizons_id, center):
        """JPL Horizons geometric state of the body's system barycentre at J2000.0, plus that barycentre's
        total GM (initial conditions for the optional N-body mode)."""
        horizons_file = f"body_{horizons_id}.txt"
        text = (SOURCES / "horizons" / horizons_file).read_text()
        target = re.search(r"Target body name:\s*(.+?)\s*\{", text)
        system_gm = gm[f"BODY{horizons_id}_GM"][0] * 1e9
        for jd, x, y, z, vx, vy, vz in parse_horizons_csv(text):
            if abs(jd - J2000_JD) < 1e-9:
                return {
                    "epochSecondsSinceJ2000": 0.0,
                    "referenceFrame": "ecliptic-j2000",
                    "center": center,
                    "positionM": [x * 1e3, y * 1e3, z * 1e3],
                    "velocityMPerS": [vx * 1e3, vy * 1e3, vz * 1e3],
                    "systemGravitationalParameterM3S2": system_gm,
                    "classification": "observed",
                    "source": provenance("horizons/" + horizons_file, "JPL Horizons (DE441) geometric state vector",
                                         f"{horizons_file} ({target.group(1) if target else 'target ' + str(horizons_id)}), JD 2451545.0 TDB",
                                         NASA_TERMS, "km, km/s", "Ecliptic of J2000.0", "J2000.0 TDB",
                                         "km -> m, km/s -> m/s. Centre: " + ("the Sun (500@10)" if center == "sol" else "Earth's centre (500@399)") + ". systemGravitationalParameterM3S2 = "
                                         f"BODY{horizons_id}_GM from NAIF gm_de440.tpc (km^3/s^2 x 1e9): the total GM of the "
                                         "barycentre this state describes (planet plus satellites)."),
                }
        raise ValueError(f"{horizons_file}: no J2000.0 row")

    objects = []
    sun = {"id": "sol", "name": "Sun", "objectType": "star", "parentId": None, "classification": "derived",
           "tags": ["star", "g-type", "solar-system"]}
    physical(sun, 10)
    sun["rotation"] = rotation(10)
    sun["presentation"] = {**presentation["sol"], "classification": "fictional"}
    if temperatures_c:
        sun["temperature"] = {
            "meanK": SUN_TEFF_K, "kind": "effective", "classification": "observed",
            "source": {"sourceName": "IAU 2015 Resolution B3 (nominal solar values)", "sourceIdentifier": "nominal Teff = 5772 K",
                       "sourceUrl": "https://www.iau.org/static/resolutions/IAU2015_English.pdf",
                       "license": "IAU resolution (factual value); credit the IAU.", "originalUnit": "K",
                       "referenceFrame": "n/a", "referenceEpoch": "n/a", "transformationNotes": "Nominal value, no transformation."},
        }
    objects.append(sun)

    reports = []
    vectors = []
    for object_id, name, row_name, naif_id, horizons_id, tags in planets:
        row = table1[row_name]
        v, r = row["value"], row["rate_per_cy"]
        orbit = {
            "model": "keplerian-mean-elements",
            "referenceFrame": "ecliptic-j2000",
            "epochSecondsSinceJ2000": 0.0,
            "semiMajorAxisM": v["a_au"] * AU_M,
            "eccentricity": v["e"],
            "inclinationRad": v["i_deg"] * DEG,
            "longitudeOfAscendingNodeRad": v["node_deg"] * DEG,
            "argumentOfPeriapsisRad": (v["varpi_deg"] - v["node_deg"]) * DEG,
            "meanAnomalyAtEpochRad": math.remainder((v["L_deg"] - v["varpi_deg"]) * DEG, 2 * math.pi),
            "meanMotionRadPerS": (r["L_deg"] - r["varpi_deg"]) * DEG / JULIAN_CENTURY_S,
            "semiMajorAxisRateMPerS": r["a_au"] * AU_M / JULIAN_CENTURY_S,
            "eccentricityRatePerS": r["e"] / JULIAN_CENTURY_S,
            "inclinationRateRadPerS": r["i_deg"] * DEG / JULIAN_CENTURY_S,
            "longitudeOfAscendingNodeRateRadPerS": r["node_deg"] * DEG / JULIAN_CENTURY_S,
            "argumentOfPeriapsisRateRadPerS": (r["varpi_deg"] - r["node_deg"]) * DEG / JULIAN_CENTURY_S,
            "validFromSecondsSinceJ2000": valid_from,
            "validToSecondsSinceJ2000": valid_to,
            "classification": "approximate",
            "source": standish_prov(row_name),
        }
        if orbit["inclinationRad"] < 0.0:
            # Same orbit, conventional range i in [0, pi]: (i, Omega, omega, di/dt) -> (-i, Omega + pi, omega - pi, -di/dt).
            orbit["inclinationRad"] = -orbit["inclinationRad"]
            orbit["inclinationRateRadPerS"] = -orbit["inclinationRateRadPerS"]
            orbit["longitudeOfAscendingNodeRad"] = math.remainder(orbit["longitudeOfAscendingNodeRad"] + math.pi, 2 * math.pi)
            orbit["argumentOfPeriapsisRad"] = math.remainder(orbit["argumentOfPeriapsisRad"] - math.pi, 2 * math.pi)
            orbit["source"] = {**orbit["source"], "transformationNotes": orbit["source"]["transformationNotes"] +
                               " Source inclination is negative; stored in the equivalent form (-i, Omega + 180 deg, omega - 180 deg, -di/dt)."}
        obj = {"id": object_id, "name": name, "objectType": "planet", "parentId": "sol", "classification": "approximate", "tags": tags}
        physical(obj, naif_id)
        obj["orbit"] = orbit
        obj["rotation"] = rotation(naif_id)
        obj["presentation"] = {**presentation[object_id], "classification": "fictional"}
        if temperatures_c:
            obj["temperature"] = temperature_block(name.upper(), "1-bar level" if "gas-giant" in tags or "ice-giant" in tags else "surface")
        obj["stateVector"] = state_vector(horizons_id, "sol")
        if object_id == "earth":
            orbit["source"]["transformationNotes"] += (" Earth is placed on the Earth-Moon barycentre orbit "
                                                      "(offset of Earth's centre from the barycentre, ~4700 km, is ignored).")
        if object_id == "saturn":
            obj["rings"] = {
                "innerRadiusM": rings["C inner edge"], "outerRadiusM": rings["A outer edge"],
                "bands": [
                    {"name": "C", "innerRadiusM": rings["C inner edge"], "outerRadiusM": rings["C outer edge"]},
                    {"name": "B", "innerRadiusM": rings["B inner edge"], "outerRadiusM": rings["B outer edge"]},
                    {"name": "A", "innerRadiusM": rings["A inner edge"], "outerRadiusM": rings["A outer edge"]},
                ],
                "classification": "observed",
                "source": provenance("nssdc_satringfact.html", "NSSDCA Saturnian Rings Fact Sheet", "Radius(km) column, C/B/A ring edges",
                                     NASA_TERMS, "km", "Saturn equatorial plane", "n/a", "km -> m. Rings lie in Saturn's equatorial plane."),
            }
        objects.append(obj)

        # Validate the reference implementation against Horizons (heliocentric, ecliptic J2000).
        tol = accuracy[row_name]
        for jd, x, y, z, vx, vy, vz in parse_horizons_csv((SOURCES / "horizons" / f"body_{horizons_id}.txt").read_text())[:]:
            t = seconds_since_j2000(jd)
            truth = (x * 1e3, y * 1e3, z * 1e3)
            model = propagate(orbit, t)
            lon_m, lat_m, d_m = lon_lat_dist(model)
            lon_t, lat_t, d_t = lon_lat_dist(truth)
            reports.append((name, jd, angle_diff(lon_m, lon_t) / DEG * 3600, abs(lat_m - lat_t) / DEG * 3600, abs(d_m - d_t) / 1e3, tol))
            vectors.append({"catalogId": object_id, "horizonsTarget": horizons_id, "horizonsCenter": "500@10",
                            "jdTdb": jd, "secondsSinceJ2000": t, "positionM": list(truth), "velocityMPerS": [vx * 1e3, vy * 1e3, vz * 1e3],
                            "referenceModelPositionM": list(model),
                            "tolerance": {"lonArcsec": ACCURACY_FACTOR * tol["lonArcsec"], "latArcsec": ACCURACY_FACTOR * tol["latArcsec"],
                                          "distanceM": ACCURACY_FACTOR * tol["distanceKm"] * 1e3,
                                          "basis": f"{ACCURACY_FACTOR:g} x JPL nominal error, 1800-2050 AD (approx_pos.html Accuracy table); see import report"}})

    # ---- Moon: mean elements fitted to Horizons osculating elements (1990-2030, 10-day steps).
    moon_rows = parse_horizons_csv((SOURCES / "horizons" / "moon_elements_1990_2030.txt").read_text())
    # columns after JD: EC, QR, IN, OM, W, Tp, N, MA, TA, A, AD, PR
    t_days = [row[0] - J2000_JD for row in moon_rows]

    def unwrap(values_deg):
        # Raw sums (e.g. OM + W + MA) span 0..1080 deg; reduce to [0, 360) before unwrapping.
        out, offset, prev = [], 0.0, None
        for value in (v % 360.0 for v in values_deg):
            if prev is not None:
                step = value + offset - prev
                if step > 180.0:
                    offset -= 360.0
                elif step < -180.0:
                    offset += 360.0
            out.append(value + offset)
            prev = out[-1]
        return out

    def linear_fit(xs, ys):
        n = len(xs)
        mx, my = sum(xs) / n, sum(ys) / n
        sxx = sum((x - mx) ** 2 for x in xs)
        sxy = sum((x - mx) * (y - my) for x, y in zip(xs, ys))
        slope = sxy / sxx
        return my - slope * mx, slope  # intercept at t=0 (J2000), slope per day

    node_deg = unwrap([row[4] for row in moon_rows])
    varpi_deg = unwrap([row[4] + row[5] for row in moon_rows])
    meanlon_deg = unwrap([row[4] + row[5] + row[8] for row in moon_rows])
    node0, node_rate = linear_fit(t_days, node_deg)
    varpi0, varpi_rate = linear_fit(t_days, varpi_deg)
    l0, l_rate = linear_fit(t_days, meanlon_deg)
    moon_orbit = {
        "model": "keplerian-mean-elements",
        "referenceFrame": "ecliptic-j2000",
        "epochSecondsSinceJ2000": 0.0,
        "semiMajorAxisM": sum(row[10] for row in moon_rows) / len(moon_rows) * 1e3,
        "eccentricity": sum(row[1] for row in moon_rows) / len(moon_rows),
        "inclinationRad": sum(row[3] for row in moon_rows) / len(moon_rows) * DEG,
        "longitudeOfAscendingNodeRad": math.remainder(node0 * DEG, 2 * math.pi),
        "argumentOfPeriapsisRad": math.remainder((varpi0 - node0) * DEG, 2 * math.pi),
        "meanAnomalyAtEpochRad": math.remainder((l0 - varpi0) * DEG, 2 * math.pi),
        "meanMotionRadPerS": (l_rate - varpi_rate) * DEG / DAY_S,
        "longitudeOfAscendingNodeRateRadPerS": node_rate * DEG / DAY_S,
        "argumentOfPeriapsisRateRadPerS": (varpi_rate - node_rate) * DEG / DAY_S,
        "validFromSecondsSinceJ2000": seconds_since_j2000(jd_from_calendar(1990, 1, 1)),
        "validToSecondsSinceJ2000": seconds_since_j2000(jd_from_calendar(2030, 1, 1)),
        "classification": "derived",
        "source": provenance("horizons/moon_elements_1990_2030.txt", "JPL Horizons (DE441) osculating elements of the Moon (301) wrt Earth (399)",
                             "EPHEM_TYPE=ELEMENTS, 1990-01-01..2030-01-01, 10 d", NASA_TERMS, "km, deg", "Ecliptic of J2000.0", "J2000.0 TDB",
                             "Mean elements fitted by linear least squares to unwrapped node, longitude of perigee and mean longitude "
                             f"({len(moon_rows)} samples); a, e, i = sample means. Periodic perturbations (evection, variation, "
                             "annual equation) are not modelled: expect errors of order 1-2 deg in longitude."),
    }
    moon = {"id": "moon", "name": "Moon", "objectType": "moon", "parentId": "earth", "classification": "approximate", "tags": ["moon", "tidally-locked"]}
    physical(moon, 301)
    moon["orbit"] = moon_orbit
    moon["rotation"] = rotation(301)
    moon["presentation"] = {**presentation["moon"], "classification": "fictional"}
    if temperatures_c:
        moon["temperature"] = temperature_block("MOON", "surface")
        # Geocentric J2000 state (relative to Earth's centre): lets the N-body mode integrate the Moon on its own.
        moon["stateVector"] = state_vector(301, "earth")
    objects.insert(4, moon)  # after Earth

    moon_errors = []
    for jd, x, y, z, vx, vy, vz in parse_horizons_csv((SOURCES / "horizons" / "body_301.txt").read_text()):
        t = seconds_since_j2000(jd)
        truth = (x * 1e3, y * 1e3, z * 1e3)
        model = propagate(moon_orbit, t)
        error_m = math.dist(model, truth)
        moon_errors.append((jd, error_m))
        vectors.append({"catalogId": "moon", "horizonsTarget": "301", "horizonsCenter": "500@399", "jdTdb": jd, "secondsSinceJ2000": t,
                        "positionM": list(truth), "velocityMPerS": [vx * 1e3, vy * 1e3, vz * 1e3],
                        "referenceModelPositionM": list(model),
                        "tolerance": {"positionM": MOON_TOLERANCE_M, "basis": "Fitted mean lunar elements omit periodic perturbations "
                                      "(evection 1.27 deg, variation 0.66 deg, annual 0.19 deg); bound 25,000 km (~3.7 deg)"}})

    catalog = {
        "schemaVersion": 2,
        "datasetId": "rue.solar-system.jpl",
        "classification": "approximate",
        "description": ("Sun, eight planets and the Moon from public NASA/JPL/NAIF sources. Orbits are JPL approximate "
                        "Keplerian mean elements (valid 1800-2050); rotation uses the linear IAU WGCCRE terms. "
                        "Presentation blocks are illustrative only."),
        "epoch": "J2000.0 TDB (JD 2451545.0)",
        "generator": {"script": "Tools/Data/build_solar_system_catalog.py", "version": SCRIPT_VERSION},
        "objects": objects,
        "notes": [
            "Positions are heliocentric (planets) or geocentric (Moon) in the mean ecliptic and equinox of J2000.",
            "Earth follows the Earth-Moon barycentre orbit; the ~4700 km offset of Earth's centre is ignored.",
            "Rotation models include the IAU periodic nutation/precession terms; quadratic prime-meridian terms are omitted.",
            "Masses are derived from GM using G = 6.67430e-11 (CODATA 2018).",
        ],
    }

    out_catalog = ROOT / "Content" / "Data" / "Catalogs" / "solar_system.json"
    out_vectors = ROOT / "Data" / "TestVectors" / "horizons_state_vectors.json"
    out_report = ROOT / "Data" / "Reports" / "solar_system_import_report.md"
    for path in (out_catalog, out_vectors, out_report):
        path.parent.mkdir(parents=True, exist_ok=True)
    out_catalog.write_text(json.dumps(catalog, indent=2) + "\n", encoding="utf-8")
    out_vectors.write_text(json.dumps({
        "description": "JPL Horizons (DE441) geometric state vectors, ecliptic & mean equinox of J2000, TDB.",
        "source": {"files": sorted(k for k in MANIFEST_BY_FILE if "/horizons/body_" in k), "license": NASA_TERMS},
        "vectors": vectors}, indent=2) + "\n", encoding="utf-8")

    lines = [
        "# Solar-system catalog import report", "",
        f"Generated by `Tools/Data/build_solar_system_catalog.py` v{SCRIPT_VERSION} from the files in `Data/Sources/manifest.json`.", "",
        "## Sources", "", "| File | Retrieved (UTC) | SHA-256 |", "|---|---|---|",
    ]
    for entry in MANIFEST["files"]:
        lines.append(f"| `{entry['file']}` | {entry['retrievedUtc']} | `{entry['sha256'][:16]}…` |")
    lines += ["", "## Validation of the orbit model against JPL Horizons (DE441)", "",
              "Reference implementation in this script (same formulation as the C++ propagator). Error columns are model minus Horizons; "
              "'JPL nominal' is the published 1800-2050 accuracy of the approximate elements.", "",
              "| Body | JD (TDB) | Longitude error (arcsec) | Latitude error (arcsec) | Distance error (km) | JPL nominal (lon/lat arcsec, km) | Worst error / nominal |",
              "|---|---|---|---|---|---|---|"]
    worst_ratio = 0.0
    for name, jd, lon_err, lat_err, dist_err, tol in reports:
        ratio = max(lon_err / tol["lonArcsec"], lat_err / tol["latArcsec"], dist_err / tol["distanceKm"])
        worst_ratio = max(worst_ratio, ratio)
        lines.append(f"| {name} | {jd:.1f} | {lon_err:.1f} | {lat_err:.2f} | {dist_err:.0f} | {tol['lonArcsec']:.0f}/{tol['latArcsec']:.0f}, {tol['distanceKm']:.0f} | {ratio:.2f} |")
    lines += ["", f"Worst error / nominal ratio: **{worst_ratio:.2f}** (acceptance: <= {ACCURACY_FACTOR:g}). JPL quotes nominal (typical) errors; "
              "the approximate elements were fitted to DE405 while Horizons now serves DE441, and Neptune is the worst case.", "",
              "## Moon (fitted mean elements) against Horizons", "", "| JD (TDB) | Position error (km) |", "|---|---|"]
    for jd, err in moon_errors:
        lines.append(f"| {jd:.1f} | {err / 1e3:.0f} |")
    lines += ["", "## Known approximations", ""] + [f"- {note}" for note in catalog["notes"]]
    out_report.write_text("\n".join(lines) + "\n", encoding="utf-8")

    print(f"catalog: {out_catalog.relative_to(ROOT)} ({len(objects)} objects)")
    print(f"vectors: {out_vectors.relative_to(ROOT)} ({len(vectors)} vectors)")
    print(f"report : {out_report.relative_to(ROOT)}; worst planet error/nominal = {worst_ratio:.2f}; "
          f"moon max error = {max(e for _, e in moon_errors) / 1e3:.0f} km")
    spanned = [obj["id"] for obj in objects if "validFromSecondsSinceJ2000" in obj.get("rotation", {})]
    print(f"rotation: {', '.join(spanned)} (linear pole terms) valid J2000 +/- {ROTATION_VALIDITY_CENTURIES:g} Julian centuries; "
          f"Earth's linear pole within {pole_deviation_deg:.3f} deg of the IAU 1976 precession at the edges (limit {EARTH_POLE_TOLERANCE_DEG:g} deg)")
    moon_ok = max(e for _, e in moon_errors) <= MOON_TOLERANCE_M
    pole_ok = pole_deviation_deg <= EARTH_POLE_TOLERANCE_DEG
    return 0 if worst_ratio <= ACCURACY_FACTOR and moon_ok and pole_ok else 1


if __name__ == "__main__":
    sys.exit(build())
