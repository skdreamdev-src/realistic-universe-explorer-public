# Third-party notices

Realistic Universe Explorer's own code, scripts, generated meshes and materials are original work of this project. This file lists the third-party software it is built with and the data it uses. Every catalog value carries its own source, licence and retrieval date (`source` blocks in `Content/Data/**`). The raw downloads are listed with URL, time and SHA-256 in `Data/Sources/**/manifest.json`, and summarised in `Data/Reports/*_import_report.md`.

## Software

| Component | Use | Terms |
|---|---|---|
| Unreal Engine 5.8.3 (Epic Games) | Engine, editor, build and packaging tools | Unreal Engine EULA. The packaged game includes engine binaries and content under that licence, including its default UI font (Roboto, Apache License 2.0) |
| Blender 5.2.2 LTS | Headless authoring tool for the project's meshes (`Tools/Blender/scripts`) | GPL v2 or later for Blender itself. Output created with it (the project's meshes) is the project's own work; no Blender code ships with the game |
| Python 3 (standard library only) | Offline data builders (`Tools/Data`) and editor scripts | PSF License; not shipped with the game |

## Astronomical data

| Source | What the project uses | Credit / terms (as recorded with the data) |
|---|---|---|
| NASA/JPL Solar System Dynamics: JPL Horizons (DE441) | Planet and Moon state vectors (test vectors, N-body initial conditions), Moon osculating elements, daily geocentric Moon table 1950–2050 | Factual data published by NASA/JPL (US Government); no usage restrictions stated for factual values. Credit the source |
| NASA/JPL SSD, "Approximate Positions of the Planets" (E. M. Standish) | Planetary Kepler elements | As above |
| NASA/JPL NAIF generic kernels (pck00011.tpc, gm_de440.tpc) | Radii, IAU rotation models, GM values | As above |
| NASA NSSDCA fact sheets (D. R. Williams) | Mean temperatures, Saturn's rings, Moon facts | As above |
| NASA/GSFC eclipse predictions (F. Espenak; Five Millennium Catalog by F. Espenak and J. Meeus) | 2021–2030 eclipse list, greatest-eclipse points, path widths and durations, used only as test vectors | US Government work; credit the source |
| IERS Earth Orientation Center, Bulletin C (Leap_Second.dat) | Leap-second table (UTC display) | IERS products are free to use; credit the IERS |
| IAU 2015 Resolution B3 | Nominal solar effective temperature | IAU resolution (factual value); credit the IAU |
| Hipparcos Catalogue, ESA 1997 (ESA SP-1200), via VizieR (CDS, Strasbourg; Ochsenbein et al. 2000) | Stars brighter than V 6.5: positions, V, parallax, B−V, proper motions | Free use with acknowledgement. This research has made use of the VizieR catalogue access tool, CDS, Strasbourg, France |
| IAU Catalog of Star Names (IAU WGSN; compiled by E. Mamajek) | Names of 338 bright stars | IAU WGSN names (factual); credit the IAU WGSN |
| SIMBAD database, CDS, Strasbourg (Wenger et al. 2000, A&AS 143, 9) | Deep-sky positions, published distances, angular sizes, V magnitudes (each with its bibcode); J2000 positions of six stars as proper-motion test vectors | Free use with acknowledgement. This research has made use of the SIMBAD database, operated at CDS, Strasbourg, France |
| GRAVITY Collaboration 2019 (A&A 625, L10); Bennett & Bovy 2019 (MNRAS 482, 1417); Reylé et al. 2021 (A&A 650, A201); Bland-Hawthorn & Gerhard 2016 (ARA&A 54, 529) | Milky Way structure parameters (R0, z☉, local density, scale lengths and heights, bulge share) | Published measurements (factual values) credited to the authors. Only short quoted excerpts of the review are kept (`Data/Sources/deep_sky/bhg2016_excerpts.json`) |

### Evolved stars (M11)

| Source | What the project uses | Credit / terms |
|---|---|---|
| Hollands et al. 2018, MNRAS 480, 3942 (arXiv:1805.12590), abstract | Local white-dwarf space density | Factual value; cite the paper |
| Kalirai et al. 2008, ApJ 676, 594 (arXiv:0706.3894) | Initial-final mass relation (checked against the abstract's measured point) | Factual relation; cite the paper |
| Montreal White Dwarf cooling tables (P. Bergeron, https://www.astro.umontreal.ca/~bergeron/CoolingModels; Bédard et al. 2020, ApJ 901, 93) | 0.60 Msun hydrogen-atmosphere cooling sequence: age, M_bol, log g | Free use with acknowledgement of the web site and the references it lists |
| Torres 2010, AJ 140, 1158 (Flower 1996 relations, corrected) | T_eff from B−V and bolometric corrections, applied to Hipparcos giants | Published coefficients; cite the paper |
| Villaver & Livio 2009 (ApJ 705, L81); Mustill & Villaver 2012 (ApJ 761, 121) | Rounded planet-engulfment distances (approximate) | Cited for the model's assumptions |

### Planetary imagery (M12)

| Source | What the project uses | Credit / terms |
|---|---|---|
| NASA Goddard Space Flight Center Scientific Visualization Studio, SVS 2915: Blue Marble 2002 (R. Stöckli, MODIS) | Earth surface map (cloud-free land, ocean and ice) | NASA imagery, public domain; credit NASA Goddard SVS |
| NASA Goddard SVS 4720: CGI Moon Kit (E. Wright); LRO LROC WAC mosaic (NASA/GSFC/Arizona State University) | Moon surface map | NASA imagery, public domain; credit NASA/GSFC/ASU |
| USGS Astrogeology Science Center: Mars Viking Global Color Mosaic 925 m (NASA Viking) | Mars surface map | USGS product, public domain; credit USGS and NASA |
| USGS Astrogeology Science Center: Mercury MESSENGER MDIS Basemap MD3 Color Mosaic 665 m (NASA/JHU APL/CIW) | Mercury surface map (as luminance) | USGS product, public domain; credit USGS, NASA, JHU APL and Carnegie Institution of Washington |
| NASA/JPL/Space Science Institute: PIA07782, Cassini's Best Maps of Jupiter (Cylindrical Map) | Jupiter surface map | NASA imagery, public domain; credit NASA/JPL/SSI |

### Terrain relief (M13)

| Source | What the project uses | Credit / terms |
|---|---|---|
| NASA Goddard SVS 4720: CGI Moon Kit (E. Wright); LRO LOLA gridded elevation, 16 pixels/degree (NASA/GSFC LOLA Science Team) | Moon slope map and elevation grid | NASA data, public domain; credit NASA/GSFC and the LOLA Science Team |
| NASA Planetary Data System, Geosciences Node: MGS MOLA Mission Experiment Gridded Data Record MEGT90N000EB (D. E. Smith et al., MOLA Science Team) | Mars slope map and elevation grid | PDS archive product, public domain; credit the MGS MOLA Science Team and the PDS Geosciences Node |
| USGS Astrogeology Science Center: Mercury MESSENGER Global DEM 665 m v2 (K. Becker et al. 2016; NASA/JHU APL/CIW) | Mercury slope map and elevation grid | USGS product, public domain; credit USGS, NASA, JHU APL and Carnegie Institution of Washington |

## Not third-party

- The design boards in the repository root are the owner's concept art (ADR-023). They are a design reference, not shipped content.
- Values classified `fictional` (presentation colours, the Tessera Station and its orbit, procedural systems and stars) are invented by this project and labelled as such in the app.
