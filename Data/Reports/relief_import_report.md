# Relief import report (M13)

Generator: `Tools/Data/build_relief.py` 1.0.0. Sources: `Data/Sources/relief/manifest.json`.

| Body | Model | Datum | Elevation range (grid) | Slope map | Elevation grid |
|---|---|---|---|---|---|
| moon | LRO LOLA laser altimetry | sphere of radius 1737.4 km (LOLA reference surface) | -8613 to 10428 m | `Data/Imagery/moon_relief_4096x2048.png` | `Content/Data/Imagery/moon_height_1440x720.r16` |
| mars | MGS MOLA laser altimetry | MOLA areoid (equipotential surface, mean equatorial radius 3396.0 km) | -8038 to 21124 m | `Data/Imagery/mars_relief_4096x2048.png` | `Content/Data/Imagery/mars_height_1440x720.r16` |
| mercury | MESSENGER stereo elevation model (USGS) | sphere of radius 2439.4 km (MESSENGER DEM datum) | -5354 to 4260 m | `Data/Imagery/mercury_relief_4096x2048.png` | `Content/Data/Imagery/mercury_height_1440x720.r16` |

## Checks

- moon: LOLA 5760 x 2880 (16 pixels/degree), -8982 to 10686 m above the 1737.4 km sphere
- moon: range matches LOLA's published extremes (about -9.1 and +10.8 km): ok
- moon: highest point 10686 m at 5.4, -158.7 deg lies within 3 deg of 5.4, -158.6 (distance 0.1): ok
- moon: lowest point -8982 m at -70.3, -172.5 deg lies within 6 deg of -70.4, -172.3 (distance 0.1): ok
- moon: slope map round trip within one encoding step (worst 0.50 steps): ok
- moon: slopes at 2.67 km/pixel: median 3.46 deg, 99th percentile 20.8 deg, 0.0000% steeper than 60 deg (clipped)
- moon: Tycho (43.3S 11.4W, 85 km) floor -3125 m is at least 2000 m below its rim zone 578 m: ok
- moon: Copernicus (9.6N 20.1W, 96 km) floor -3417 m is at least 2000 m below its rim zone -252 m: ok
- mars: MEGDR label: 5760 x 2880, 16 pixels/degree, westernmost longitude 0 deg, positive east, scale 1, offset 0, unit METER
- mars: -8177 to 21171 m above the areoid
- mars: range matches MOLA's published extremes (Olympus Mons about +21.2 km, Hellas about -8.2 km): ok
- mars: highest point 21171 m at 17.3, -133.0 deg lies within 2 deg of 18.65, -133.8 (distance 1.5): ok
- mars: lowest point -8177 m at -32.8, 62.2 deg lies within 12 deg of -42.4, 70.5 (distance 11.6): ok
- mars: southern highlands (20-60S, mean 855 m) stand over 3 km above the northern lowlands (50-90N, -4030 m): ok
- mars: slope map round trip within one encoding step (worst 0.50 steps): ok
- mars: slopes at 5.21 km/pixel: median 0.43 deg, 99th percentile 8.4 deg, 0.0000% steeper than 60 deg (clipped)
- mars: Argyre (49.7S 44.0W, 1800 km) floor -2934 m is at least 2000 m below its rim zone 1225 m: ok
- mars: Hellas (42.4S 70.5E, 2300 km) floor -6524 m is at least 4000 m below its rim zone 475 m: ok
- mercury: GeoTIFF 23040 x 11520 int16, GDAL scale 0.5 and offset 0 (raw values are half-metres), sphere radius 2439400 m, left edge 0.000 deg east, no-data value -32768 (0 pixels)
- mercury: -5382 to 4497 m above the 2439.4 km sphere
- mercury: range matches the published DEM extremes (about -5.4 and +4.5 km): ok
- mercury: slope map round trip within one encoding step (worst 0.50 steps): ok
- mercury: slopes at 3.74 km/pixel: median 1.15 deg, 99th percentile 11.1 deg, 0.0001% steeper than 60 deg (clipped)
- mercury: Rachmaninoff (27.6N 57.6E, 290 km) floor -5126 m is at least 1000 m below its rim zone -413 m: ok
- mercury: Rembrandt (32.9S 87.9E, 715 km) floor -1997 m is at least 1000 m below its rim zone -7 m: ok
