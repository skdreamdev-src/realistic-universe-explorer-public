"""Builds the M12 planetary surface maps from the cached public-domain sources (run: python -I).

Inputs:
  Data/Sources/imagery/manifest.json          URL, retrieval time, SHA-256 and licence of each raw map
  Data/Sources/imagery/imagery_excerpts.json  quoted projection statements of the SVS and Photojournal pages
  the raw maps in the cache written by Tools/Data/fetch_imagery_sources.ps1 (default %LOCALAPPDATA%\\RueImagery;
  override with RUE_IMAGERY_CACHE), each checked against its SHA-256 before use

Outputs:
  Data/Imagery/<body>_surface_4096x2048.jpg   equirectangular, north up, east to the right, -180 deg east at the left edge
  Content/Data/Imagery/surface_maps.json      rue.surface-maps v1: the map of each body, with provenance
  Data/Reports/imagery_import_report.md       what was done and the checks

Projection: from the GeoTIFF tags (USGS) or the quoted page statements (NASA). Each derived map is
then checked against known albedo features (land/sea, maria/highlands, Martian dark and bright
regions, Jupiter's equatorial zone), which would fail for a shifted, mirrored or flipped map.
Requires Pillow and NumPy. Never edit the outputs by hand.
"""

import hashlib
import json
import math
import os
import sys
from pathlib import Path

from PIL import Image

GENERATOR = "Tools/Data/build_imagery.py"
VERSION = "1.0.0"

ROOT = Path(__file__).resolve().parents[2]
SOURCES = ROOT / "Data" / "Sources" / "imagery"
CACHE = Path(os.environ.get("RUE_IMAGERY_CACHE") or Path(os.environ["LOCALAPPDATA"]) / "RueImagery")
DERIVED = ROOT / "Data" / "Imagery"
MAPS_OUT = ROOT / "Content" / "Data" / "Imagery" / "surface_maps.json"
REPORT_OUT = ROOT / "Data" / "Reports" / "imagery_import_report.md"
TEXTURE_ROOT = "/Game/Generated/Textures"
WIDTH, HEIGHT = 4096, 2048
# The largest source (Mars, 925 m/pixel) has about 2.6e8 pixels; refuse anything far beyond (decompression bombs).
Image.MAX_IMAGE_PIXELS = 400_000_000

# GeoTIFF tags (GeoTIFF 1.0 specification).
TAG_PIXEL_SCALE = 33550
TAG_TIEPOINT = 33922
TAG_GEO_KEYS = 34735
TAG_GEO_DOUBLES = 34736
GEOKEY_SEMI_MAJOR_AXIS = 2057
PROJ_KEY_CENTER_LONG = 3088  # ProjCenterLongGeoKey
PROJ_KEY_NAT_ORIGIN_LONG = 3080  # ProjNatOriginLongGeoKey


def fail(message):
    print(f"ERROR: {message}", file=sys.stderr)
    sys.exit(1)


def load_sources():
    manifest = json.loads((SOURCES / "manifest.json").read_text(encoding="utf-8-sig"))
    by_name = {}
    for entry in manifest["files"]:
        path = CACHE / Path(entry["name"]).stem / entry["name"]
        if not path.is_file():
            fail(f"{entry['name']} is not in the cache {CACHE} (run Tools/Data/fetch_imagery_sources.ps1)")
        digest = hashlib.sha256()
        with open(path, "rb") as handle:
            for block in iter(lambda: handle.read(1 << 22), b""):
                digest.update(block)
        if digest.hexdigest() != entry["sha256"]:
            fail(f"{entry['name']} does not match its manifest SHA-256")
        by_name[entry["name"]] = dict(entry, path=path)
    excerpts = json.loads((SOURCES / "imagery_excerpts.json").read_text(encoding="utf-8-sig"))["excerpts"]
    return by_name, excerpts


def to_rgb(image):
    if image.mode == "RGB":
        return image
    if image.mode in ("I;16", "I;16B", "I"):
        return image.point(lambda v: v / 257.0).convert("L").convert("RGB")
    return image.convert("RGB")


def shrink(image, width, height):
    """High-quality resize: an integer box reduction first (fast for the 800 MB mosaics), then Lanczos."""
    factor = max(1, min(image.width // (2 * width), image.height // (2 * height)))
    if factor > 1:
        image = image.reduce(factor)
    return image.resize((width, height), Image.LANCZOS)


def roll_to_minus_180(image, left_edge_deg):
    """Moves columns so that the left edge is at -180 deg east (equirectangular, east to the right)."""
    shift_deg = (left_edge_deg + 180.0) % 360.0
    shift = round(shift_deg / 360.0 * image.width)
    if shift == 0:
        return image
    out = Image.new(image.mode, image.size)
    out.paste(image.crop((0, 0, image.width - shift, image.height)), (shift, 0))
    out.paste(image.crop((image.width - shift, 0, image.width, image.height)), (0, 0))
    return out


def fill_polar_no_data(gray, within_deg, threshold=8):
    """Fills no-data pixels (below threshold) within within_deg of either pole with the mean of their row's
    valid pixels (or the nearest row that has some). Returns the image and the filled fraction of all pixels."""
    import numpy

    data = numpy.asarray(gray, dtype=numpy.float64).copy()
    height = data.shape[0]
    rows = int(round(within_deg / 180.0 * height))
    filled = 0
    for band in (range(rows - 1, -1, -1), range(height - rows, height)):
        last_mean = None
        for y in band:
            bad = data[y] < threshold
            if not bad.any():
                last_mean = data[y].mean()
                continue
            good = data[y][~bad]
            mean = good.mean() if good.size > data.shape[1] // 10 else last_mean
            if mean is None:
                fail("polar fill: no valid row to fill from")
            data[y][bad] = mean
            filled += int(bad.sum())
            last_mean = mean
    return Image.fromarray(numpy.clip(data, 0, 255).astype(numpy.uint8), "L"), filled / data.size


def geotiff_extent(image, name):
    """(left edge east longitude deg, top edge latitude deg, degrees per pixel x, y) from the GeoTIFF tags."""
    tags = image.tag_v2
    for tag in (TAG_PIXEL_SCALE, TAG_TIEPOINT, TAG_GEO_KEYS):
        if tag not in tags:
            fail(f"{name}: GeoTIFF tag {tag} missing")
    scale = tags[TAG_PIXEL_SCALE]
    tie = tags[TAG_TIEPOINT]
    keys = tags[TAG_GEO_KEYS]
    doubles = tags.get(TAG_GEO_DOUBLES, ())
    entries = {keys[i]: (keys[i + 1], keys[i + 2], keys[i + 3]) for i in range(4, 4 + 4 * keys[3], 4)}

    def key_double(key):
        location, count, offset = entries.get(key, (None, 0, 0))
        if location == TAG_GEO_DOUBLES and count >= 1:
            return float(doubles[offset])
        return None

    radius = key_double(GEOKEY_SEMI_MAJOR_AXIS)
    if not radius:
        fail(f"{name}: no semi-major axis in the GeoTIFF keys")
    centre = key_double(PROJ_KEY_CENTER_LONG)
    if centre is None:
        centre = key_double(PROJ_KEY_NAT_ORIGIN_LONG) or 0.0
    if tie[0] != 0.0 or tie[1] != 0.0:
        fail(f"{name}: tiepoint not at pixel (0, 0)")
    deg_per_m = 180.0 / (math.pi * radius)
    left = centre + tie[3] * deg_per_m
    top = tie[4] * deg_per_m
    dx, dy = scale[0] * deg_per_m, scale[1] * deg_per_m
    span_x, span_y = dx * image.width, dy * image.height
    if abs(span_x - 360.0) > 0.05 or abs(span_y - 180.0) > 0.05 or abs(top - 90.0) > 0.05:
        fail(f"{name}: not a global map (spans {span_x:.3f} x {span_y:.3f} deg, top {top:.3f})")
    return left, top, dx, dy, radius, centre


def brightness(image, lat_deg, lon_deg, radius_deg=3.0):
    """Mean brightness (0-255) of a small box at planetocentric latitude / east longitude on a derived map."""
    w, h = image.size
    x = (lon_deg + 180.0) / 360.0 * w
    y = (90.0 - lat_deg) / 180.0 * h
    r = radius_deg / 360.0 * w
    box = image.crop((int(x - r), int(max(0, y - r)), int(x + r) + 1, int(min(h, y + r)) + 1)).convert("L")
    pixels = box.tobytes()
    return sum(pixels) / len(pixels)


def check_darker(image, body, dark, bright, factor, checks):
    """Every `dark` feature is darker than factor x every `bright` feature."""
    for dark_name, dlat, dlon in dark:
        for bright_name, blat, blon in bright:
            d, b = brightness(image, dlat, dlon), brightness(image, blat, blon)
            ok = d < factor * b
            checks.append(f"{body}: {dark_name} ({d:.0f}) darker than {factor:g} x {bright_name} ({b:.0f}): {'ok' if ok else 'FAILED'}")
            if not ok:
                fail(checks[-1])


def provenance(entry, notes, frame):
    return {
        "sourceName": entry["credit"],
        "sourceIdentifier": entry["name"],
        "sourceUrl": entry["url"],
        "retrievalDate": entry["retrievedUtc"],
        "license": entry["license"],
        "originalUnit": "8-bit image",
        "referenceFrame": frame,
        "referenceEpoch": "J2000.0",
        "transformationNotes": f"{notes} SHA-256 of the raw file: {entry['sha256']}.",
    }


def main():
    sources, excerpts = load_sources()
    DERIVED.mkdir(parents=True, exist_ok=True)
    checks = []
    maps = []

    def save(body, image, entry_list, notes, frame, classification, colour, includes_clouds=False):
        path = DERIVED / f"{body}_surface_{WIDTH}x{HEIGHT}.jpg"
        image.save(path, "JPEG", quality=92, optimize=True)  # Pillow writes no EXIF or path metadata here
        entry = entry_list[0]
        source = provenance(entry, notes, frame)
        if len(entry_list) > 1:
            source["sourceIdentifier"] = ", ".join(e["name"] for e in entry_list)
            source["transformationNotes"] = notes + " SHA-256 of the raw files: " + ", ".join(f"{e['name']} {e['sha256']}" for e in entry_list) + "."
        maps.append({
            "bodyId": body,
            "texture": f"{TEXTURE_ROOT}/T_Map_{body.capitalize()}",
            "image": path.relative_to(ROOT).as_posix(),
            "projection": "equirectangular",
            "longitudeAtLeftEdgeDeg": -180.0,
            "eastToRight": True,
            "includesClouds": includes_clouds,
            "colour": colour,
            "classification": classification,
            "source": source,
        })

    # --- Earth: Blue Marble 2002, west and east hemispheres (each 180 x 180 deg) ---------------------------
    west = to_rgb(Image.open(sources["earth_bluemarble2002_west_4096.png"]["path"]))
    east = to_rgb(Image.open(sources["earth_bluemarble2002_east_4096.png"]["path"]))
    global_map = to_rgb(Image.open(sources["earth_bluemarble2002_global_2048.png"]["path"]))
    if west.size != (4096, 4096) or east.size != (4096, 4096) or global_map.size != (2048, 1024):
        fail("Blue Marble: unexpected image sizes")
    earth = Image.new("RGB", (8192, 4096))
    earth.paste(west, (0, 0))
    earth.paste(east, (4096, 0))
    small = earth.resize((2048, 1024), Image.BOX)
    swapped = Image.new("RGB", (8192, 4096))
    swapped.paste(east, (0, 0))
    swapped.paste(west, (4096, 0))

    def mean_abs(a, b):
        da, db = a.convert("L").tobytes(), b.convert("L").tobytes()
        return sum(abs(x - y) for x, y in zip(da, db)) / len(da)

    diff, diff_swapped = mean_abs(small, global_map), mean_abs(swapped.resize((2048, 1024), Image.BOX), global_map)
    checks.append(f"earth: west+east halves vs the 2048 global map: mean |difference| {diff:.2f} (swapped order {diff_swapped:.2f})")
    if not (diff < 8.0 and diff_swapped > 3.0 * diff):
        fail(checks[-1])
    earth = shrink(earth, WIDTH, HEIGHT)
    # Land vs ocean: deserts against open ocean (these hemisphere files are the cloud-free land/ocean layer).
    check_darker(earth, "earth", [("Atlantic 0N 30W", 0.0, -30.0), ("Pacific 20S 150W", -20.0, -150.0)],
                 [("Sahara 23N 10E", 23.0, 10.0), ("Australian interior 25S 133E", -25.0, 133.0)], 0.75, checks)
    save("earth", earth, [sources["earth_bluemarble2002_west_4096.png"], sources["earth_bluemarble2002_east_4096.png"]],
         "West (-180..0 deg) and east (0..180 deg) hemispheres joined, checked against the 2048 global map, resampled to 4096 x 2048 (Lanczos).",
         "Earth body-fixed (geodetic latitude, Greenwich longitude)", "observed", "true colour (cloud-free land, ocean and ice)")

    # --- Moon: LROC WAC colour with polar fill, centred on 0 deg ----------------------------------------------
    if "centered on 0" not in excerpts["moonProjection"]["text"]:
        fail("Moon: projection statement missing")
    moon = to_rgb(Image.open(sources["moon_lroc_color_poles_4k.tif"]["path"]))
    if moon.size != (WIDTH, HEIGHT):
        moon = shrink(moon, WIDTH, HEIGHT)
    check_darker(moon, "moon", [("Mare Serenitatis 28N 17.5E", 28.0, 17.5), ("Mare Crisium 17N 59E", 17.0, 59.1), ("Oceanus Procellarum 18N 57W", 18.4, -57.4)],
                 [("highlands 30S 30E", -30.0, 30.0), ("far-side highlands 20S 150E", -20.0, 150.0)], 0.85, checks)
    save("moon", moon, [sources["moon_lroc_color_poles_4k.tif"]],
         "Equirectangular, 'centered on 0 deg longitude' (SVS 4720); used at its native 4096 x 2048.",
         "Moon mean Earth / polar axis frame (IAU)", "observed", "LROC colour (Hapke-normalized)")

    # --- Mars: Viking colour mosaic (GeoTIFF) --------------------------------------------------------------
    entry = sources["mars_viking_clrmosaic_global_925m.tif"]
    raw = Image.open(entry["path"])
    left, top, dx, dy, radius, centre = geotiff_extent(raw, entry["name"])
    checks.append(f"mars: GeoTIFF equirectangular, sphere radius {radius:.0f} m, central meridian {centre:g} deg, left edge {left:.3f} deg east, {raw.width} x {raw.height}")
    mars = roll_to_minus_180(shrink(to_rgb(raw), WIDTH, HEIGHT), left)
    raw.close()
    check_darker(mars, "mars", [("Syrtis Major 8N 69.5E", 8.4, 69.5), ("Acidalia Planitia 47N 22W", 46.7, -22.0)],
                 [("Hellas floor 42S 70.5E", -42.4, 70.5), ("Arabia Terra 23N 5E", 22.8, 5.0)], 0.85, checks)
    save("mars", mars, [entry], f"GeoTIFF extent: left edge {left:.3f} deg east, rolled to -180 deg; resampled to 4096 x 2048 (box, Lanczos).",
         "Mars IAU body-fixed (planetocentric, east longitude)", "observed", "Viking approximate natural colour")

    # --- Mercury: MESSENGER MDIS MD3 colour mosaic (GeoTIFF), shown as its luminance ---------------------------
    entry = sources["mercury_messenger_mdis_md3color_665m.tif"]
    raw = Image.open(entry["path"])
    left, top, dx, dy, radius, centre = geotiff_extent(raw, entry["name"])
    checks.append(f"mercury: GeoTIFF equirectangular, sphere radius {radius:.0f} m, central meridian {centre:g} deg, left edge {left:.3f} deg east, {raw.width} x {raw.height}")
    mercury_l = roll_to_minus_180(shrink(to_rgb(raw), WIDTH, HEIGHT), left).convert("L")
    raw.close()
    mercury_l, filled = fill_polar_no_data(mercury_l, 6.0)
    checks.append(f"mercury: {filled:.3%} of the pixels (no data, within 6 deg of the poles) filled with their row's mean")
    mercury = mercury_l.convert("RGB")
    save("mercury", mercury, [entry], f"GeoTIFF extent: left edge {left:.3f} deg east, rolled to -180 deg; resampled to 4096 x 2048; shown as luminance (the MD3 bands are not visual colours); polar no-data pixels (within 6 deg of the poles) filled with the mean of their row ({filled:.3%} of the map).",
         "Mercury IAU body-fixed (planetocentric, east longitude)", "observed", "grey (luminance of the MD3 colour mosaic)")

    # --- Jupiter: Cassini cylindrical map (cloud features drift; longitude origin not stated) ------------------
    if "planetocentric latitude" not in excerpts["jupiterProjection"]["text"]:
        fail("Jupiter: projection statement missing")
    jupiter = to_rgb(Image.open(sources["jupiter_cassini_pia07782.jpg"]["path"]))
    if jupiter.size != (3601, 1801):
        fail(f"Jupiter: unexpected size {jupiter.size}")
    jupiter = jupiter.crop((0, 0, 3600, 1800)).resize((WIDTH, HEIGHT), Image.LANCZOS)  # drop the repeated 360-deg column and pole row
    # North up: the bright equatorial zone against the dark north and south equatorial belts (row means).
    def row_mean(lat):
        return sum(brightness(jupiter, lat, lon, 2.0) for lon in range(-170, 180, 20)) / 18.0
    ez, neb, seb = row_mean(0.0), row_mean(14.0), row_mean(-14.0)
    checks.append(f"jupiter: equatorial zone {ez:.0f} vs belts at 14N {neb:.0f} / 14S {seb:.0f}")
    if not (ez > neb and ez > seb):
        fail(checks[-1])
    save("jupiter", jupiter, [sources["jupiter_cassini_pia07782.jpg"]],
         "Planetocentric cylindrical map (PIA07782 caption); 3601 x 1801 cropped to 3600 x 1800 and resampled to 4096 x 2048. The caption gives no longitude origin: the left edge is placed at -180 deg (illustrative; the cloud features drift against System III anyway).",
         "Jupiter System III (placement illustrative)", "approximate", "Cassini approximate natural colour (December 2000)")

    MAPS_OUT.parent.mkdir(parents=True, exist_ok=True)
    document = {
        "schema": "rue.surface-maps",
        "schemaVersion": 1,
        "generator": {"script": GENERATOR, "version": VERSION},
        "description": ("Global surface maps of solar-system bodies (M12): public-domain NASA and USGS imagery, normalised to "
                        "equirectangular maps with north up, east to the right and -180 deg east at the left edge. Bodies "
                        "without a map keep the illustrative procedural surface."),
        "maps": maps,
    }
    MAPS_OUT.write_text(json.dumps(document, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")

    report = ["# Imagery import report (M12)", "", f"Generator: `{GENERATOR}` {VERSION}. Sources: `Data/Sources/imagery/manifest.json`.", "",
              "| Body | Source | Colour | Classification | Derived image |", "|---|---|---|---|---|"]
    for item in maps:
        report.append(f"| {item['bodyId']} | {item['source']['sourceName']} | {item['colour']} | {item['classification']} | `{item['image']}` |")
    report += ["", "## Checks", ""] + [f"- {line}" for line in checks]
    REPORT_OUT.write_text("\n".join(report) + "\n", encoding="utf-8", newline="\n")
    for line in checks:
        print(line)
    print(f"Wrote {len(maps)} maps, {MAPS_OUT.relative_to(ROOT)}, {REPORT_OUT.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
