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

## Schema versioning

Every file declares `schemaVersion`. Importers must validate required fields and reject unsupported future versions with a useful error. Migration must be explicit and tested.
