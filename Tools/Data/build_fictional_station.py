"""Writes Content/Data/Catalogs/fictional_station.json (run: python -I Tools/Data/build_fictional_station.py).

The design boards ask for a space station in Earth orbit. It is a fictional object (classification
"fictional" throughout, "(fictional)" in its name) drawn with the Blender asset SM_Space_Station_LOD0
(Tools/Blender/scripts/make_space_station_v002.py). Its orbit is invented: circular, 600 km above
the equatorial radius, 47 degrees to the equator. The catalog stores orbits in the mean ecliptic and
equinox of J2000, so the equatorial elements are rotated by the J2000 obliquity here. The mean motion
is left to the parent's GM (two-body; no J2 nodal drift). The dataset names Earth as an external
parent (schema v2 "externalParents"), so it must load after the solar-system catalog.
This file is ASCII only.
"""

import json
import math
from pathlib import Path

GENERATOR = "Tools/Data/build_fictional_station.py"
VERSION = "1.0.0"
ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "Content" / "Data" / "Catalogs" / "fictional_station.json"

EARTH_EQUATORIAL_RADIUS_M = 6378137.0       # catalog value (IAU / NAIF pck00011)
OBLIQUITY_J2000_RAD = math.radians(84381.406 / 3600.0)  # IAU 2006 obliquity at J2000
EPOCH_S = 849268800.0                        # 2026-11-30 00:00:00 TDB (the scenario start)

# Invented equatorial elements.
ALTITUDE_M = 600000.0
ECCENTRICITY = 0.0005
INCLINATION_EQ_DEG = 47.0
NODE_EQ_DEG = 120.0
PERIGEE_EQ_DEG = 0.0
MEAN_ANOMALY_DEG = 0.0


def equatorial_to_ecliptic(v):
    x, y, z = v
    c, s = math.cos(OBLIQUITY_J2000_RAD), math.sin(OBLIQUITY_J2000_RAD)
    return (x, c * y + s * z, -s * y + c * z)


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def dot(a, b):
    return sum(p * q for p, q in zip(a, b))


def ecliptic_elements():
    i, node, peri = (math.radians(d) for d in (INCLINATION_EQ_DEG, NODE_EQ_DEG, PERIGEE_EQ_DEG))
    normal = (math.sin(i) * math.sin(node), -math.sin(i) * math.cos(node), math.cos(i))
    perigee = (math.cos(node) * math.cos(peri) - math.sin(node) * math.sin(peri) * math.cos(i),
               math.sin(node) * math.cos(peri) + math.cos(node) * math.sin(peri) * math.cos(i),
               math.sin(peri) * math.sin(i))
    n = equatorial_to_ecliptic(normal)
    p = equatorial_to_ecliptic(perigee)
    inclination = math.acos(max(-1.0, min(1.0, n[2])))
    node_ecl = math.atan2(n[0], -n[1])
    ascending = (math.cos(node_ecl), math.sin(node_ecl), 0.0)
    argument = math.atan2(dot(p, cross(n, ascending)), dot(p, ascending))
    return inclination, node_ecl % (2.0 * math.pi), argument


def main():
    inclination, node, argument = ecliptic_elements()
    provenance = {
        "sourceName": "Realistic Universe Explorer: fictional design (design boards, ADR-023)",
        "sourceIdentifier": "Tessera Station; mesh SM_Space_Station_LOD0 (Tools/Blender/scripts/make_space_station_v002.py 2.0.0)",
        "license": "Original work of this project; no third-party assets or data.",
        "originalUnit": "m, rad",
        "referenceFrame": "Earth equator and equinox of J2000 (invented elements), rotated to the mean ecliptic of J2000",
        "referenceEpoch": "2026-11-30 00:00:00 TDB",
        "transformationNotes": (f"Invented: altitude {ALTITUDE_M / 1000:.0f} km above the equatorial radius, e = {ECCENTRICITY}, "
                                f"i = {INCLINATION_EQ_DEG} deg, node = {NODE_EQ_DEG} deg, perigee = {PERIGEE_EQ_DEG} deg to the equator; "
                                "rotated by the J2000 obliquity (84381.406 arcsec). Mean motion from Earth's GM (two-body)."),
    }
    station = {
        "id": "fictional.tessera-station",
        "name": "Tessera Station (fictional)",
        "objectType": "spacecraft",
        "parentId": "earth",
        "classification": "fictional",
        "tags": ["fictional", "station", "illustrative"],
        "meanRadiusM": 38.45,
        "source": provenance,
        "orbit": {
            "model": "keplerian",
            "referenceFrame": "ecliptic-j2000",
            "epochSecondsSinceJ2000": EPOCH_S,
            "semiMajorAxisM": EARTH_EQUATORIAL_RADIUS_M + ALTITUDE_M,
            "eccentricity": ECCENTRICITY,
            "inclinationRad": inclination,
            "longitudeOfAscendingNodeRad": node,
            "argumentOfPeriapsisRad": argument,
            "meanAnomalyAtEpochRad": math.radians(MEAN_ANOMALY_DEG),
            "classification": "fictional",
            "source": provenance,
        },
    }
    dataset = {
        "schemaVersion": 2,
        "datasetId": "rue.fictional.stations",
        "classification": "fictional",
        "description": "A fictional space station in Earth orbit (design boards). Not a real spacecraft; invented orbit.",
        "epoch": "2026-11-30 00:00:00 TDB",
        "generator": {"script": GENERATOR, "version": VERSION},
        "externalParents": ["earth"],
        "objects": [station],
        "notes": ["Every value in this dataset is invented for presentation; nothing here is observed.",
                  "Half the station's largest extent (76.9 m solar truss) is stored as meanRadiusM for picking and markers."],
    }
    OUT.write_text(json.dumps(dataset, indent=2) + "\n", encoding="utf-8")
    print(f"Wrote {OUT.relative_to(ROOT)}: i_ecl = {math.degrees(inclination):.4f} deg, node_ecl = {math.degrees(node):.4f} deg, "
          f"argument of perigee = {math.degrees(argument):.4f} deg")


if __name__ == "__main__":
    main()
