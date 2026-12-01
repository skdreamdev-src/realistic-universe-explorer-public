# Data Dictionary

## Common object fields

| Field | Type | Meaning |
|---|---|---|
| id | string | Stable globally unique identifier |
| name | string | Display name |
| objectType | enum | galaxy, nebula, cluster (M7, ADR-025), star, planet, moon, asteroid, spacecraft |
| parentId | string/null | Parent object or frame |
| classification | enum | observed, derived, approximate, procedural, fictional |
| source | object/null | Provenance record |
| dataVersion | integer | Schema version |
| tags | string[] | Search/filter tags |

## Units

Use explicit unit suffixes in serialized keys or a unit metadata object. Preferred internal conventions:
- distance: meters (m)
- mass: kilograms (kg)
- time: seconds (s)
- angle: radians (rad)
- temperature: kelvin (K)
- luminosity: watts (W) or documented solar-luminosity multiple
- velocity: meters per second (m/s)

Do not mix AU, km, m, degrees, and radians without explicit conversion.

## Provenance record

- sourceName
- sourceIdentifier
- sourceUrl
- retrievalDate
- license
- originalUnit
- referenceFrame
- referenceEpoch
- transformationNotes
- uncertainty / confidence if available

## Objects outside the star system (schema v2 blocks, M7)

Galaxies, nebulae and clusters are placed by their sky position, not by an orbit (`Content/Data/Catalogs/deep_sky.json`, built by `Tools/Data/build_deep_sky_catalog.py`). Each block carries its own `classification` and `source`.

| Block | Fields | Meaning |
|---|---|---|
| astrometry | referenceFrame (`icrs`), rightAscensionRad, declinationRad, distanceM, distanceUncertaintyM (optional) | ICRS J2000 position and distance from the Sun. Excludes `orbit` and `parentId`. Proper motions are not modelled |
| photometry | apparentMagnitudeV | Integrated V magnitude |
| morphology | model (barred-spiral, spiral, lenticular, elliptical, irregular, emission-nebula, planetary-nebula, supernova-remnant, open-cluster, globular-cluster), angularMajorAxisRad, angularMinorAxisRad, positionAngleRad, visualRadiusM | Size and orientation on the sky. The particle imagery generated from it is illustrative |

## Advanced-simulation data (M8)

Schema v2 object blocks (each with its own `classification` and `source`):

| Block | Fields | Meaning |
|---|---|---|
| temperature | meanK, kind (`surface`, `1-bar level`, `effective`) | Mean temperature (the boards' "Avg Temp"); NSSDC fact sheet, or the IAU nominal effective temperature for the Sun |
| stateVector | epochSecondsSinceJ2000, referenceFrame (`ecliptic-j2000`), center (must equal `parentId`), positionM [3], velocityMPerS [3], systemGravitationalParameterM3S2 | JPL Horizons state of the object's system barycentre relative to its parent, and that barycentre's total GM (N-body initial conditions) |

Dataset level (schema v2): `externalParents` lists IDs, defined in another dataset, that this dataset's objects may name as `parentId`. The catalog accepts the dataset only when they are already loaded (`fictional_station.json` names `earth`).

Other files (each strictly validated by its own loader, with provenance and generator):

| File | Schema | Content |
|---|---|---|
| `Content/Data/Time/leap_seconds.json` | `rue.leap-seconds` v1 | IERS TAI − UTC entries (`mjd`, `taiMinusUtcS`) since 1972-01-01 and the table's expiry |
| `Content/Data/Ephemerides/moon_geocentric_1950_2050.json` | `rue.ephemeris-table` v1 | `body`, `center`, `referenceFrame`, `timeScale` (TDB), `startSecondsSinceJ2000`, `stepS`, `count`, `interpolation` (`cubic-hermite`), rows `[xM, yM, zM, vxMPerS, vyMPerS, vzMPerS]` |
| `Content/Data/Catalogs/bright_stars.json` | `rue.star-catalog` v1 | Columns `hip, raDeg, decDeg, vmag, parallaxMas, parallaxErrorMas, bv` (null when absent); Hipparcos, V < 6.5, ICRS J1991.25 |
| `Content/Data/Catalogs/named_stars.json` | schema v2 dataset | IAU-named stars as `star` objects with astrometry (1000 / parallax) and photometry; IDs `hip.<n>` |
| `Content/Data/Catalogs/fictional_station.json` | schema v2 dataset | One `spacecraft` object, classified fictional, invented orbit around `earth` |

## Schema versioning

Every file declares `schemaVersion`. Importers must validate required fields and reject unsupported future versions with a useful error. Migration must be explicit and tested.
