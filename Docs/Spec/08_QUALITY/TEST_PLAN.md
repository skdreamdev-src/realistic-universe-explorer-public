# Test and Quality Plan

## Test layers

1. Pure C++ unit tests: units, coordinate transforms, orbital solver, time conversions, IDs, schema validation.
2. Unreal automation tests: subsystem lifecycle, object selection, save/load, input state.
3. Content validation: asset import, naming, missing textures, scale, collision, LOD.
4. Blender tests: background script execution, deterministic outputs, object/mesh validation.
5. Runtime scenarios: solar-system view, focus transition, time acceleration, selection, search, save/load.
6. Performance profiles: frame time, memory, draw calls, actor counts, streaming stalls.

## Required numerical test cases

- Unit conversions: m ↔ km ↔ AU with known test constants.
- Coordinate transforms: origin, axis-aligned values, large offsets, round-trip tolerance.
- Kepler solver: circular orbit, moderate eccentricity, high eccentricity, invalid eccentricity.
- Time: paused clock, positive/negative rate if supported, large elapsed values, deterministic stepping.
- Rotation: prograde, retrograde, tidally locked.
- Serialization: preserve IDs, units, provenance, and schema version.
- Galaxy scale (M7, `RUE.Galaxy`): Hipparcos ICRS → Galactic rotation (pole, centre, published l/b of catalog objects), galactocentric frame (Sgr A* at the origin, the Sun at (−R0 cos θ, 0, z☉)), system ↔ galactocentric round trips from 1 km to 10 Mpc, deep-sky catalog validation and rejection, galaxy profile parsing, density normalisation and scale lengths, band coverage, cell determinism and ID round trips, Poisson statistics and the star budget, galaxy-star systems, integrated light, deep-sky imagery and orientation.
- Galaxy runtime (M7, `RUE.Runtime.GalaxyScenario`): galaxy map and back, a monotonic flight from Earth to Andromeda, save/load anchored to a deep-sky object, visiting a galaxy star without a camera jump, and seamless re-entry into the solar system.
- Advanced simulation (M8, `RUE.Advanced`):
  - Time scales: the IERS table, TDB → UTC across a leap second, before 1972 and after expiry, rejection of malformed tables.
  - Temperature and state-vector blocks, with rejection, and the inspector's "Avg Temp" row.
  - N-body: a two-body orbit closes after one period; energy and angular momentum conserved over 100 years; time reversibility; determinism whatever was evaluated before, including a split step budget. Horizons 1950/2026/2050: every planet at least as accurate as Kepler and ≤ 3″ overall.
  - Moon table within 10 km of Horizons, with velocities consistent with positions, and overrides applied in the ephemeris.
  - Every NASA eclipse of 2021–2030: type, and time within 60 s.
  - The Hipparcos sky, the named stars, and the real-sky replacement in the procedural model.
  - The fictional station: loads only after its external parent; 600 km, 96.7 min, 47° orbit.
- Advanced runtime (M8, `RUE.Runtime.AdvancedScenario`):
  - Gravity mode switch, including catching up one step budget per frame after a 40-year jump.
  - Eclipse "Go": time and framing, and the renderer's shadow occluder (Moon on Earth, Earth on the Moon).
  - Flying to the station: mesh drawn.
  - The real-sky layer.
- Polish (M9, `RUE.Polish`): user-settings JSON round trip; bad values reported with defaults kept (no silent clamping; strict booleans); key-binding validation (keyboard keys only, remappable actions only); the 0.35 c flight cap and the v002 landing clearance.
- Polish runtime (M9, `RUE.Runtime.PolishScenario`): settings applied in a live session (sensitivity, speed, realistic brightness, Low quality with far fewer star sprites), saved and reloaded from a scratch file, settings panel toggle. M10: every default key mapped; live rebinding through the controller and through the panel's Slate key capture; Escape cancels; movement keys refused with a reason; reset keys keeps the other settings.
- Completion (M10, `RUE.Completion`): proper motion as linear space motion (sign, rate, reversibility); Hipparcos stars propagated to SIMBAD's J2000 positions (tolerance 0.1 arcsec plus the Hipparcos-Gaia motion difference over 24.75 yr); named stars move like their sprites over ±500 yr; incomplete or implausible motions refused; GMST and IAU 1976 precession against Meeus examples 12.a and 21.b; WGS 84 round trips; all 22 solar eclipses of 2021–2030 against NASA's Five Millennium Catalog (gamma 0.003, magnitude 0.003, point and Sun altitude 1 deg, width and duration within 0.12% / |magnitude - 1| plus 2 km / 1 s).
- Populations (M11, `RUE.Populations`):
  - Relations: main-sequence lifetimes; the initial-final mass relation within 0.02 Msun of Kalirai's measured point; the Montreal sequence reproduced at 0.60 Msun (T_eff 10,000 K at 0.6328 Gyr, within 100 K); Mestel and Nauenberg mass scaling.
  - Regression: main-sequence stars identical with and without the evolved section.
  - Giants: inside their bin, T_eff within 3 sigma, radius from Stefan-Boltzmann.
  - White dwarfs: on the initial-final mass relation, below the Chandrasekhar mass, no older than the disc, inside their luminosity band.
  - IDs: `g` and `w` round trips.
  - Statistics: giant bin counts within 4 sigma; mean giant mass 1–2 Msun; mean white-dwarf mass 0.55–0.75 Msun, most fainter than 1e-3 Lsun.
  - Systems: around 120 evolved stars, the planets equal the progenitor's planets outside the cleared zone, with orbits scaled by M_initial / M_final.
- Galaxy (M11 change): the main-sequence band fractions sum to 1; the giant and white-dwarf fractions equal their sourced densities. Budgets: at most 120,000 main-sequence stars and 160,000 stars in all around the Sun.
- Imagery (M12, `RUE.Imagery`):
  - The shipped `surface_maps.json` loads: five maps, for real catalog bodies, with public-domain sources.
  - The textures are imported at 4096 × 2048, sRGB, with U wrapping and V clamped.
  - Invalid entries are rejected: schema, version, texture folder, duplicate body, projection, classification, longitude, and a boolean given as a string.
  - `MapUv` is checked at known points.
  - The imported textures are sampled at known features through `MapUv`: land against ocean, maria against highlands, Martian dark against bright regions.
- Imagery runtime (M12, `RUE.Runtime.ImageryScenario`): at Sol, every surface map is drawn (Mercury, Earth, Moon, Mars, Jupiter). Earth's inspector names the NASA imagery; Venus stays labelled illustrative.
- Relief (M13, `RUE.Relief`):
  - The shipped `relief_maps.json` loads with its three 1440 × 720 grids (Moon, Mars, Mercury): real catalog bodies, public-domain sources, datums within 0.2 % of the mean radii.
  - The slope textures are imported as linear BC5 normal maps at 4096 × 2048, with U wrapping and V clamped.
  - Invalid entries are rejected: schema, version, texture folder, duplicate body, slope encoding, a grid outside `Content/Data/` or with `..`, a grid not twice as wide as high, classification, a boolean given as a number, inconsistent statistics. A grid whose statistics differ from the file's, or a truncated grid, is refused.
  - A synthetic little-endian grid is sampled exactly: cell centres, bilinear between cells and rows, across the 180° seam, clamped at the poles.
  - Known features: the Olympus Mons summit, the Hellas floor, Acidalia Planitia, the Moon's far-side summit and the Antoniadi floor, Mare Imbrium, Rachmaninoff's floor; Tycho's floor lies over 1.5 km below its rim.
  - The slope textures rise towards the Olympus Mons summit on all four flanks, and agree in sign with the grids' east slopes at over 90 % of the steep sample points on each body.
  - Flight: the ship lands at the mean radius plus the terrain height plus the gear clearance on raised, lowered and flat ground; a landed pose from before the body had relief is moved onto the terrain; flying into raised terrain is a surface contact there.
- Production models (M14, `RUE.Assets.GeneratedMeshes`): every manifest's mesh exists with the Blender triangle count, slots and bounds; assets with baked textures use their generated material, and each map has its import settings (Normal BC5 with green flipped, ORM linear masks, colour maps sRGB); the flight clearance rests the v003 pads on the ground (manifest `landingClearanceM` + 0 to 5 cm).
- Flight braking (M15, `RUE.Exploration.Flight`): flying straight at a surface from 5,000 km ends in a touchdown at no more than 3 m/s, never faster than 1 km/s below 1 km (no overshoot into the ground).
- Video guide (M15, `RUE.Runtime.VideoTour`, only with `-RueVideoTour`): the scripted tour behind `Docs/Guide/RealisticUniverseExplorer_VideoGuide.mp4` (`Tools/Guide/README.md`). Every segment is filmed and the landing ends in a touchdown; the frames are reviewed before the video is composed.
- Relief runtime (M13, `RUE.Runtime.ReliefScenario`): at Sol, the Moon, Mars and Mercury are shaded with their relief (Earth is not), and the Mars inspector names MGS MOLA and the areoid. The ship lands on the Olympus Mons summit (over 17 km above the datum) and in Tycho (below the mean sphere), resting on the grid's surface within 5 cm; the near-surface patch follows the terrain within 300 m; the HUD's ground readout names the model. M14: the astronaut and the rover are shown beside the landed ship, on the terrain within 0.5 m and 5–20 m from it. M15:
  - With time at 3600×, the landed ship is placed within 1 m of its body-fixed spot on the Moon at the frame's time, so the pawn and the views share one clock step.
  - Stepping out at Tycho (V) while time runs, the free camera stays within 1 m of its chase distance to the parked ship and keeps its bearing in view (it travels and turns with the Moon).
  - Holding Q with Shift, the free camera stops between 1.69 and 2 m above the terrain.
- Populations runtime (M11, `RUE.Runtime.PopulationScenario`): fly to the nearest red giant the galaxy draws, then to the nearest white dwarf. Each system loads with its stage tag, its present mass and no planet inside the cleared zone, and the inspector names the stage.
- Completion runtime (M10, `RUE.Runtime.CompletionScenario`): "Go" to the next central solar eclipse draws its central line on Earth and none a day later; after a 100-year jump the catalogue layer is re-placed and Arcturus has moved 227.9 arcsec.
- Packaged build (M9): `Tools\package.ps1 -Smoke` runs every `RUE.Runtime` scenario inside the packaged Win64 Development game (headless).

## Runtime acceptance scenarios

- Launch into initial scene.
- Select Earth, inspect data, focus Earth.
- Zoom out to solar-system overview.
- Pause and accelerate time; verify orbit movement.
- Search for Mars and focus it.
- Save and reload exploration state.
- Switch between map and 3D view without losing selected object identity.
- Move between scale bands without visible coordinate jumps or catastrophic precision loss.

## Release gate

No release candidate until all P0 requirements pass, no known critical/high defects remain, target hardware and quality settings are documented, and a packaged build is tested.
