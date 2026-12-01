# Imagery import report (M12)

Generator: `Tools/Data/build_imagery.py` 1.0.0. Sources: `Data/Sources/imagery/manifest.json`.

| Body | Source | Colour | Classification | Derived image |
|---|---|---|---|---|
| earth | NASA Goddard Space Flight Center Scientific Visualization Studio (SVS 2915), Blue Marble 2002 (R. Stockli, MODIS) | true colour (cloud-free land, ocean and ice) | observed | `Data/Imagery/earth_surface_4096x2048.jpg` |
| moon | NASA Goddard SVS 4720, CGI Moon Kit (E. Wright); LRO LROC WAC Hapke-normalized mosaic (NASA/GSFC/Arizona State University) | LROC colour (Hapke-normalized) | observed | `Data/Imagery/moon_surface_4096x2048.jpg` |
| mars | USGS Astrogeology Science Center: Mars Viking Global Color Mosaic 925 m (NASA Viking Orbiter) | Viking approximate natural colour | observed | `Data/Imagery/mars_surface_4096x2048.jpg` |
| mercury | USGS Astrogeology Science Center: Mercury MESSENGER MDIS Basemap MD3 Color Global Mosaic 665 m (NASA/JHU APL/Carnegie Institution of Washington) | grey (luminance of the MD3 colour mosaic) | observed | `Data/Imagery/mercury_surface_4096x2048.jpg` |
| jupiter | PIA07782, Cassini's Best Maps of Jupiter (Cylindrical Map), NASA/JPL/Space Science Institute | Cassini approximate natural colour (December 2000) | approximate | `Data/Imagery/jupiter_surface_4096x2048.jpg` |

## Checks

- earth: west+east halves vs the 2048 global map: mean |difference| 0.67 (swapped order 39.57)
- earth: Atlantic 0N 30W (15) darker than 0.75 x Sahara 23N 10E (217): ok
- earth: Atlantic 0N 30W (15) darker than 0.75 x Australian interior 25S 133E (109): ok
- earth: Pacific 20S 150W (15) darker than 0.75 x Sahara 23N 10E (217): ok
- earth: Pacific 20S 150W (15) darker than 0.75 x Australian interior 25S 133E (109): ok
- moon: Mare Serenitatis 28N 17.5E (85) darker than 0.85 x highlands 30S 30E (153): ok
- moon: Mare Serenitatis 28N 17.5E (85) darker than 0.85 x far-side highlands 20S 150E (155): ok
- moon: Mare Crisium 17N 59E (84) darker than 0.85 x highlands 30S 30E (153): ok
- moon: Mare Crisium 17N 59E (84) darker than 0.85 x far-side highlands 20S 150E (155): ok
- moon: Oceanus Procellarum 18N 57W (71) darker than 0.85 x highlands 30S 30E (153): ok
- moon: Oceanus Procellarum 18N 57W (71) darker than 0.85 x far-side highlands 20S 150E (155): ok
- mars: GeoTIFF equirectangular, sphere radius 3396190 m, central meridian 0 deg, left edge -180.008 deg east, 23059 x 11530
- mars: Syrtis Major 8N 69.5E (42) darker than 0.85 x Hellas floor 42S 70.5E (116): ok
- mars: Syrtis Major 8N 69.5E (42) darker than 0.85 x Arabia Terra 23N 5E (89): ok
- mars: Acidalia Planitia 47N 22W (53) darker than 0.85 x Hellas floor 42S 70.5E (116): ok
- mars: Acidalia Planitia 47N 22W (53) darker than 0.85 x Arabia Terra 23N 5E (89): ok
- mercury: GeoTIFF equirectangular, sphere radius 2439400 m, central meridian 0 deg, left edge -180.000 deg east, 23040 x 11520
- mercury: 3.737% of the pixels (no data, within 6 deg of the poles) filled with their row's mean
- jupiter: equatorial zone 202 vs belts at 14N 138 / 14S 157
