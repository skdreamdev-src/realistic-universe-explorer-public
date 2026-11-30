# Data Dictionary

## Common object fields

| Field | Type | Meaning |
|---|---|---|
| id | string | Stable globally unique identifier |
| name | string | Display name |
| objectType | enum | galaxy, nebula, star, planet, moon, asteroid, spacecraft |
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

## Schema versioning

Every file declares `schemaVersion`. Importers must validate required fields and reject unsupported future versions with a useful error. Migration must be explicit and tested.
