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
| astrometry | referenceFrame (`icrs`), rightAscensionRad, declinationRad, distanceM, distanceUncertaintyM (optional); M10 optional, all three or none: properMotionRaCosDecRadPerS, properMotionDecRadPerS, positionEpochSecondsSinceJ2000 | ICRS position and distance from the Sun. Excludes `orbit` and `parentId`. A proper motion (mu_alpha cos delta, mu_delta in rad/s; above 1e-11 rad/s is refused) moves the star from the position epoch as linear space motion (no radial velocity) |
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
| `Content/Data/Catalogs/bright_stars.json` | `rue.star-catalog` v2 | Columns `hip, raDeg, decDeg, vmag, parallaxMas, parallaxErrorMas, bv, pmRaCosDecMasPerYr, pmDecMasPerYr` (null when absent) and `positionEpochSecondsSinceJ2000`; Hipparcos, V < 6.5, ICRS J1991.25. Version 1 (7 columns, no motion) is still read |
| `Content/Data/Catalogs/named_stars.json` | schema v2 dataset | IAU-named stars as `star` objects with astrometry (1000 / parallax, proper motion since M10) and photometry; IDs `hip.<n>` |
| `Data/TestVectors/simbad_high_pm_j2000.json` | `rue.test-vectors.proper-motion` v1 | SIMBAD J2000 positions and proper motions of six high-proper-motion stars, with the Hipparcos motions (tests only) |
| `Data/TestVectors/nasa_solar_eclipse_ground_2021_2030.json` | `rue.test-vectors.solar-eclipse-ground` v1 | NASA Five Millennium Catalog rows 2021–2030: gamma, magnitude, greatest-eclipse latitude/longitude and Sun altitude, path width and central duration (tests only) |
| `Content/Data/Catalogs/fictional_station.json` | schema v2 dataset | One `spacecraft` object, classified fictional, invented orbit around `earth` |

## Galaxy profile: evolved stars (M11)

`rue.galaxy-profile` v1 accepts an optional `evolvedStars` object. The shipped file is `Content/Data/Profiles/rue.profile.galaxy.milkyway.json`, built by `Tools/Data/build_deep_sky_catalog.py` 1.2.0. Without the section, the galaxy is main-sequence only.

| Field | Content |
|---|---|
| model.<name> | `value`, `unit`, `classification`, `source` for: imfSlope, diskAgeGyr, sunMainSequenceLifetimeGyr, postMainSequenceLifetimeFraction, maxWhiteDwarfProgenitorMassSolar, initialFinalMassSlope, initialFinalMassInterceptSolar, chandrasekharMassSolar, whiteDwarfLocalDensityPerPc3, giantEngulfmentStellarRadii, whiteDwarfClearedRadiusAu. Each is range-checked, and the initial-final mass relation must stay below the Chandrasekhar mass |
| whiteDwarfCooling | `massSolar`, `classification`, `source`; `rows` of `ageGyr`, `logLuminositySolar`, `logSurfaceGravityCgs` (and `temperatureK` for reference). Ages must increase and luminosities fall from row to row |
| giantLuminosityFunction | `binWidthDex`, `classification`, `source`; `bins` of `index`, `logLuminosityMinSolar` (= index × width), `logLuminosityMaxSolar`, `densityPerPc3` (at the Sun), `stars`, `logTemperatureMeanK`, `logTemperatureSigma` |

Star IDs of the procedural galaxy have the form `proc.<galaxy key>.<p><n>.c<x>_<y>_<z>.k<i>`:
- `p` = `b` for a main-sequence luminosity decade, `g` for a red-giant bin, `w` for a white-dwarf decade;
- negative numbers are written `n<value>`.

In a system generated around an evolved star, the star object is tagged `red-giant` or `white-dwarf` (main-sequence stars are tagged `main-sequence`), and its mass is the present mass.

## Surface maps (M12)

`Content/Data/Imagery/surface_maps.json` (`rue.surface-maps` v1) is built by `Tools/Data/build_imagery.py` and is presentation data: it decides how a body is drawn, never its physical properties. Each entry of `maps` has:

| Field | Content |
|---|---|
| bodyId | ID of a catalog body; at most one map per body |
| texture | Texture package path under `/Game/Generated/Textures/` (imported by `Tools/Unreal/import_textures.py`) |
| image | The derived image in `Data/Imagery/` the texture was imported from |
| projection | `equirectangular` (the only value supported) |
| longitudeAtLeftEdgeDeg, eastToRight | Longitude convention of the image (the shipped maps: −180, true) |
| includesClouds | Whether the image shows clouds. Mapped bodies never get the illustrative cloud shell |
| colour | What the colours are, e.g. "true colour (cloud-free land, ocean and ice)", "grey (luminance ...)" |
| classification | `observed`, `derived`, `approximate` or `fictional` (Jupiter: `approximate` placement) |
| source | Provenance record: sourceName, sourceUrl, license, retrievalDate, transformationNotes (with the raw file's SHA-256) |

The raw downloads are listed in `Data/Sources/imagery/manifest.json` (URL, retrieval time, SHA-256, size, licence) and are kept in a local cache, not in the repository.

## Terrain relief (M13)

`Content/Data/Imagery/relief_maps.json` (`rue.relief-maps` v1) is built by `Tools/Data/build_relief.py` from public-domain elevation models. Like the surface maps it is presentation data, but its elevation grids also set the surface the ship lands on. Each entry of `maps` has:

| Field | Content |
|---|---|
| bodyId | ID of a catalog body; at most one relief map per body |
| normalTexture, normalImage | Slope map texture under `/Game/Generated/Textures/` and the PNG in `Data/Imagery/` it was imported from (linear BC5) |
| slopeEncoding, maxSlope | `signed-square`: R and G hold the east and north slopes dh/ds as slope = sign(c) c² maxSlope with c = 2 v − 1 (maxSlope = tan 60°); B completes a unit vector |
| heightGrid | Elevation grid, a path under `Content/Data/` (staged with the game): int16 little endian, metres above the datum, row 0 at the north edge |
| heightGridWidth, heightGridHeight | Grid size (twice as wide as high; the shipped grids: 1440 × 720, 0.25° cells) |
| heightGridSha256 | SHA-256 of the grid file |
| longitudeAtLeftEdgeDeg, eastToRight | Longitude convention (the shipped maps: −180, true; the material requires it) |
| model | Short name of the elevation model for the UI, e.g. "MGS MOLA laser altimetry" |
| datum, datumRadiusM | What the elevations are measured from: the LOLA and MESSENGER reference spheres (1737.4 km, 2439.4 km) or the MOLA areoid (3396.0 km at the equator) |
| minHeightM, maxHeightM, meanHeightM | Statistics of the grid; the loader refuses a grid that does not reproduce them |
| classification, source | As for surface maps; transformationNotes give each raw file's SHA-256 |

Elevations keep their source datum and are never scaled. They are drawn on the body's mean-radius sphere (surface radius = mean radius + elevation). The raw downloads are listed in `Data/Sources/relief/manifest.json`, with the datum and unit statements quoted in `relief_excerpts.json`.

## Schema versioning

Every file declares `schemaVersion`. Importers must validate required fields and reject unsupported future versions with a useful error. Migration must be explicit and tested.
