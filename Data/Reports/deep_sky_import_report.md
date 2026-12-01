# Deep-sky import report (M7)

Generator: `Tools/Data/build_deep_sky_catalog.py` 1.2.0. Sources: `Data/Sources/deep_sky/manifest.json` (SIMBAD retrieved 2026-11-30T21:02:54Z).

| ID | Name | SIMBAD | RA, Dec (deg) | l, b (deg) | Distance (selected) | Angular size | Visual radius | V |
|---|---|---|---|---|---|---|---|---|
| `milky-way` | Milky Way | Sgr A* | 266.41682, -29.00782 | 359.944, -0.046 | 8178 pc (GRAVITY 2019, +/-13 stat +/-22 sys) | - | 15,600 pc (6 x R_t) | - |
| `m31` | Andromeda Galaxy (M31) | M  31 | 10.68471, 41.26875 | 121.174, -21.573 | 761 kpc (2021ApJ...920...84L, +11/-11 kpc (SIMBAD mesDistance)) | 199.53' x 70.79', PA 35 | 22,090.8 pc | 3.44 |
| `m33` | Triangulum Galaxy (M33) | M  33 | 23.46207, 30.66018 | 133.610, -31.331 | 840 kpc (2023ApJ...951..118B, +11/-11 kpc (SIMBAD mesDistance)) | 60.26' x 35.48', PA 22 | 7,362.3 pc | 5.72 |
| `lmc` | Large Magellanic Cloud | NAME LMC | 80.89417, -69.75611 | 280.465, -32.888 | 50.12 kpc (2010ApJ...715..277B, not stated in SIMBAD mesDistance) | 322.82666' x 274.77', PA 170 | 2,355.0 pc | 0.4 |
| `smc` | Small Magellanic Cloud | NAME SMC | 13.15833, -72.80028 | 302.808, -44.328 | 60.6 kpc (2005MNRAS.357..304H, +1/-1 kpc (SIMBAD mesDistance)) | 158.11333' x 93.105', PA 45 | 1,393.8 pc | 2.2 |
| `ngc6822` | Barnard's Galaxy (NGC 6822) | NGC  6822 | 296.23416, -14.79758 | 25.342, -18.391 | 472.06 kpc (2010ApJ...715..277B, +26.06/-26.06 kpc (SIMBAD mesDistance)) | 13.8' x 12.88' | 947.5 pc | 8.1 |
| `m51` | Whirlpool Galaxy (M51) | M  51 | 202.46957, 47.19526 | 104.852, 68.561 | 7.62 Mpc (2010ApJS..190..233M, +0.35/-0.35 Mpc (SIMBAD mesDistance)) | 9.04379' x 7.78399', PA 28 | 10,023.1 pc | 8.36 |
| `m104` | Sombrero Galaxy (M104) | M 104 | 189.99763, -11.62305 | 298.461, 51.149 | 9.55 Mpc (2025ApJ...978...77B, +0.563/-0.563 Mpc (SIMBAD mesDistance)) | 8.51' x 5.01', PA 90 | 11,820.3 pc | 8 |
| `m87` | Virgo A (M87) | M  87 | 187.70593, 12.39112 | 283.778, 74.491 | 16.52 Mpc (2013AJ....146...86T, +0.14/-0.14 Mpc (SIMBAD mesDistance)) | 6.29875' x 5.7262', PA 152 | 15,134.2 pc | 8.63 |
| `m42` | Orion Nebula (M42) | M  42 | 83.82010, -5.38760 | 209.009, -19.382 | 433 pc (2020A&A...633A..51Z, +12/-15 pc (SIMBAD mesDistance)) | 66' x 66', PA 90 | 4.2 pc | - |
| `ngc3372` | Carina Nebula (NGC 3372) | NGC  3372 | 161.25929, -59.69994 | 287.602, -0.645 | 2620 pc (2019ApJ...870...32K, +310/-250 pc (SIMBAD mesDistance)) | not in SIMBAD | 40.0 pc | - |
| `m57` | Ring Nebula (M57) | M  57 | 283.39624, 33.02913 | 63.170, 13.978 | 787.65 pc (2020yCat.1350....0G, +27.1732/-27.1732 pc (SIMBAD mesDistance)) | 1.153' x 1.153', PA 90 | 0.1 pc | - |
| `m1` | Crab Nebula (M1) | M   1 | 83.63240, 22.01740 | 184.555, -5.783 | 2 kpc (1973PASP...85..579T, not stated in SIMBAD mesDistance) | 7' x 5' | 2.0 pc | - |
| `m45` | Pleiades (M45) | Cl Melotte   22 | 56.65833, 24.17806 | 166.458, -23.532 | 135 pc (2021MNRAS.504..356D, +1/-1 pc (SIMBAD mesDistance)) | 76.86' x 76.86' | 1.5 pc | - |
| `ngc5139` | Omega Centauri (NGC 5139) | NGC  5139 | 201.69700, -47.47947 | 309.102, 14.968 | 5.19 kpc (2015ApJ...812..149W, +0.07/-0.08 kpc (SIMBAD mesDistance)) | 36.3' x 36.3', PA 90 | 27.4 pc | - |

## Selection rules

- Positions: SIMBAD `basic` (ICRS, J2000), with the coordinate bibcode recorded per object.
- Distances: one SIMBAD `mesDistance` entry per object, chosen in `OBJECTS` (primary indicators or parallaxes with stated uncertainties where SIMBAD has them). The LMC entry has no stated uncertainty in SIMBAD.
- V magnitudes: integrated values for galaxies only. The SIMBAD V entry for M57 is its central star, so it is not used; nebulae and clusters have no sourced integrated brightness (their brightness is illustrative).
- Visual radius: distance x tan(major axis / 2) from SIMBAD `galdim`. The Carina Nebula has no SIMBAD size: a nominal 40 pc radius is marked `fictional`.

## Milky Way profile

- R0 = 8178 pc (GRAVITY 2019 abstract); z_sun = 20.8 pc (Bennett & Bovy 2019 abstract).
- Local system density = 339 / (4/3 pi 10^3) = 0.08093 pc^-3 (Reyle et al. 2021 abstract).
- Thin disc 2.6 kpc / 300 pc; thick disc 2.0 kpc / 900 pc at 4% local density; bulge fraction 0.3; bar half-length 5.0 kpc at 30.5 deg (BHG2016 excerpts).
- Spiral arms, colours and the rendering budget are illustrative (`fictional`).

## Evolved stars (M11)

- White dwarfs: local density 0.00449 +/- 0.00038 pc^-3 (Hollands et al. 2018 abstract), 5.5% of the local system density. Reyle et al.'s systems already include white-dwarf systems, so the total local density is high by up to that share; the main-sequence normalisation is kept so every existing star ID stays valid.
- Initial-final mass relation 0.109 M_i + 0.394 Msun (Kalirai et al. 2008) gives 0.520 Msun at the abstract's measured point (1.16 -> 0.53 Msun).
- Cooling: 53 rows of the Montreal 0.60 Msun hydrogen sequence, 1.03e-04-14.26 Gyr; Teff recomputed from Mbol and log g agrees with the table within 0.25%.
- Red giants: Hipparcos has 3776 red giants among its 8724 stars brighter than V = 6.5 with a parallax (43%). 884 lie within 100 pc (0 redder than B-V = 1.8 left out); their 1/V_max density is 0.000257 pc^-3 (0.32% of the local system density).

| log L bin (Lsun) | Stars | Density (pc^-3) | Mean Teff (K) |
|---|---|---|---|
| 0.75-1.00 | 2 | 1.82e-06 | 5290 |
| 1.00-1.25 | 60 | 3.98e-05 | 4953 |
| 1.25-1.50 | 100 | 3.21e-05 | 4810 |
| 1.50-1.75 | 339 | 8.63e-05 | 4764 |
| 1.75-2.00 | 229 | 5.82e-05 | 4757 |
| 2.00-2.25 | 68 | 1.73e-05 | 4599 |
| 2.25-2.50 | 35 | 8.89e-06 | 4337 |
| 2.50-2.75 | 25 | 6.35e-06 | 4111 |
| 2.75-3.00 | 17 | 4.32e-06 | 3930 |
| 3.00-3.25 | 7 | 1.78e-06 | 3835 |
| 3.25-3.50 | 2 | 5.08e-07 | 3586 |
