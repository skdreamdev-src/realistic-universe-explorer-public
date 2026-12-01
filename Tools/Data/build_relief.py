"""Builds the M13 terrain relief products from the cached public-domain elevation models (run: python -I).

Inputs:
  Data/Sources/relief/manifest.json         URL, retrieval time, SHA-256 and licence of each raw model
  Data/Sources/relief/relief_excerpts.json  quoted datum and unit statements of the SVS and USGS pages
  the raw models in the cache written by Tools/Data/fetch_relief_sources.ps1 (default %LOCALAPPDATA%\\RueImagery;
  override with RUE_IMAGERY_CACHE), each checked against its SHA-256 before use

Outputs (equirectangular, north up, east to the right, -180 deg east at the left edge):
  Data/Imagery/<body>_relief_4096x2048.png       slope map for M_RueBody: R = east slope, G = north slope,
                                                 signed-square encoded (slope = sign(c) c^2 MAX_SLOPE, c = 2 v - 1),
                                                 B = sqrt(1 - R'^2 - G'^2) (a unit vector in code space; the texture
                                                 is imported as a BC5 normal map, which keeps R and G)
  Content/Data/Imagery/<body>_height_1440x720.r16 elevation grid for the flight model and the near-surface patch:
                                                 int16 little endian, metres above the model's datum, row 0 = north
  Content/Data/Imagery/relief_maps.json          rue.relief-maps v1: the products of each body, with provenance
  Data/Reports/relief_import_report.md           what was done and the checks

Elevations keep the source datum (LOLA and the MESSENGER DEM: reference spheres; MOLA: the areoid) and
are never scaled: slopes are the true ones at the map's resolution. Each product is checked against
known features (the Moon's highest and lowest points, Olympus Mons, Hellas, large craters and basins
deeper than their rims), which would fail for a shifted, mirrored or flipped model.
Requires Pillow and NumPy. Never edit the outputs by hand.
"""

import hashlib
import json
import math
import os
import re
import sys
from pathlib import Path

import numpy
from PIL import Image

GENERATOR = "Tools/Data/build_relief.py"
VERSION = "1.0.0"

ROOT = Path(__file__).resolve().parents[2]
SOURCES = ROOT / "Data" / "Sources" / "relief"
CACHE = Path(os.environ.get("RUE_IMAGERY_CACHE") or Path(os.environ["LOCALAPPDATA"]) / "RueImagery")
DERIVED = ROOT / "Data" / "Imagery"
CONTENT = ROOT / "Content" / "Data" / "Imagery"
MAPS_OUT = CONTENT / "relief_maps.json"
REPORT_OUT = ROOT / "Data" / "Reports" / "relief_import_report.md"
TEXTURE_ROOT = "/Game/Generated/Textures"
WIDTH, HEIGHT = 4096, 2048
GRID_W, GRID_H = 1440, 720
# Slope encoding range: tan(60 deg). Steeper slopes (rare at these resolutions) are clipped and counted.
MAX_SLOPE = math.tan(math.radians(60.0))
# Within 3 deg of the poles the east spacing is floored at its value at 87 deg latitude (the equirectangular
# rows there are a few metres long and their pixels come from interpolated polar data).
MIN_COS_LAT = math.cos(math.radians(87.0))
# The Mercury DEM has about 2.65e8 pixels; refuse anything far beyond (decompression bombs).
Image.MAX_IMAGE_PIXELS = 300_000_000

TAG_PIXEL_SCALE = 33550
TAG_TIEPOINT = 33922
TAG_GEO_KEYS = 34735
TAG_GEO_DOUBLES = 34736
TAG_GDAL_METADATA = 42112
TAG_GDAL_NODATA = 42113
GEOKEY_SEMI_MAJOR_AXIS = 2057
PROJ_KEY_CENTER_LONG = 3088
PROJ_KEY_NAT_ORIGIN_LONG = 3080


def fail(message):
    print(f"ERROR: {message}", file=sys.stderr)
    sys.exit(1)


def cache_path(name):
    """One cache directory per download, named after the file with its extension (fetch_relief_sources.ps1)."""
    stem, suffix = os.path.splitext(name)
    return CACHE / (stem + suffix.replace(".", "_")) / name


def sha256_of(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 22), b""):
            digest.update(block)
    return digest.hexdigest()


def load_sources():
    manifest = json.loads((SOURCES / "manifest.json").read_text(encoding="utf-8-sig"))
    by_name = {}
    for entry in manifest["files"]:
        path = cache_path(entry["name"])
        if not path.is_file():
            fail(f"{entry['name']} is not in the cache {CACHE} (run Tools/Data/fetch_relief_sources.ps1)")
        if sha256_of(path) != entry["sha256"]:
            fail(f"{entry['name']} does not match its manifest SHA-256")
        by_name[entry["name"]] = dict(entry, path=path)
    excerpts = json.loads((SOURCES / "relief_excerpts.json").read_text(encoding="utf-8-sig"))["excerpts"]
    return by_name, excerpts


# --- Resampling and geometry -------------------------------------------------------------------------------

def block_mean(data, factor_x, factor_y):
    h, w = data.shape
    if w % factor_x or h % factor_y:
        fail(f"block_mean: {w} x {h} is not divisible by {factor_x} x {factor_y}")
    return data.reshape(h // factor_y, factor_y, w // factor_x, factor_x).mean(axis=(1, 3))


def area_resample(data, width, height):
    """Area-weighted resampling: an integer block mean first, then Pillow's box filter on 32-bit floats."""
    h, w = data.shape
    if w % width == 0 and h % height == 0:
        return block_mean(data, w // width, h // height)
    factor = max(1, min(w // width, h // height))
    if factor > 1 and w % factor == 0 and h % factor == 0:
        data = block_mean(data, factor, factor)
    image = Image.fromarray(numpy.ascontiguousarray(data, dtype=numpy.float32), "F")
    return numpy.asarray(image.resize((width, height), Image.BOX), dtype=numpy.float64)


def roll_to_minus_180(data, left_edge_deg):
    """Moves columns so that the left edge is at -180 deg east (equirectangular, east to the right)."""
    w = data.shape[1]
    shift = (left_edge_deg + 180.0) % 360.0 / 360.0 * w
    if abs(shift - round(shift)) > 1e-3:
        fail(f"roll: a left edge of {left_edge_deg} deg is not a whole number of columns at width {w}")
    return numpy.roll(data, int(round(shift)) % w, axis=1)


def latitudes(height):
    return 90.0 - (numpy.arange(height) + 0.5) * 180.0 / height


def longitudes(width):
    return -180.0 + (numpy.arange(width) + 0.5) * 360.0 / width


def slopes(heights_m, radius_m):
    """East and north slopes (dh/ds, dimensionless) by central differences on the sphere of the datum radius."""
    h, w = heights_m.shape
    cos_lat = numpy.maximum(numpy.cos(numpy.radians(latitudes(h))), MIN_COS_LAT)[:, None]
    east_step = 2.0 * radius_m * cos_lat * (2.0 * math.pi / w)
    slope_e = (numpy.roll(heights_m, -1, axis=1) - numpy.roll(heights_m, 1, axis=1)) / east_step
    north = numpy.vstack([heights_m[:1], heights_m[:-1]])   # row y - 1 is north of row y
    south = numpy.vstack([heights_m[1:], heights_m[-1:]])
    rows = numpy.full((h, 1), 2.0)
    rows[0] = rows[-1] = 1.0
    slope_n = (north - south) / (rows * radius_m * (math.pi / h))
    return slope_e, slope_n


def encode_slope(slope):
    """Signed-square code in [0, 255]: more precision for the gentle slopes that dominate the terminator."""
    clipped = numpy.clip(slope / MAX_SLOPE, -1.0, 1.0)
    code = numpy.sign(clipped) * numpy.sqrt(numpy.abs(clipped))
    return numpy.clip(numpy.round((code * 0.5 + 0.5) * 255.0), 0, 255).astype(numpy.uint8)


def decode_slope(value):
    code = value.astype(numpy.float64) / 255.0 * 2.0 - 1.0
    return numpy.sign(code) * code * code * MAX_SLOPE


def great_circle_deg(lat1, lon1, lat2, lon2):
    p1, p2 = numpy.radians(lat1), numpy.radians(lat2)
    dl = numpy.radians(lon2 - lon1)
    c = numpy.sin(p1) * numpy.sin(p2) + numpy.cos(p1) * numpy.cos(p2) * numpy.cos(dl)
    return numpy.degrees(numpy.arccos(numpy.clip(c, -1.0, 1.0)))


def distance_field(shape, lat_deg, lon_deg):
    h, w = shape
    return great_circle_deg(latitudes(h)[:, None], longitudes(w)[None, :], lat_deg, lon_deg)


def check(condition, text, checks):
    checks.append(f"{text}: {'ok' if condition else 'FAILED'}")
    if not condition:
        fail(checks[-1])


def check_extreme(heights, body, which, lat, lon, within_deg, checks):
    index = numpy.argmax(heights) if which == "highest" else numpy.argmin(heights)
    y, x = numpy.unravel_index(index, heights.shape)
    plat, plon = latitudes(heights.shape[0])[y], longitudes(heights.shape[1])[x]
    d = float(great_circle_deg(plat, plon, lat, lon))
    check(d <= within_deg, f"{body}: {which} point {heights[y, x]:.0f} m at {plat:.1f}, {plon:.1f} deg lies within {within_deg:g} deg of {lat:g}, {lon:g} (distance {d:.1f})", checks)


def check_basin(heights, body, name, lat, lon, radius_deg, min_depth_m, checks):
    """The floor (within 0.3 radius of the centre) lies at least min_depth_m below the rim zone (1.0 to 1.4 radii)."""
    d = distance_field(heights.shape, lat, lon)
    floor = heights[d <= 0.3 * radius_deg].mean()
    rim = heights[(d >= radius_deg) & (d <= 1.4 * radius_deg)].mean()
    check(rim - floor >= min_depth_m, f"{body}: {name} floor {floor:.0f} m is at least {min_depth_m:.0f} m below its rim zone {rim:.0f} m", checks)


# --- Readers -----------------------------------------------------------------------------------------------

def read_pds_label(path):
    """KEY = VALUE pairs of a PDS3 label (first occurrence wins; units in <> are kept separately)."""
    values = {}
    for line in path.read_text(encoding="ascii", errors="replace").splitlines():
        match = re.match(r"\s*([A-Z_^][A-Z0-9_:]*)\s*=\s*(.*?)\s*$", line)
        if match and match.group(1) not in values:
            values[match.group(1)] = match.group(2).strip('"')
    return values


def label_number(values, key):
    raw = values.get(key)
    if raw is None:
        fail(f"PDS label: {key} missing")
    return float(re.sub(r"<.*?>", "", raw).strip())


def geotiff_extent(image, name):
    """(left edge east longitude deg, top latitude deg, radius m) of a global equirectangular GeoTIFF."""
    tags = image.tag_v2
    for tag in (TAG_PIXEL_SCALE, TAG_TIEPOINT, TAG_GEO_KEYS):
        if tag not in tags:
            fail(f"{name}: GeoTIFF tag {tag} missing")
    scale, tie, keys = tags[TAG_PIXEL_SCALE], tags[TAG_TIEPOINT], tags[TAG_GEO_KEYS]
    doubles = tags.get(TAG_GEO_DOUBLES, ())
    entries = {keys[i]: (keys[i + 1], keys[i + 2], keys[i + 3]) for i in range(4, 4 + 4 * keys[3], 4)}

    def key_double(key):
        location, count, offset = entries.get(key, (None, 0, 0))
        return float(doubles[offset]) if location == TAG_GEO_DOUBLES and count >= 1 else None

    radius = key_double(GEOKEY_SEMI_MAJOR_AXIS)
    if not radius:
        fail(f"{name}: no semi-major axis in the GeoTIFF keys")
    centre = key_double(PROJ_KEY_CENTER_LONG)
    if centre is None:
        centre = key_double(PROJ_KEY_NAT_ORIGIN_LONG) or 0.0
    if tie[0] != 0.0 or tie[1] != 0.0:
        fail(f"{name}: tiepoint not at pixel (0, 0)")
    deg_per_m = 180.0 / (math.pi * radius)
    left, top = centre + tie[3] * deg_per_m, tie[4] * deg_per_m
    span_x, span_y = scale[0] * deg_per_m * image.width, scale[1] * deg_per_m * image.height
    if abs(span_x - 360.0) > 0.05 or abs(span_y - 180.0) > 0.05 or abs(top - 90.0) > 0.05:
        fail(f"{name}: not a global map (spans {span_x:.3f} x {span_y:.3f} deg, top {top:.3f})")
    return left, top, radius


def read_int16_geotiff(image, path, name):
    """Elevations of an uncompressed, contiguous-strip, 16-bit signed GeoTIFF with GDAL scale/offset metadata.
    Pillow decodes signed 16-bit TIFFs as 32-bit integers, so the strips are read directly. Returns
    (values in physical units, scale, offset, no-data value or None, no-data count)."""
    tags = image.tag_v2
    width, height = image.size
    if tags.get(259) != 1 or tags.get(258) != (16,) or tags.get(339) != (2,) or tags.get(277) != 1 or tags.get(284, 1) not in (1, 2):
        fail(f"{name}: not an uncompressed single-band 16-bit signed TIFF")
    offsets, counts = tags[273], tags[279]
    row_bytes = width * 2
    if sum(counts) != width * height * 2 or any(offsets[i] != offsets[0] + i * counts[0] for i in range(len(offsets))) or counts[0] % row_bytes:
        fail(f"{name}: strips are not contiguous rows")
    with open(path, "rb") as handle:
        order = handle.read(2)
    dtype = {b"II": "<i2", b"MM": ">i2"}.get(order)
    if dtype is None:
        fail(f"{name}: unknown TIFF byte order {order!r}")
    raw = numpy.fromfile(path, dtype=dtype, count=width * height, offset=offsets[0]).reshape(height, width)
    meta = str(tags.get(TAG_GDAL_METADATA, ""))
    scale_match = re.search(r'name="SCALE"[^>]*>([^<]+)<', meta)
    offset_match = re.search(r'name="OFFSET"[^>]*>([^<]+)<', meta)
    scale = float(scale_match.group(1)) if scale_match else 1.0
    offset = float(offset_match.group(1)) if offset_match else 0.0
    nodata_tag = tags.get(TAG_GDAL_NODATA)
    nodata = int(float(str(nodata_tag).strip("\x00 "))) if nodata_tag is not None else None
    invalid = int((raw == nodata).sum()) if nodata is not None else 0
    return raw.astype(numpy.float64) * scale + offset, scale, offset, nodata, invalid


# --- Products ----------------------------------------------------------------------------------------------

def provenance(entries, notes, frame):
    first = entries[0]
    return {
        "sourceName": first["credit"],
        "sourceIdentifier": ", ".join(e["name"] for e in entries),
        "sourceUrl": first["url"],
        "retrievalDate": first["retrievedUtc"],
        "license": first["license"],
        "originalUnit": "m",
        "referenceFrame": frame,
        "referenceEpoch": "J2000.0",
        "transformationNotes": notes + " SHA-256 of the raw files: " + ", ".join(f"{e['name']} {e['sha256']}" for e in entries) + ".",
    }


def write_products(body, model, heights_full, datum_radius_m, datum, entries, notes, frame, checks, maps):
    """heights_full: metres above the datum, equirectangular with the left edge at -180 deg."""
    heights = area_resample(heights_full, WIDTH, HEIGHT)
    slope_e, slope_n = slopes(heights, datum_radius_m)
    steep = float(numpy.mean(numpy.hypot(slope_e, slope_n) > MAX_SLOPE))
    code_e, code_n = encode_slope(slope_e), encode_slope(slope_n)
    # B completes a unit vector in code space (as in any normal map), so a renormalising texture build or
    # BC5's reconstruction of B leaves R and G unchanged.
    ce, cn = code_e / 255.0 * 2.0 - 1.0, code_n / 255.0 * 2.0 - 1.0
    code_b = numpy.round((numpy.sqrt(numpy.clip(1.0 - ce * ce - cn * cn, 0.0, 1.0)) * 0.5 + 0.5) * 255.0).astype(numpy.uint8)
    rgb = numpy.dstack([code_e, code_n, code_b])
    normal_path = DERIVED / f"{body}_relief_{WIDTH}x{HEIGHT}.png"
    Image.fromarray(rgb, "RGB").save(normal_path, "PNG", optimize=True)  # Pillow writes no text chunks here
    # Round trip: decoded slopes match the computed ones within the 8-bit step of the encoding.
    decoded = decode_slope(numpy.asarray(Image.open(normal_path))[:, :, 0])
    worst = float(numpy.max(numpy.abs(decoded - numpy.clip(slope_e, -MAX_SLOPE, MAX_SLOPE))[:, :]
                            / (2.0 * numpy.sqrt(numpy.abs(numpy.clip(slope_e, -MAX_SLOPE, MAX_SLOPE)) * MAX_SLOPE) / 127.5 + MAX_SLOPE / 127.5 ** 2)))
    check(worst <= 1.01, f"{body}: slope map round trip within one encoding step (worst {worst:.2f} steps)", checks)
    median_deg = float(numpy.degrees(numpy.arctan(numpy.median(numpy.hypot(slope_e, slope_n)))))
    p99_deg = float(numpy.degrees(numpy.arctan(numpy.percentile(numpy.hypot(slope_e, slope_n), 99.0))))
    checks.append(f"{body}: slopes at {2 * math.pi * datum_radius_m / WIDTH / 1000:.2f} km/pixel: median {median_deg:.2f} deg, 99th percentile {p99_deg:.1f} deg, {steep:.4%} steeper than 60 deg (clipped)")

    grid = numpy.round(area_resample(heights_full, GRID_W, GRID_H))
    if grid.min() < -32768 or grid.max() > 32767:
        fail(f"{body}: elevation grid out of the int16 range")
    grid16 = grid.astype("<i2")
    grid_path = CONTENT / f"{body}_height_{GRID_W}x{GRID_H}.r16"
    grid_path.write_bytes(grid16.tobytes())

    maps.append({
        "bodyId": body,
        "normalTexture": f"{TEXTURE_ROOT}/T_Relief_{body.capitalize()}",
        "normalImage": normal_path.relative_to(ROOT).as_posix(),
        "slopeEncoding": "signed-square",
        "maxSlope": MAX_SLOPE,
        "heightGrid": grid_path.relative_to(ROOT).as_posix(),
        "heightGridWidth": GRID_W,
        "heightGridHeight": GRID_H,
        "heightGridFormat": "int16 little endian, metres above the datum, row 0 = north",
        "heightGridSha256": sha256_of(grid_path),
        "longitudeAtLeftEdgeDeg": -180.0,
        "eastToRight": True,
        "model": model,
        "datum": datum,
        "datumRadiusM": datum_radius_m,
        "minHeightM": int(grid16.min()),
        "maxHeightM": int(grid16.max()),
        "meanHeightM": round(float(grid16.astype(numpy.float64).mean()), 2),
        "classification": "observed",
        "source": provenance(entries, notes, frame),
    })
    return heights


def main():
    sources, excerpts = load_sources()
    DERIVED.mkdir(parents=True, exist_ok=True)
    CONTENT.mkdir(parents=True, exist_ok=True)
    checks, maps = [], []

    # --- Moon: LOLA, float km relative to the 1737.4 km sphere, centred on 0 deg ------------------------------
    for key, needle in (("moonUnits", "floating-point TIFFs in kilometers"), ("moonUnits", "centered on 0"), ("moonDatum", "sphere of radius 1737.4 km")):
        if needle not in excerpts[key]["text"]:
            fail(f"Moon: statement '{needle}' missing from the excerpts")
    entry = sources["moon_lola_ldem_16.tif"]
    with Image.open(entry["path"]) as image:
        if image.mode != "F" or image.size != (5760, 2880):
            fail(f"Moon: unexpected LOLA image {image.mode} {image.size}")
        moon = numpy.asarray(image, dtype=numpy.float64) * 1000.0
    if not numpy.isfinite(moon).all():
        fail("Moon: non-finite elevations")
    checks.append(f"moon: LOLA 5760 x 2880 (16 pixels/degree), {moon.min():.0f} to {moon.max():.0f} m above the 1737.4 km sphere")
    check(-9400 <= moon.min() <= -8500 and 10300 <= moon.max() <= 11000, "moon: range matches LOLA's published extremes (about -9.1 and +10.8 km)", checks)
    check_extreme(moon, "moon", "highest", 5.4, -158.6, 3.0, checks)
    check_extreme(moon, "moon", "lowest", -70.4, -172.3, 6.0, checks)
    heights = write_products("moon", "LRO LOLA laser altimetry", moon, 1737400.0, "sphere of radius 1737.4 km (LOLA reference surface)", [entry],
                             "LOLA ldem_16 (float km, 'centered on 0 deg longitude', SVS 4720) converted to metres; slope map area-resampled to 4096 x 2048, elevation grid block-averaged to 1440 x 720.",
                             "Moon mean Earth / polar axis frame (IAU)", checks, maps)
    check_basin(heights, "moon", "Tycho (43.3S 11.4W, 85 km)", -43.31, -11.36, 1.40, 2000.0, checks)
    check_basin(heights, "moon", "Copernicus (9.6N 20.1W, 96 km)", 9.62, -20.08, 1.58, 2000.0, checks)
    del moon

    # --- Mars: MOLA MEGDR topography (areoid), int16 MSB, 0 deg at the left edge ------------------------------
    label = read_pds_label(sources["mars_mola_megt90n000eb.lbl"]["path"])
    lines, samples = int(label_number(label, "LINES")), int(label_number(label, "LINE_SAMPLES"))
    if (label.get("SAMPLE_TYPE"), int(label_number(label, "SAMPLE_BITS"))) != ("MSB_INTEGER", 16):
        fail("Mars: MEGDR is not 16-bit MSB integers")
    if label_number(label, "MAP_RESOLUTION") != 16.0 or label_number(label, "MAXIMUM_LATITUDE") != 90.0:
        fail("Mars: unexpected MEGDR resolution or extent")
    west = label_number(label, "WESTERNMOST_LONGITUDE")
    scale = label_number(label, "SCALING_FACTOR") if "SCALING_FACTOR" in label else 1.0
    offset = label_number(label, "OFFSET") if "OFFSET" in label else 0.0
    if label.get("POSITIVE_LONGITUDE_DIRECTION", "EAST").upper() != "EAST":
        fail("Mars: MEGDR longitudes are not positive east")
    unit = label.get("UNIT", "")
    checks.append(f"mars: MEGDR label: {samples} x {lines}, 16 pixels/degree, westernmost longitude {west:g} deg, positive east, scale {scale:g}, offset {offset:g}, unit {unit}")
    entry_img, entry_lbl = sources["mars_mola_megt90n000eb.img"], sources["mars_mola_megt90n000eb.lbl"]
    raw = numpy.fromfile(entry_img["path"], dtype=">i2")
    if raw.size != lines * samples:
        fail("Mars: MEGDR size does not match its label")
    mars = roll_to_minus_180(raw.reshape(lines, samples).astype(numpy.float64) * scale + offset, west)
    checks.append(f"mars: {mars.min():.0f} to {mars.max():.0f} m above the areoid")
    check(20500 <= mars.max() <= 21500 and -8500 <= mars.min() <= -7800, "mars: range matches MOLA's published extremes (Olympus Mons about +21.2 km, Hellas about -8.2 km)", checks)
    check_extreme(mars, "mars", "highest", 18.65, -133.8, 2.0, checks)
    check_extreme(mars, "mars", "lowest", -42.4, 70.5, 12.0, checks)
    north = mars[latitudes(lines) > 50.0].mean()
    south = mars[(latitudes(lines) < -20.0) & (latitudes(lines) > -60.0)].mean()
    check(south - north > 3000.0, f"mars: southern highlands (20-60S, mean {south:.0f} m) stand over 3 km above the northern lowlands (50-90N, {north:.0f} m)", checks)
    heights = write_products("mars", "MGS MOLA laser altimetry", mars, 3396000.0, "MOLA areoid (equipotential surface, mean equatorial radius 3396.0 km)", [entry_img, entry_lbl],
                             f"MOLA MEGDR MEGT90N000EB (int16 metres above the areoid, westernmost longitude {west:g} deg) rolled to -180 deg; slope map area-resampled to 4096 x 2048 (slopes on a 3396 km sphere), elevation grid block-averaged to 1440 x 720.",
                             "Mars IAU body-fixed (planetocentric, east longitude)", checks, maps)
    check_basin(heights, "mars", "Argyre (49.7S 44.0W, 1800 km)", -49.7, -44.0, 15.2, 2000.0, checks)
    check_basin(heights, "mars", "Hellas (42.4S 70.5E, 2300 km)", -42.4, 70.5, 19.4, 4000.0, checks)
    del mars, raw

    # --- Mercury: MESSENGER/USGS DEM (GeoTIFF), int16 metres relative to the 2439.4 km sphere ----------------
    for key, needle in (("mercuryDatum", "datum radius of 2439.4 km"), ("mercuryUnits", "Units Meters")):
        if needle not in excerpts[key]["text"]:
            fail(f"Mercury: statement '{needle}' missing from the excerpts")
    entry = sources["mercury_messenger_usgs_dem_665m_v2.tif"]
    with Image.open(entry["path"]) as image:
        left, top, radius = geotiff_extent(image, entry["name"])
        mercury, scale, offset, nodata, invalid = read_int16_geotiff(image, entry["path"], entry["name"])
        size = image.size
    if abs(radius - 2439400.0) > 1.0:
        fail(f"Mercury: GeoTIFF radius {radius} m is not the 2439.4 km datum")
    if invalid:
        fail(f"Mercury: {invalid} no-data pixels (no fill implemented)")
    checks.append(f"mercury: GeoTIFF {size[0]} x {size[1]} int16, GDAL scale {scale:g} and offset {offset:g} (raw values are half-metres), sphere radius {radius:.0f} m, left edge {left:.3f} deg east, no-data value {nodata} ({invalid} pixels)")
    mercury = roll_to_minus_180(mercury, left)
    checks.append(f"mercury: {mercury.min():.0f} to {mercury.max():.0f} m above the 2439.4 km sphere")
    check(-6500 <= mercury.min() <= -4500 and 3500 <= mercury.max() <= 5500, "mercury: range matches the published DEM extremes (about -5.4 and +4.5 km)", checks)
    heights = write_products("mercury", "MESSENGER stereo elevation model (USGS)", mercury, 2439400.0, "sphere of radius 2439.4 km (MESSENGER DEM datum)", [entry],
                             f"USGS MESSENGER global DEM 665 m v2 (int16 x {scale:g} m per GDAL metadata, GeoTIFF left edge {left:.3f} deg east) rolled to -180 deg; slope map area-resampled to 4096 x 2048, elevation grid block-averaged to 1440 x 720.",
                             "Mercury IAU body-fixed (planetocentric, east longitude)", checks, maps)
    check_basin(heights, "mercury", "Rachmaninoff (27.6N 57.6E, 290 km)", 27.6, 57.6, 3.4, 1000.0, checks)
    check_basin(heights, "mercury", "Rembrandt (32.9S 87.9E, 715 km)", -32.9, 87.9, 8.4, 1000.0, checks)
    del mercury

    document = {
        "schema": "rue.relief-maps",
        "schemaVersion": 1,
        "generator": {"script": GENERATOR, "version": VERSION},
        "description": ("Terrain relief of solar-system bodies (M13) from public-domain altimetry and stereo models: a slope "
                        "map per body for shading and an elevation grid for landing and the near-surface patch. Equirectangular, "
                        "north up, east to the right, -180 deg east at the left edge. Elevations are metres above each model's "
                        "datum and are drawn on the body's mean-radius sphere."),
        "maps": maps,
    }
    MAPS_OUT.write_text(json.dumps(document, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")

    report = ["# Relief import report (M13)", "", f"Generator: `{GENERATOR}` {VERSION}. Sources: `Data/Sources/relief/manifest.json`.", "",
              "| Body | Model | Datum | Elevation range (grid) | Slope map | Elevation grid |", "|---|---|---|---|---|---|"]
    for item in maps:
        report.append(f"| {item['bodyId']} | {item['model']} | {item['datum']} | {item['minHeightM']} to {item['maxHeightM']} m | `{item['normalImage']}` | `{item['heightGrid']}` |")
    report += ["", "## Checks", ""] + [f"- {line}" for line in checks]
    REPORT_OUT.write_text("\n".join(report) + "\n", encoding="utf-8", newline="\n")
    for line in checks:
        print(line)
    print(f"Wrote {len(maps)} relief products, {MAPS_OUT.relative_to(ROOT)}, {REPORT_OUT.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
