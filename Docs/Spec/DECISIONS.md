# Architecture Decision Log

## ADR-000 — Initial product direction

- Status: Accepted as product direction
- Decision: Hybrid scientific + cinematic presentation.
- Decision: Extremely ambitious, expandable universe.
- Decision: Unreal Engine 5 C++ runtime, Blender-assisted asset pipeline, Claude Code implementation workflow.
- Consequence: Build a scientifically grounded, multi-scale architecture in incremental vertical slices.

## ADR-001 — No single global render scale

- Status: Proposed; validate in M1
- Decision: Separate astronomical domain coordinates from local Unreal render coordinates.
- Reason: Precision and scale span many orders of magnitude.
- Consequence: Hierarchical frames, double precision domain state, local render origin, scale-band representations.

## ADR-002 — Procedural and observed data remain distinct

- Status: Accepted
- Decision: Every object has a classification and provenance.
- Consequence: Generated content must not be presented as observed astronomy.

## ADR-003 — Engine, project name and repository layout

- Date: 2026-11-29
- Status: Accepted (user approved the M0 plan)
- Context: The M0 audit found UE 5.8.3 installed as a launcher build and no existing project (`Docs/AUDIT_M0.md`).
- Decision: Target **UE 5.8.3**. The project is `UniverseExplorer.uproject` with a single runtime game module `UniverseExplorer` and no extra plugins. Target files use `BuildSettingsVersion.V7` and `EngineIncludeOrderVersion.Unreal5_8`, as in the engine's TP_Blank template. The specification lives in `Docs/Spec/`. The root `CLAUDE.md` is the spec's working agreement plus a short orientation preamble.
- Alternatives: keeping the package as a separate planning workspace, which would split the source of truth.
- Consequences: Engine upgrades are explicit decisions. Spec documents (`STATUS.md`, `DECISIONS.md`) are versioned alongside the code.

## ADR-004 — Source control

- Date: 2026-11-29
- Status: Accepted (user approved local git and one baseline commit; no remote)
- Decision: Local git repository on branch `main`. Git LFS covers Unreal binary assets, Blender sources and exports, images, audio and archives (`.gitattributes`). The original package zip is committed via LFS as the pristine reference.
- Consequences: Each further commit and any remote or push still needs user approval.

## ADR-005 — Test framework and test runner

- Date: 2026-11-29
- Status: Accepted (implemented in M1)
- Decision: Tests are Unreal Automation specs (`BEGIN_DEFINE_SPEC`) in `Source/UniverseExplorer/Tests/`, named `RUE.*`, and run headless with `-nullrhi`.
  - The runtime scenario (`RUE.Runtime.*`, ClientContext only) runs in a `-game` session.
  - `Tools/test.ps1` uses the anchored filter `StartsWith:RUE`, because a bare `RUE` also matches engine tests whose names contain "true".
  - The script reads the exported `index.json` report instead of trusting the process exit code.
  - `-Rendered` captures a HUD screenshot. It lowers the automation 10 FPS gate to 1 FPS for that process only, because the dev iGPU renders about 6 FPS.
- Alternatives: Low Level Tests (Catch2). These are less proven on launcher builds; revisit if pure-C++ test speed matters.
- Consequences: Numerical code stays engine-light, so a standalone harness can be added later without rewrites.

## ADR-006 — Time standard and clock ownership

- Date: 2026-11-29
- Status: Accepted for M1; revisit at M5 (multi-level travel) and when real ephemerides arrive
- Decision: Simulation time is seconds since J2000.0 on the TDB scale, stored as a double-double sum. Small frame increments therefore still accumulate at 1e15 s, where one double ULP is 0.125 s. This needs IEEE-precise floating point. UBT 5.8 uses that by default only for Editor and Program targets and compiles Game targets with `/fp:fast`, which folded the sum away in packaged builds up to 1.3.1. Since M16, `UniverseExplorer.Build.cs` sets `FPSemanticsMode.Precise` for every target, and `RueSimulationClock.cpp` refuses to compile under `/fp:fast` (ADR-035).
  - Display is a proleptic Gregorian TDB calendar. TT is treated as TDB, a difference under 2 ms.
  - UTC display is deferred until a leap-second table is added.
  - Rate limits are ±100 Julian years per second; time limits are ±1e17 s. Reaching a limit pauses the clock and is reported, never silently clamped.
  - The clock is a `UTickableWorldSubsystem` in Game/PIE worlds.
- Consequences:
  - The clock resets when the world changes, such as on map travel.
  - A rate change applies to the whole next frame delta. Observed: +34% over the first second after a 0.34 s load frame.

## ADR-008 — Units in data and code

- Date: 2026-11-29
- Status: Accepted for M1
- Decision: SI units throughout. Serialized keys and identifiers carry unit suffixes (`massKg`, `meanRadiusM`, `SemiMajorAxisM`, `OrbitalPeriodS`). There are no strong unit types for now. Conversions live in `Astronomy/RueUnits.h`, using exact IAU/SI defining constants.
- Alternatives: A unit metadata object per value, or strong C++ unit types. Both are heavier, and no misuse has shown up yet.

## ADR-009 — Domain axes and the render boundary

- Date: 2026-11-29
- Status: Proposed; validate visually in M2
- Decision:
  - Domain frames are right-handed and in meters.
  - At the render boundary only, positions map to Unreal as X→X, Y→−Y, Z→Z, ×100 (cm).
  - Frame conversions go through the lowest common ancestor.
  - Render-space results farther than `UE_LARGE_WORLD_MAX / 2` are reported as `BeyondRenderRange`; they are never converted.
- Consequences: Rotation handedness conversion and render-origin rebasing are M2 work.

## ADR-010 — Catalog schema v1 validation rules

- Date: 2026-11-29
- Status: Accepted for schema v1
- Decision:
  - **Versions:** `schemaVersion` (per file) is required and gates parsing; future versions are rejected. `dataVersion` (per object) is an optional data revision.
  - **Identity and hierarchy:** `parentId` is required on every object, with null for roots. IDs are canonical (`[a-z0-9._-]`, at most 128 characters) and unique. Unknown parents, self-parents and cycles are errors.
  - **Numbers:** they must be finite JSON numbers. UE's JSON reader accepts `NaN` and `Inf` literals, so the validator rejects them explicitly. Absent or null means unknown, never zero. Impossible values are errors, never clamped. Eccentricity must satisfy 0 ≤ e < 1.
  - **Unrecognized fields** are warnings.
  - **Loading** into the catalog is atomic per dataset.
- Known gap: when a JSON key is duplicated, the last value wins silently. This is a UE JSON DOM limitation and is not detected.

## ADR-011 — Sample fixture limitations

- Date: 2026-11-29
- Status: Accepted for M1
- Decision: Load `sample_solar_system.json` unchanged. It is labelled `approximate`, has its planets parented to `sol` rather than a barycentre, and has no provenance records.
- Consequences: M2 Keplerian propagation needs a sourced, licence-reviewed orbital-elements dataset (open decision).

## ADR-012 — Runtime data location

- Date: 2026-11-29
- Status: Accepted; packaging not yet verified
- Decision: Runtime catalogs live in `Content/Data/Catalogs/` as loose JSON, staged with `DirectoriesToAlwaysStageAsUFS=(Path="Data")`. `Docs/Spec/07_DATA/` keeps the spec reference copy, which is byte-identical at M1. Startup catalogs are listed in `[/Script/UniverseExplorer.RueSettings]`.

## ADR-013 — Interim controls

- Date: 2026-11-29
- Status: Accepted until the M2 UI
- Decision:
  - Time and selection controls are console commands (`rue.Time.*`, `rue.Select`, `rue.Debug.Print`, `rue.Catalog.Report`) that go through the same subsystem APIs the UI will use.
  - Selection is stored as a stable ID, never as an Actor pointer.
  - The developer HUD (`ARueDebugHUD`) is installed by `ARueGameMode`. `/Engine/Maps/Entry` is a placeholder map until M2.

## ADR-014 — Autonomous completion and plugin changes

- Date: 2026-11-30
- Status: Accepted (user: "complete this project end to end by yourself")
- Decision: Claude proceeds through M2–M9 without per-step approval and makes **local** commits per milestone. Pushing or publishing still needs the user.
  - The `AndroidFileServer` plugin is disabled because this desktop project doesn't target Android, and its editor settings write a random `SecurityToken` into `DefaultEngine.ini`.
  - Further plugin changes are recorded here as they happen.
- Consequences: Scope reductions forced by hardware or licensing are recorded as decisions, not silently dropped.

## ADR-015 — Solar-system data sources and validation policy

- Date: 2026-11-30
- Status: Accepted (resolves the "dataset sources and licences" blocker for M2)
- Decision:
  - **Orbits:** JPL "Approximate Positions of the Planets" (Standish), Table 1: Keplerian elements plus rates, valid 1800–2050.
  - **Rotation, radii, GM:** NAIF `pck00011.tpc` (IAU WGCCRE 2015, including periodic nutation/precession terms) and `gm_de440.tpc`.
  - **Rings:** the NSSDCA Saturn ring fact sheet.
  - **Moon orbit:** mean elements fitted by least squares to 1,462 JPL Horizons osculating samples (1990–2030).
  - **Licence:** all sources are public NASA/JPL/NSSDC factual data. Raw downloads are kept in `Data/Sources/` with URL, UTC retrieval time and SHA-256 (`Tools/Data/fetch_sources.ps1`).
  - **Pipeline:** `Tools/Data/build_solar_system_catalog.py` (standard-library Python) converts the sources to SI schema v2, records transformations in each provenance block, and writes `Data/Reports/solar_system_import_report.md` and `Data/TestVectors/horizons_state_vectors.json`.
- Validation:
  - C++ against the Python reference model must agree within 1e-9 relative. Observed worst: 6 mm.
  - Accuracy against DE441 is held to 5× JPL's nominal error table, because Neptune reaches 4.5× nominal against DE441; the C++ worst case is 0.90 of that bound. The Moon is held to 25,000 km; observed worst is 13,587 km.
- Consequences: Earth is placed on the Earth–Moon barycentre orbit (~4,700 km offset). Outside 1800–2050 the inspector warns that accuracy degrades.

## ADR-016 — Camera-relative scaled-space rendering with per-body lighting

- Date: 2026-11-30
- Status: Accepted (validates ADR-001 and ADR-009)
- Decision:
  - **Placement:** the Unreal camera stays at the world origin, and every body is placed camera-relative each frame. Distances up to 100,000 km render at true scale; beyond that they are log-compressed (`R(1 + ln(d/R))`) and object sizes are scaled by the same factor. Screen positions and angular sizes are therefore exact, depth order is preserved, and even 100,000 ly fits well inside Unreal's large-world range.
  - **Lighting:** a single scene light can't light compressed positions correctly, so all bodies use generated **unlit** materials (`Tools/Unreal/create_materials.py`) that compute Lambert lighting from a per-body `SunDirection` parameter, set from the true domain geometry.
  - **Disclosure:** the UI states the compression policy.
- Consequences:
  - There are no engine shadows. Ring and planet shadows, if added, must be analytic in materials (M4).
  - Bodies smaller than 0.75 px are drawn as HUD markers instead of meshes.

## ADR-017 — Renderer configuration for space scenes

- Date: 2026-11-30
- Status: Accepted
- Decision: disable Lumen GI and reflections, virtual shadow maps, mesh distance fields, auto exposure, motion blur and lens flares, and use FXAA. Manual exposure and restrained bloom come from a code-spawned post-process volume.
- Evidence: on the audited Intel UHD 630 the rendered scene runs at **41 FPS**, against 6 FPS for the template defaults on an empty map.

## ADR-018 — UI and input implementation

- Date: 2026-11-30
- Status: Accepted
- Decision:
  - The UI is pure Slate (`SRueMainOverlay`), so it needs no widget assets. Buttons are non-focusable so shortcuts keep working, and focus returns to the viewport after a search.
  - Enhanced Input actions and the mapping context are created at runtime (keyboard, mouse and gamepad), so no input assets are needed and the mappings stay remappable.
  - The viewport captures the mouse only while the right button is held.
  - The canvas HUD draws markers and labels, with label decluttering and occlusion by nearer bodies' discs.
- Plugins (see ADR-014): `PythonScriptPlugin` and `EditorScriptingUtilities` are enabled for editor targets only, for asset generation; `ProceduralMeshComponent` is enabled for the background starfield.

## ADR-019 — Blender asset pipeline conventions

- Date: 2026-11-30
- Status: Accepted (M3)
- Decision:
  - Assets are generated by versioned scripts (`Tools/Blender/scripts/make_*_v001.py`, shared `rue_assets_common.py`), run headless with `--factory-startup` via `Tools/Blender/run_blender.ps1`.
  - Units are metric: 1 Blender unit = 1 m. Axes are Blender +X forward and +Z up.
  - Export is **glTF 2.0 binary**, whose fixed metres/Y-up convention avoids FBX axis-preset ambiguity.
  - Each asset gets its own scene and `.blend` in `Art/Source/`, plus an export in `Art/Exports/`, a Cycles CPU preview in `Art/Previews/` (headless-safe) and a manifest in `Art/Manifests/`. The manifest records the Blender version, script version, units, axes, export settings, SHA-256 and validation results.
  - Validation (closed meshes manifold, outward normals, UVs in range, material slots, applied transforms, expected dimensions) **fails fast**: invalid assets are never saved or exported.
- Unreal side:
  - `Tools/Unreal/import_assets.py` imports with Interchange into `/Game/Generated/Meshes/<A>/<A>/StaticMeshes/<A>` and **disables Nanite**, for exact authored geometry, translucency support on rings and predictable iGPU cost.
  - It verifies bounds per axis (Blender (x, y, z) m → Unreal (x, −y, z) cm), which covers scale and axis mapping using asymmetric assets.
  - The automation test `RUE.Assets.GeneratedMeshes` verifies triangle counts, slots, bounds and Nanite-off in a fresh process.
- Build: the game module disables unity builds (`bUseUnity = false`) so file-local helpers never collide across unity batches.
- Consequences: spacecraft LOD1 is planned as Unreal auto-LOD (not yet generated). The collision proxy is exported for contact and picking; flight does not use Unreal physics (ORBITAL_MECHANICS.md).

## ADR-020 — Planet presentation: shells, analytic ring shadow, orbit-line sampling

- Date: 2026-11-30
- Status: Accepted (M4)
- Context: Bodies are drawn in compressed, camera-relative scaled space with unlit materials and a per-body `SunDirection` (ADR-016, ADR-017). Unreal's `SkyAtmosphere` and volumetric clouds assume one planet at true scale with real scene lights, and are too expensive for the audited iGPU.
- Decision:
  - **Atmosphere:** an additive, unlit shell at 1.025 × the body radii (`M_RueAtmosphere`).
    - Emissive = rim^4 × saturate(N·S + 0.25) × colour × strength. The colour and strength come from the catalog's presentation block (`atmosphereSrgb`, `atmosphereStrength`).
    - Created only when the block defines both, which covers Venus, Earth, Mars and the four giants.
    - The shell radius is illustrative. It is not a scale height or a scattering model.
  - **Clouds:** a translucent shell at 1.008 × radii (`M_RueClouds`), only for the `earthlike` style.
    - 3-D noise is evaluated on the body-fixed direction, so the clouds rotate with the body. There is no independent cloud motion.
    - Lambert-lit from `SunDirection`.
    - Coverage and scale were tuned in the gallery review.
  - **Ring shadow:** an analytic planet shadow in `M_RueRing`.
    - A ring point is shadowed when it lies on the antisolar side and within one equatorial radius of the planet–Sun line. It is computed from the camera-relative world position, `PlanetCenter`, `PlanetRadius` and `SunDirection`, all set per frame.
    - Darkening is 92%, with no penumbra; the Sun spans about 0.06° at Saturn.
    - Ring shadows on the planet are not implemented.
  - **Translucency order:** the shells share the body centre, so the order is fixed: clouds (1), then atmosphere (2), then rings (3). The star glow stays at 10.
  - **Orbit lines:** orbits are drawn with `Rue::Orbit::SampleOrbitPathAroundBody`.
    - The path passes exactly through the body's current position. Since M16 this also holds for a body placed by the Moon table or the N-body model: its line is the osculating ellipse of its current state (ADR-035).
    - Samples are refined geometrically from 1e-7 of a revolution, on top of 192 uniform samples.
    - Uniform chords near the focused body, which can be millions of km long, previously crossed the planet's disc after distance compression (seen in the M4 crescent review).
  - **Generated Unreal assets** (`Content/Generated/**`) are tracked in git (LFS). They are reproducible from the scripts, but a fresh clone must run without regenerating them. The ignore rule is now `/Generated/` (repository root only).
  - **Performance profile:** the gallery records average FPS and worst frame per framing in `gallery_fps.csv`. Framings can set their own simulation time, so the Saturn shadow is reviewed at the 2017 solstice, with the rings open about 27°. At the scenario date the Sun is only about 2° above the ring plane.
- Consequences: the presentation is illustrative and is disclosed in the UI. Atmosphere colours are presentation data, not measured spectra.

## ADR-021 — Exploration gameplay: saves, bookmarks, discoveries, assisted spacecraft, landing prototype

- Date: 2026-11-30
- Status: Accepted (M5)
- **Save format:** JSON (`"schema": "rue.exploration-state"`, `schemaVersion` 1) in `Saved/SaveGames/<slot>.rue.json`, rather than a binary `USaveGame`.
  - The file is human-readable, diffable, and validated with the same strictness as catalogs (`Save/RueExplorationState`). The round trip is tested headless.
  - The `ExplorationSaveGame` name in SYSTEM_ARCHITECTURE.md is a proposal, so this choice does not conflict with it.
- **Load is all-or-nothing:**
  - Parse errors fail the whole load, as do non-finite numbers, invalid IDs, out-of-range values, a newer schema version and duplicate names or IDs.
  - Before anything changes, the time range and the view's anchor body are checked against the loaded catalog.
  - Unknown keys and unloaded datasets are reported as warnings.
- **Writes are atomic:** a temporary file is moved into place, and the previous file is kept as `.bak`. Slot names allow only `[A-Za-z0-9_-]{1,32}`, so a slot name cannot traverse paths.
- **Views:** camera and ship poses are stored relative to an anchor body (focus, nearest body, or the ship's reference body). A view therefore keeps its meaning at any simulation time. Doubles are written with 17 significant digits, so they round-trip exactly.
- **Bookmarks and discovery log** (`FRueExplorationLog`):
  - Bookmarks: at most 200; names are trimmed, unique without regard to case, at most 64 characters, with no control characters. Going to a bookmark keeps the current time.
  - Discoveries: a body counts as visited within 10 radii of its centre. Only the first visit is kept. Recording starts once the opening view is placed, so the placeholder camera position never counts as a visit.
- **Spacecraft** (`Exploration/RueFlightModel`, pure C++):
  - Flight is *assisted*, not orbital mechanics:
    - The requested speed is 0.6 × the distance to the nearest surface (Shift ×10, wheel 0.01–100×), limited to the range 2 m/s to 0.5 c.
    - The velocity relaxes to the request with a time constant of 0.6 s.
  - Co-moving frame: the ship is stored relative to a dominant body, the one with the largest GM/d², with 1.1× hysteresis. A rebase keeps absolute position and velocity. As a result, accelerated time does not leave the ship behind. The UI labels this mode "assisted flight".
  - Surfaces are mean-radius spheres:
    - Contact at 3 m/s or less is a touchdown.
    - A faster contact slides along the surface. There is no damage model.
    - A single step integrates at most 0.25 s, so a frame hitch cannot carry the ship through a surface.
  - **Landing prototype (RUE-016):**
    - The autopilot engages below min(200 km, 0.5 R).
    - It nulls horizontal velocity, descends at height / 4 s (at least 1.5 m/s) and levels the ship.
    - Manual input cancels it.
    - A landed ship is held in the body-fixed frame, so it turns with the body.
- **Ship rendering** (`ARueSpacecraftView`):
  - Uses the Blender ship mesh.
  - The key light (6 lux under the manual exposure of ADR-017) comes from the true direction of the star. It switches off inside a body's umbra (cylinder test, no penumbra).
  - A 0.25 lux fill light stands in for planetshine and is presentation only.
  - The key light has the higher `ForwardShadingPriority`.
- **Near-surface patch:**
  - Shown below min(200 km, 0.1 R): a spherical cap on the *true* radius, 48 quadratic rings × 96 segments, around the camera's sub-point. It is needed because the 16k-triangle sphere's facets sag up to about 260 m (Moon) or about 1 km (Earth) below the true surface.
  - It uses the body's material, with vertices in the body-centred frame, so the pattern matches the globe.
  - Float vertex precision is about 0.6 m at Earth's radius, which is acceptable for a prototype.
  - Orbit overlays are hidden while the patch is shown.
- **Map view (M):** a top-down orbit view of the primary star from 2.2 × the outermost body distance. A second M restores the previous view exactly (near a surface since M16 in the body's own frame, so it returns to the same place on the ground while time runs; the system map and the galaxy map replace each other; ADR-035). Selection is never changed.
- **HUD occlusion:** the test is now in 3D (angle between directions < the occluder's angular radius). Ground whose centre is behind the camera therefore hides markers below the horizon.
- **Inputs** (runtime Enhanced Input):
  - V ship, J land / lift-off, Z/C roll, B bookmark, M map, F5/F9 quick save/load.
  - Gamepad: face-left ship, D-pad down land, D-pad up map.
- **Consequences:**
  - There is no terrain relief or surface detail texture: up close, surfaces are the illustrative procedural pattern.
  - Ships do not cast shadows on unlit surfaces.
  - Gravity is not applied in assisted flight (Phase-2 "dominant body" gravity is used only to choose the frame).

## ADR-022 — Deterministic procedural star systems

- Date: 2026-11-30
- Status: Accepted (M6, RUE-013)
- **Data first:**
  - `Rue::Procedural::GenerateSystem(profile, seed)` writes a schema-v2 catalog JSON document. It is loaded through the normal validating parser.
  - Generated systems therefore get the same checks, simulation, rendering and UI as real data.
  - Reproducibility is testable as byte-identical text: golden fixture `Data/TestVectors/procedural_neighbourhood-v1_seed42.json`.
- **Randomness:**
  - SplitMix64, checked against an independent Python implementation.
  - Independent sub-streams are hashed from (seed, purpose, index): star, layout, planet k, moons of k, moon j. A planet's draws never depend on the number of draws for another object.
  - The integer stream is platform independent. Derived doubles use std log/pow/exp/sqrt/cos, so bit-identical output is guaranteed for the same build and platform only. A different compiler may need the fixture regenerated (`RUE_WRITE_FIXTURES=1`) after review.
- **Versioning:**
  - `GeneratorVersion` (1.0.0) is recorded in every dataset (`generator` block) and in each provenance identifier.
  - Any output change for an existing seed must bump the version and regenerate the fixture. The fixture test enforces this.
  - The profile has its own ID and version (`rue.profile.neighbourhood` v1, `Content/Data/Profiles/`, strictly parsed).
- **Assumptions** are documented in the profile itself and copied into every dataset's `notes`. The main ones:
  - LeDrew (2001) neighbourhood class fractions.
  - Class mass ranges, with a Kroupa-slope power law within each class.
  - Piecewise zero-age main-sequence L(M) and R(M).
  - Planet spacing kept at ≥ 8 mutual Hill radii between apoapsis and periapsis; eccentricities redrawn, 0 after 16 draws.
  - Snow line at 2.7 au √L.
  - Chen & Kipping (2017) mean mass–radius relation.
  - Moons between 3 planet radii and 0.4 Hill radii; synchronous moon rotation.
  - Ring annuli at 1.2–2.4 planet radii.
- **Labelling (scientific-labelling review):**
  - The dataset, every object and every orbit/rotation/ring block are `procedural`; presentation stays `fictional`.
  - Provenance reads "RUE procedural star-system generator (not an observation)".
  - IDs are `proc.<profile>.s<seed hex>`; names are `PS-<seed hex>` with letter / Roman-numeral suffixes. They never resemble real catalogue designations.
  - The UI shows a PROCEDURAL banner, inspector notices, and "(procedural)" on search results.
  - The tag `temperate-orbit` describes irradiation only. The generator never uses the `earthlike` style and never claims habitability.
- **One active system:** the universe subsystem holds either the startup catalogs (Sol) or one generated system (`ActivateProceduralSystem` / `ActivateStartupSystem`).
  - Saves and bookmarks store only IDs. A procedural ID carries its seed, so loading a save or opening a bookmark regenerates the system (`EnsureObjectLoaded`).
  - Several systems placed in a galaxy is M7.

## ADR-023 — Design boards as design references

- Date: 2026-11-30
- Status: Accepted
- **Context:** the owner supplied three concept boards ("detailed design files to complete this project").
- **Decision:**
  - The boards are design references for scope, composition and UI. They are not data.
  - `Docs/Spec/05_VISUAL_DESIGN/DESIGN_BOARDS.md` maps every board element to Done / Planned (milestone) / Stretch / Out.
  - Where a board shows something the realism pillar or the data policy cannot support (spectacle effects, invented landscapes, values not sourced), the product either labels it `procedural`/`fictional` or leaves it out.
  - Concrete specifications on the boards are adopted as design parameters: ship 28.5 × 18.2 × 6.7 m, 120 t, max 0.35 c (M9), and an "Avg Temp" data row from sourced data (M8).
  - The app does not reproduce third-party logos shown on the boards.

## ADR-024 — Repository publication: private full mirror and public source mirror

- Date: 2026-11-30
- Status: Accepted (owner decision, asked explicitly)
- **Context:**
  - The owner first asked for a private repository holding the sources and the Claude session, then asked for it to be public.
  - The session transcripts contain personal data: an e-mail address and local folder names. They are already in the private repository's history.
- **Decision (owner's choice):**
  - `skdreamdev-src/realistic-universe-explorer` stays **private** and keeps receiving everything.
  - A new **public** repository `skdreamdev-src/realistic-universe-explorer-public` receives sources only, with its own clean history. It is built in `%LOCALAPPDATA%\RueSync\public` (short path) by `Tools/Sync/sync_to_github.ps1` and excludes `Docs/ClaudeSession/`, `.claude/` and the sync configuration.
  - Local folder paths in text files are replaced with placeholders in the public copy only.
  - A publication gate refuses to push if any mirrored text contains an e-mail address, local or user paths, the client folder names, credentials, or session files.
  - Public commits use the account's GitHub noreply address.
  - Both repositories sync after every prompt (Stop hook) and daily (scheduled task).

## ADR-025 — Galaxy-scale representation

- Date: 2026-11-30
- Status: Accepted (M7, RUE-010/RUE-014/RUE-017)
- **Data (sourced):**
  - `Tools/Data/fetch_deep_sky_sources.ps1` retrieves SIMBAD TAP records (CDS mirror at IDIA; the main CDS host redirected its query endpoints): ICRS positions with bibcodes, angular sizes, published distances (`mesDistance`, with bibcodes) and V magnitudes, plus the arXiv abstracts stating R0 = 8178 pc (GRAVITY 2019), z☉ = 20.8 pc (Bennett & Bovy 2019) and the 10 pc census (Reylé et al. 2021). Every file is listed with URL, time and SHA-256 in `Data/Sources/deep_sky/manifest.json`.
  - The Milky Way disc and bulge values (Bland-Hawthorn & Gerhard 2016) are in the review's full text, which may not be redistributed: the script keeps only its URL, SHA-256 and short quoted excerpts (`bhg2016_excerpts.json`), and fails if an excerpt is missing.
  - `Tools/Data/build_deep_sky_catalog.py` (offline, checks the manifest hashes) writes `Content/Data/Catalogs/deep_sky.json` (15 objects: the Milky Way, 8 galaxies, 4 nebulae, 2 clusters) and the galaxy profile `rue.profile.galaxy.milkyway.json`. The only hand-made inputs are the selection rules (which object, which published distance) and illustrative choices, which are classified `fictional`.
- **Schema:** schema v2 gains optional `astrometry`, `photometry` and `morphology` blocks and the `cluster` object type (DATA_DICTIONARY.md). An object with astrometry cannot have an orbit or a parent. The galaxy catalog is held apart from the star-system catalog and is never replaced by a system switch.
- **Frames:** ICRS → Galactic uses the Hipparcos rotation. The galactocentric frame follows the astropy convention: Sgr A* at the origin, the Sun at (−R0 cos θ, 0, z☉). Every star-system frame keeps ecliptic-J2000 axes and is placed by its origin in parsecs, so switching systems is a pure translation of the camera (`ShiftFrame`): no visible jump.
- **Procedural Milky Way (`rue.galaxy` 1.0.0, profile `milkyway-v1`):**
  - Density: thin and thick exponential discs normalised to the sourced local density of star systems at the Sun (339 systems within 10 pc); an exponential bar holding 30% of the systems, near end in the first quadrant; an illustrative four-arm spiral whose phase keeps the local density exact.
  - Brightness LOD (layered population): stars are split into luminosity decades. A band's stars are generated only in cells within the distance at which they reach bolometric magnitude 6.5 (no extinction), between 5 pc (every star near the camera) and 700 pc. About 118,000 stars are around the Sun. Each cell is an independent stream keyed by (band, cell), so any star regenerates from its ID `proc.milkyway-v1.b<band>.c<x>_<y>_<z>.k<n>`. No procedural star lies within 1 pc of the Sun. Cells are capped at 2048 stars; the rest of the galaxy is 50,000 integrated-light particles. The arms start outside the bar (the modulation ramps up from 60% of the bar half-length).
  - A galaxy star's system is the M6 generator run around that exact star (`GenerateSystemAroundStar`). The standalone M6 path is unchanged (golden fixture). Approaching within ~2,000 au of a galaxy star, or of the Sun, enters its system. G now visits a random galaxy star within 50 pc (since M16 picked by `FRueGalaxyModel::RandomStarNear` in about 20 ms, instead of listing every star within 50 pc for 6-9 s; ADR-035).
- **Rendering:** one `ARueGalaxyView` actor with instanced components (no actor per star). Each instance is a sprite placed on the GPU (`M_RueGalaxyPoints`, one vertex-shader node): offset from a double-precision anchor, anchor-to-camera vector per component, the same scaled-space distance compression as the system view, and flux-conserving brightness (L/d²).
  - Band layers are rebuilt on worker threads when the camera crosses a cell.
  - Deep-sky objects are illustrative particle models (by morphology) inside their sourced envelope, oriented by position angle and axis ratio, with brightness from their V magnitude where sourced. An object under 24 px on screen draws a 1/8 subset at 8× luminosity (same total light).
  - Sprites that would be invisible collapse to zero area, and sprites are truncated at 0.03 rad (overdraw).
  - Seen from inside the disc, the Milky Way's own light fades within 1–2 kpc and is dimmed by an approximate extinction (e-folding 1.5 kpc, ~0.7 mag/kpc). That turns a uniform glow into a band with structure towards the centre.
  - Open clusters draw members from the Kroupa (2001) IMF, not field fractions, so their B stars show.
- **Display gains** (presentation, disclosed in the UI): integrated galaxy light ×120 and nebulae ×16 relative to stars, so they are visible at all. Nebula and cluster luminosities without sourced photometry are illustrative values.
- **Benchmark** (audited UHD 630, 1280×720, `Tools\test.ps1 -Gallery`, `gallery_fps.csv` with A/B framings, `-RueProfileGpu` for a `ProfileGPU` breakdown): about 197,000 sprites drawn near Earth cost ~8 ms (32.5 FPS vs 42.2 FPS with the layers hidden); galaxy-scale framings run at 34–57 FPS. Before the reductions above the same layers cost 12–24 ms and the view towards the centre ran at 10 FPS. M9 quality presets will scale the budgets (limiting magnitude, particle counts).
- **Limitations:** main-sequence stars only (no giants or remnants), no extinction, no proper motion or Galactic rotation over time; real stars of the night sky were added in M8 (ADR-027). External galaxies are static impostor models.

## ADR-026 — Advanced simulation: time scales, selective N-body, tabulated Moon, eclipses

- Date: 2026-11-30
- Status: Accepted (M8, RUE-018 and the "events" and "improved time models" deliverables)
- **Time scales:** the simulation stays on TDB (ADR-006). The HUD now shows UTC, with TDB on a second line. The chain is TT = TDB (the difference is below 2 ms), TAI = TT − 32.184 s and UTC = TAI − ΔAT. ΔAT comes from the IERS leap-second table (`Content/Data/Time/leap_seconds.json`, 28 entries, last 2017-01-01 at 37 s). After the table's expiry (28 June 2027) the UTC text is marked "(estimate)"; before 1972 the HUD shows TDB.
- **Sourced blocks (schema v2):**
  - `temperature` (`meanK`, `kind`: surface, 1-bar level or effective) is the boards' "Avg Temp" row: NSSDC fact-sheet means and the IAU 2015 nominal solar 5772 K.
  - `stateVector` is a Horizons J2000 state relative to the parent, plus `systemGravitationalParameterM3S2`: the GM of the barycentre the state describes (Jupiter barycentre = BODY5_GM).
- **Gravity mode (RUE-018):** "Kepler" (default, the boards' "Normal") or "N-body", switched by a UI button and `rue.Gravity`.
  - Integrated bodies: the Sun, the 8 planet barycentres and the Moon. A planet with integrated satellites is placed off its system barycentre by their GM-weighted offsets.
  - Integrator: Yoshida 4th-order symplectic, 0.125 d fixed step. The Sun's post-Newtonian (Schwarzschild) term is included, with the velocity taken at the middle of each kick. Without that, the drift-kick lag gives a first-order error: Mercury drifts ~1,000″ in 27 years.
  - Determinism: results are a deterministic function of time, through checkpoints every 80 steps (10 d) in each direction and one final partial step. Supported span: ±500 years from J2000.
  - Per-frame budget: 3,000 steps, one budget per engine frame. A long jump shows Kepler, labelled "catching up", for a few dozen frames.
  - Accuracy against Horizons in 1950, 2026 and 2050: planets ≤ 1.53″ (Mercury) and ≤ 0.02″ for the others; Kepler model up to 400″. Energy is conserved to 2e-13 over 100 years (Newtonian), angular momentum to 4e-14. Twenty years forward and back returns within 35 m.
  - Before choosing these settings, I measured the alternatives offline. Integrating Earth and the Moon as one barycentre point costs 4″ on Earth. A velocity-independent Nobili–Roxburgh potential gave 14–83″.
- **Tabulated Moon:**
  - Data: JPL Horizons daily geocentric states, 1950–2050 (36,526 rows), interpolated with cubic Hermite polynomials. Errors: ~5 km estimated; 1.9 km measured at mid-interval against Horizons.
  - The table replaces the fitted Kepler Moon (errors up to 13,600 km) inside its span, in both gravity modes. The N-body Moon (point masses, 0.9–1.9 Mm in 50 years) is used only outside the table in N-body mode.
  - The ephemeris takes parent-relative overrides per body (`ERueStateSource`: Kepler, N-body, Table), and the inspector shows the position model.
- **Eclipses:**
  - The finder brackets syzygies on a 1-day grid and refines the greatest instant to ~1 s by golden-section search on the shadow-axis distance.
  - Positions: apparent, i.e. light-time corrected (the observer's aberration cancels). The Moon from the table, Earth from its catalog orbit.
  - Classification: solar by Meeus's fundamental-plane criteria; lunar by the umbra and penumbra with Danjon's 1/85 atmospheric enlargement.
  - Validation: against NASA's 2021–2030 catalogue (44 eclipses) every eclipse is found, no extra one, every type agrees, and the worst greatest-eclipse time error is 41 s. Predictions are offered only inside the Moon table's span.
  - UI: an EVENTS tab lists eclipses from a year before to three years after the simulation date, each with "Go" (time paused, framed). Console: `rue.Eclipses`, `rue.Eclipse.Go`.
- **Eclipse shadows (rendering):** the body, atmosphere and cloud materials compute the visible fraction of the solar disc behind one occluder sphere, using the true geometry in receiver radii (render positions are compressed). The view picks the occluder closest to each body's Sun line within reach of the penumbra. For an occluder with an atmosphere, an illustrative red tint lights the umbra.
- **Fixed on the way:**
  - Automatic system entry no longer runs during a fly-to. Visiting a star from Earth used to re-enter the Solar System on the first check; M7's test passed only because its star was brighter and nearer.
- **Limitations:**
  - No asteroids, Pluto, figure or tidal terms.
  - The N-body Moon is coarse.
  - Eclipse visibility paths and local circumstances are not computed.
  - Earth is drawn on the Earth–Moon barycentre orbit in Kepler mode (4,670 km).

## ADR-027 — Real night sky, named stars, fictional station, external parents

- Date: 2026-11-30
- Status: Accepted (M8, RUE-019; design boards "Avg Temp" and "space station")
- **Real sky:** `bright_stars.json` holds the 8,785 Hipparcos stars brighter than V 6.5 (VizieR I/239 via the CfA mirror; positions J1991.25, proper motion not applied).
  - It is drawn as one instanced galaxy-view layer anchored at the Sun. Distance is 1000 / parallax, or 1 kpc for the 59 stars without a positive parallax. Luminosity reproduces the catalogue V from the Sun; colour comes from B−V (Ballesteros 2012).
  - The procedural Milky Way leaves out its own stars that would be brighter than V 6.5 from the Sun (`realSkyLimitingMagnitude`, profile builder 1.1.0, generator `rue.galaxy` 1.1.0). It keeps their indices, so every other ID is unchanged; such stars are not drawn, listed or visitable.
  - Star sprites grow more with flux (`BoostSlope` 1.1, up to 7 px; flux conserved), so first-magnitude stars stand out.
- **Named stars:** `named_stars.json` (338 IAU WGSN names on Hipparcos records) is a galaxy catalog: searchable, inspectable, and the camera can fly to them. HUD markers show only the selected star and those brighter than V 1.5 from the camera. The object list shows the 15 brightest; the rest are found by search.
- **External parents:** a schema-v2 dataset may list `externalParents`, IDs its objects may name as parents that are defined in another dataset. The catalog accepts the dataset only if those parents are already loaded. Any other undeclared parent is still an error.
- **Fictional station:**
  - Asset: `Tools/Blender/scripts/make_space_station_v001.py` makes an original design: hub, 18 m habitat ring on four spokes, 77 m solar truss with four wings. It is 4,624 triangles, validated closed, imported with bounds and axes checked.
  - Data: `Tools/Data/build_fictional_station.py` writes the dataset `rue.fictional.stations`. It holds one spacecraft, "Tessera Station (fictional)", around Earth on an invented 600 km, 47° orbit converted to ecliptic-J2000 elements. Everything in it is classified fictional, and the inspector says so.
  - Rendering: the system view draws spacecraft records with the imported lit mesh, arrays facing the Sun. A key light switches off in a body's umbra or while the player's ship lights the scene.
- **Limitations:** catalogue stars are points (no sizes or systems), and there is no proper motion. The station's orbit is two-body (no drag, no J2 precession).

## ADR-028 — Polish and release: user settings, accessibility, quality presets, ship v002, packaging

- Date: 2026-11-30
- Status: Accepted (M9). The release itself waits for the owner's approval (IMPLEMENTATION_ROADMAP.md gate; PROMPT_05).
- **User settings:** `URueUserSettingsSubsystem` keeps per-user preferences in `Saved/rue_user_settings.json` (schema `rue.user-settings` v1), saved on every change.
  - Malformed or out-of-range values keep their defaults and are reported (log and settings panel). Nothing is silently clamped, and booleans must be JSON booleans.
  - The settings panel (F10 or the Settings button) covers: text size 75–200%, high contrast, look sensitivity 0.25–4×, invert vertical look, movement speed 0.25–4×, quality (Low, Medium, High), window mode (windowed, borderless, fullscreen) and gravity mode. The gravity button stores its choice there too.
  - Brightness is the boards' "display mode": enhanced visibility (the M7 display gains for galaxy light and nebulae) or realistic (the stars' exposure for everything). The scale disclosure says which is active.
- **Accessibility (UX_SPECIFICATION.md):**
  - Text scale and contrast rebuild the Slate overlay with a scaled font and an opaque high-contrast palette.
  - Every on/off state is spelled out, and the active choice carries a chevron, so colour is never the only indicator.
  - Keyboard remapping: single-key actions can be rebound in the file (`"keyBindings": {"Pause": "P"}`), applied at the next start. Gamepad, mouse and the WASD/QE movement axes stay fixed. There is no in-app rebinding UI.
  - The panel shows the file as `Saved/<name>`, never an absolute path: screenshots are published.
- **Quality presets** (the boards' "quality level"):
  - High is the M8 view.
  - Medium keeps band stars within 75% of each band's generation radius, and draws deep-sky objects under 48 px with their reduced layer.
  - Low keeps 50% of the radius and half the Milky Way light particles (each twice as bright: same total light), and always uses the reduced deep-sky layer.
  - The real Hipparcos sky is always complete.
  - Render resolution is not part of the presets: an explicit 85% screen percentage measured slower than the engine's automatic value at 1280×720.
  - Sprites near Earth: High 167,991, Medium 86,352, Low 45,356 (galaxy instances drawn).
- **Window mode:** the first apply only records the mode. Applying it at startup switched the window to the engine's stored 1920×1080 and overrode `-ResX/-ResY`; the benchmark caught this (frames looked 15–40% slower). A later change sets an explicit resolution (desktop for borderless or fullscreen, the current size for windowed) and saves GameUserSettings.
- **Ship v002:** `make_spacecraft_explorer_v002.py` resizes the v001 design to the boards' 28.5 × 18.2 × 6.7 m. Blender validates it to ±2%; measured exact. The asset name is unchanged.
  - The landed clearance becomes 4.15 m (the pad soles are 4.14 m below the pivot).
  - The assisted-flight cap is the boards' 0.35 c.
  - A ship panel in the inspector shows the design figures: size, 120 t and crew 4–6 (design figures; there is no mass model), the cap, and the speed in m/s and c.
- **Packaging:** `Tools/package.ps1` runs BuildCookRun (Win64, Development or Shipping) into `Saved/Packaged/<config>`. With `-Smoke` it runs the packaged game headless with every runtime scenario and reads their report.
  - Two cook defects were found this way and fixed. The generated meshes and materials are loaded by path, so they need `DirectoriesToAlwaysCook=/Game/Generated`. Non-Shipping game targets now compile the project's automation tests (`bForceCompileDevelopmentAutomationTests`); Shipping stays test-free.
  - UBT is called with `-WaitMutex`, because another project on this machine shares the engine's build mutex.
  - These are local verification builds. Publishing a release needs the owner's approval.
- **Notices:** `THIRD_PARTY_NOTICES.md` lists the engine, the tools and every data source, with the credit recorded in the data.
- **Not done (approval or scope):**
  - Real planetary imagery would mean downloading assets with licence implications (CLAUDE.md approval gate): proposed, not fetched.
  - Terrain relief, a cockpit interior and other platforms remain Stretch.

## ADR-007 — Blender executable location

- Date: 2026-11-29
- Status: Accepted; implemented in M3
- Context: The only Blender found is the portable 5.2.2 LTS inside another project's folder (`<local folder>\tools\blender-5.2.2-windows-x64\`).
- Decision: Pin Blender **5.2.2 LTS**. Asset scripts resolve the executable from the `RUE_BLENDER_EXE` environment variable, then from the git-ignored `Tools/local.settings.json`. The path is never hard-coded in versioned scripts.
- Consequences: If the other project moves or deletes its copy, only local configuration changes.

## Pending decisions

- ~~Installed Unreal Engine version~~: UE 5.8.3 (ADR-003)
- ~~Blender version~~: 5.2.2 LTS (ADR-007)
- ~~Source-control provider and repository~~: local git with LFS, no remote yet (ADR-004)
- Initial target PC hardware: **open; decide before M2.** The dev machine (Intel UHD 630 iGPU, driver deny-listed by UE 5.8, used over RDP) can't support visual review or performance targets.
- Initial astronomical dataset sources and licenses: **open; needed for M2** orbital elements.
- Exact rendering quality target: **open**; depends on the hardware decision.

## ADR-029 — Completion (M10): in-app key rebinding, proper motion, eclipse ground tracks, release

- Date: 2026-12-01
- Status: Accepted (M10). The owner answered the release question (ADR-028) with "complete this project end to end": read as approval to package Shipping and publish to the private repository. The public mirror stays sources-only (the owner's standing choice).
- **Scope:** the engineering items of the M9 remediation plan (`Docs/RELEASE_AUDIT_M9.md` §11) that need no approval: an in-app key-rebinding screen with reset buttons, proper motion for the real sky, and eclipse visibility paths with local circumstances. Mapped planetary imagery still needs the owner's approval (asset download with licence implications) and stays proposed.
- **Key rebinding:**
  - The settings panel lists the 22 remappable single-key actions. "Change" captures the next key press through Slate (Escape cancels, except for Deselect, whose default key is Escape; since M16 a second click on the button also cancels), and the new key applies at once: the controller swaps in a rebuilt Enhanced Input mapping context.
  - `FRueUserSettings::ValidateBinding` refuses non-keyboard keys, the fixed movement and roll keys (WASD/QE, Z/C) and a key held by another action, giving the reason. A file that gives two actions one key keeps both defaults, with a warning.
  - Only keys that differ from the default are stored. "Reset keys" and "Reset all settings" are in the panel. Tooltips, the hint line, messages and labels show the current keys (messages and labels since M16).
- **Proper motion:**
  - Hipparcos `pmRA` (mu_alpha cos delta) and `pmDE` are fetched with the positions. `rue.star-catalog` v2 adds the two columns and `positionEpochSecondsSinceJ2000`. Named stars gain optional astrometry fields in SI: `properMotionRaCosDecRadPerS`, `properMotionDecRadPerS`, `positionEpochSecondsSinceJ2000` (all three or none; above 1e-11 rad/s, 65 arcsec/yr, is refused).
  - Motion is linear space motion at the catalogue distance (`Rue::Galactic::PropagateIcrsPc`). The catalogue has no radial velocities.
  - The sprite layer is re-packed when the date moves by 0.1 yr (at most 0.7 arcsec for the fastest star). Named stars are placed at the simulation date by `LocateGalaxyObject`, so labels, markers and fly-to follow their sprites.
  - Validation: six high-proper-motion stars propagated from J1991.25 land on SIMBAD's independent J2000 positions within 0.04 arcsec. The exception is mu Cas, an astrometric binary whose Hipparcos and Gaia motions differ by 58 mas/yr: it lands within 1.0 arcsec. Without propagation the offsets are 20–62 arcsec.
- **Eclipse ground tracks (`Rue::EclipseGround`):**
  - The same apparent Sun and Moon as the eclipse finder are turned into Earth-fixed coordinates with IAU 1976 precession and GMST (IAU 1982) at UT1 ~ UTC from the leap-second table; nutation and polar motion are neglected (< 20 arcsec). Earth is the WGS 84 ellipsoid.
  - Results: the greatest-eclipse point (the axis on the ground, or the nearest point when it misses), signed gamma, magnitude, the Sun's altitude, the central duration (contacts by bisection), the path width (the umbra footprint projected across the track, so low-Sun footprints are right) and the central line (one point a minute).
  - The Events tab shows them; "Go" to a central eclipse draws the line on the globe (amber; the part already crossed is brighter). Ground tracks need UTC, so they exist from 1972 on.
  - Validation against NASA's Five Millennium Catalog for all 22 solar eclipses of 2021–2030: gamma within 0.0007, magnitude within 0.0016, point within 0.57 deg (NASA rounds to whole degrees), Sun altitude within 0.5 deg, central/non-central agrees.
  - Width and duration agree within 3% and 6.3 s, except the hybrid of 2023-04-20 (52 vs 49 km, 81 vs 76 s). Both scale with 1 / |magnitude - 1|. The residual matches a 0.08% difference in the Moon/Sun diameter ratio, which comes from NASA's solar and lunar radius conventions; this project keeps the IAU nominal Sun and the catalogue's mean Moon. The test tolerance is derived from that sensitivity.
- **Not done:**
  - Asteroid and Pluto perturbers, and Earth's J2 for the N-body Moon: the Horizons table is used in 1950–2050 anyway.
  - Giants and binaries in the procedural galaxy.
  - Terrain relief (Stretch).

## ADR-030 — Stellar populations (M11): red giants and white dwarfs in the procedural galaxy

- Date: 2026-12-01
- Status: Accepted (M11, after the 1.0 release). The owner asked again to "complete this project end to end by yourself". This milestone removes the documented limitation "procedural galaxy stars are main-sequence only", using sourced data and no approval-gated step.
- **Why:** away from the Sun, the procedural stars are the whole sky, and it had no giants. Yet giants are 43% of the Hipparcos stars brighter than V = 6.5 (3,776 of the 8,724 with a parallax), and white dwarfs are 5.5% of the local star systems.
- **Data:** the optional `evolvedStars` section of the galaxy profile, built offline by `Tools/Data/build_deep_sky_catalog.py` 1.2.0. The file is never edited by hand.
  - **Red giants:** the local luminosity function, measured from Hipparcos.
    - Selection: V < 6.5, B−V 0.75–1.80, M_V ≤ 2.5, within 100 pc.
    - Density by 1/V_max, with the volumes weighted by the thin disc's vertical profile.
    - T_eff from B−V and BC_V from T_eff (Torres 2010; Flower 1996, corrected).
    - Result: 884 stars, 2.57e-4 pc^-3, in 11 bins of 0.25 dex, peaking at the red clump (log L 1.5–1.75, about 4,760 K).
  - **White dwarfs:**
    - Density 4.49e-3 pc^-3, parsed from the Hollands et al. (2018) abstract.
    - Initial–final mass relation 0.109 M_i + 0.394 Msun (Kalirai et al. 2008). It is checked against the measured point in the paper's abstract: 1.16 Msun gives 0.53 Msun, and the fit gives 0.520.
    - Luminosity and surface gravity come from the Montreal 0.60 Msun cooling sequence (evolutionary models of Bédard et al. 2020): 53 rows, whose recomputed T_eff agrees within 0.25%.
    - At other masses, L scales with M at fixed age (Mestel) and the radius follows the Nauenberg (1972) shape.
  - **Population model** (approximate, stated in the profile):
    - constant star formation over 10 Gyr;
    - main-sequence lifetime t(M) = 10 Gyr × M / L(M), with the star profile's zero-age luminosity;
    - giant and later phases last 10% of that lifetime;
    - progenitors of 0.6–8 Msun, Kroupa slope 2.3.
- **Generation** (`rue.galaxy` 1.2.0): the new populations are added on top of the main-sequence systems.
  - Main-sequence bands, cell streams and IDs are unchanged. A test generates main-sequence cells with and without the section: 5,455 stars, all identical.
  - **Giants:** one band per 0.25-dex bin, each generated out to the distance where its brightest stars reach the limiting magnitude. Decade-wide bands would generate 2.6 times more giants than are ever seen. IDs look like `proc.milkyway-v1.g<bin>.c…`.
  - **White dwarfs:** one band per luminosity decade. Each band samples progenitor mass and cooling age from the population model, restricted to its luminosities. IDs look like `…w<exponent>…`, e.g. `wn4`.
  - Both populations follow the systems' spatial density; old stars have no separate scale heights. Both obey the real-sky replacement: a procedural giant that would look brighter than about magnitude 6.5 from the Sun is left out, because the Hipparcos stars stand in for it.
  - Evolved stars take the class letter and colour of the main-sequence class of equal temperature: giants are labelled like "K III", white dwarfs "D".
  - **Normalisation:** Reylé et al.'s 339 systems already include the white-dwarf systems within 10 pc, so the total local density is high by up to their 5.5% share. The main-sequence normalisation is kept so that every existing ID stays valid.
  - The integrated light still uses the main-sequence mean luminosity, because its display gain was set on it.
- **Visiting an evolved star** (`rue.starsystem` 1.1.0): planets are laid out around the main-sequence progenitor.
  - Around a giant, planets with periapsis within 3 stellar radii are left out (tidal engulfment; Villaver & Livio 2009).
  - Around a white dwarf, planets within 3 au of the progenitor are left out (engulfed on the asymptotic giant branch; Mustill & Villaver 2012). The survivors keep their eccentricity, and their semi-major axes grow by M_initial / M_final.
  - Main-sequence systems are byte-identical apart from the version string: the regenerated seed-42 fixture differs only there.
- **Budgets:**
  - Around the Sun: 118,115 main-sequence stars (unchanged; budget 120,000), plus 32,038 red giants and 32 white dwarfs. 99,370 of them are drawn; the Hipparcos stars stand in for the rest. A budget of 160,000 for all populations is added.
  - Gallery: 187,026 galaxy sprites drawn at Earth (M9: 167,991). FPS is 5–12% below M9, but another project's headless game session was running. Shot 20, whose sprite count is unchanged, still lost 5.5%.
- **Not modelled:** binaries; supergiants, neutron stars and black holes; separate ages and scale heights for old stars; extinction of individual stars; mass loss on the red giant branch.

## ADR-031 — Mapped planetary imagery (M12)

- Date: 2026-12-01
- Status: Accepted (M12).
  - The owner wrote "complete this project end to end by yourself 100% end to without me". This is read as approval for the step that had been waiting on them (ADR-028, M9 remediation plan): fetching licence-reviewed planetary imagery.
  - Only public-domain NASA and USGS products are used, with credit recorded.
  - The other owner-only steps stay as they were, because they cannot be undone or are not the project's to decide:
    - nothing binary is published publicly;
    - nothing is spent;
    - the GitHub release upload stays with the owner: Claude Code's permission check refused it three times.
- **Sources** (`Tools/Data/fetch_imagery_sources.ps1`). Raw files are cached outside the repository; `Data/Sources/imagery/manifest.json` records their URL, retrieval time, SHA-256 and licence.

  | Body | Source | Notes |
  |---|---|---|
  | Earth | NASA Goddard SVS 2915, Blue Marble 2002 (cloud-free land/ocean layer) | West and east hemispheres, each 4096 × 4096 |
  | Moon | NASA Goddard SVS 4720, CGI Moon Kit: LRO LROC WAC colour with polar fill | 4096 × 2048, "centered on 0° longitude" |
  | Mars | USGS Astrogeology, Viking global colour mosaic, 925 m/pixel | GeoTIFF, 798 MB |
  | Mercury | USGS Astrogeology, MESSENGER MDIS MD3 colour mosaic, 665 m/pixel | GeoTIFF, 797 MB; shown as luminance, since its bands are not visual colours |
  | Jupiter | NASA/JPL/SSI, PIA07782 (Cassini cylindrical map, December 2000) | — |

- **Normalisation** (`Tools/Data/build_imagery.py`, offline, Pillow and NumPy):
  - Every map becomes a 4096 × 2048 equirectangular image with north up, east to the right and −180° east at the left edge.
  - **Projections:** read from the GeoTIFF tags (Mars −180.008°, Mercury −180.000°) or from the quoted page statements (`imagery_excerpts.json`).
  - **Earth:** the two hemispheres are joined and checked against SVS's 2048 global map (mean difference 0.67, against 39.6 with the halves swapped).
  - **Mercury:** polar no-data pixels (3.7% of the map, within 6° of the poles) are filled with their row's mean.
  - **Jupiter:** the caption gives no longitude origin, so its placement is classified `approximate`. Its cloud features drift against System III anyway.
- **Feature checks** (all pass; they would fail for a shifted, mirrored or flipped map):
  - deserts against open ocean;
  - maria against highlands;
  - Syrtis Major and Acidalia against Hellas and Arabia;
  - Jupiter's equatorial zone against its belts.

  The unit tests repeat these checks on the imported textures through `Rue::SurfaceMaps::MapUv`, the C++ twin of the shader formula.
- **Rendering:**
  - **Data:** `Content/Data/Imagery/surface_maps.json` (`rue.surface-maps` v1) is presentation data, kept apart from the catalog's physical properties.
  - **Material:** `M_RueBody` (create_materials 1.4.0) samples the map by body-fixed longitude and latitude: the mesh frame is the body-fixed frame with Y mirrored, so lon = atan2(−y, x). Explicit gradients from whichever of two wrapped U coordinates is continuous (Tarini 2012) keep the ±180° seam free of artefacts. Bodies without a map keep the procedural look (`MapStrength` 0).
  - **Textures:** imported with the classic texture factory. The Interchange importer stored the image's absolute local path in the asset, which the public mirror's gate refuses. The textures are never streamed: sampling by gradients from body-fixed coordinates gives the streamer no UV density to work with. That is 5 × ~11 MB resident.
  - **Clouds:** mapped bodies no longer get the illustrative cloud shell, whose noise cells hid the real map.
- **Validation in the rendered gallery:**
  - The 2024-04-08 central line (validated against NASA in M10) runs over Mexico, the US and New England on the real map.
  - The Moon seen from the Earth side at full moon shows the familiar near side.
  - FPS is within a few per cent of M11 for the same framings. The new Moon and Mercury framings run at about 15 FPS because they look towards the Galactic centre, as M9's shot 46 does (same 187,026 sprites).
- **Not done:**
  - Venus (radar only, no visual surface), Saturn, Uranus, Neptune and the other moons keep the procedural look.
  - Terrain relief and detail textures: about 2.7 km per pixel on the Moon, 10 km on Earth.
  - No night lights; no real clouds over Earth.

## ADR-032 — Terrain relief from altimetry (M13)

- Date: 2026-12-01
- Status: Accepted (M13).
  - The owner asked again for the project to be completed "without any condition by yourself end to end". Every spec milestone and every P0–P2 requirement was already met, so the work continues with the documented limitations. Terrain relief appeared three times in that list: no relief on the globes, a smooth near-surface patch, and landings on the mean sphere.
  - Only public-domain NASA, PDS and USGS products are used, with credit recorded.
  - The owner-only steps are unchanged: nothing is published publicly as a binary, nothing is spent, and the GitHub release upload stays with the owner.
- **Sources** (`Tools/Data/fetch_relief_sources.ps1`). Raw files are cached outside the repository; `Data/Sources/relief/manifest.json` records URL, retrieval time, SHA-256 and licence, and `relief_excerpts.json` quotes each datum and unit statement.

  | Body | Model | Datum | Notes |
  |---|---|---|---|
  | Moon | LRO LOLA, `ldem_16` (NASA Goddard SVS 4720) | sphere of 1737.4 km | float km, 5760 × 2880, "centered on 0° longitude" |
  | Mars | MGS MOLA MEGDR `MEGT90N000EB` (PDS Geosciences Node) | areoid (3396.0 km at the equator) | int16 m, MSB, 5760 × 2880; the PDS label gives the layout and the extremes (−8177 and 21171 m) |
  | Mercury | USGS MESSENGER global DEM 665 m v2 (Becker et al. 2016) | sphere of 2439.4 km | GeoTIFF, int16 × 0.5 m (GDAL scale), 23040 × 11520, 531 MB |

- **Products** (`Tools/Data/build_relief.py`, offline, NumPy and Pillow), all equirectangular with −180° at the left edge:
  - A **slope map** (4096 × 2048 PNG, imported as a linear BC5 normal map): R and G hold the east and north slopes dh/ds, from central differences on the datum sphere. The encoding is signed-square (slope = sign(c) c² tan 60°), which resolves 0.006° near flat ground. A plain 8-bit normal resolves only 0.45°, too coarse for the gentle Martian plains near the terminator. B completes a unit vector, so a renormalising texture build leaves R and G alone. Within 3° of the poles the east spacing is floored at its 87° value.
  - An **elevation grid** (1440 × 720 int16 little endian, metres above the datum, 0.25° cells, 2 MB per body) in `Content/Data/Imagery/`, staged with the game. A raw `.r16`, not a PNG, so the editor never auto-imports it as an asset. It is tracked in LFS and treated as binary by the sync gate.
  - Elevations keep their source datum and are never scaled: the slopes are the true ones at the map's resolution.
  - **Pillow:** it decodes signed 16-bit TIFFs as 32-bit integers ("image file is truncated"), so the Mercury strips are read directly. The GDAL metadata declares a 0.5 scale (half-metres); the first build refused to run until it was handled.
- **Checks** (all pass; a shifted, mirrored or flipped model would fail them):
  - **Extremes:** each body's extremes match the published ones and sit at the right places:
    - Moon: −8982 m in Antoniadi, +10686 m at the far-side summit;
    - Mars: −8177 and +21171 m, the label's values;
    - Mercury: −5382 and +4497 m, matching Becker et al.
  - **Basins:** Tycho, Copernicus, Argyre, Hellas, Rachmaninoff and Rembrandt all have floors below their rims.
  - **Orientation:** a hillshade of each slope map matches the M12 imagery (Tycho, Olympus Mons's caldera and scarp, Rachmaninoff's double ring).
  - **Unit tests:** they repeat the feature checks through the C++ sampler. The slope textures agree in sign with the grids at 1555 of 1557 steep sample points.
- **Rendering:**
  - **Material:** `M_RueBody` (create_materials 1.5.0) samples the slope map like the surface map. The Tarini seam gradients are the same; layout −180° east.
  - **Shading:** it bends the normal by the east and north slopes in the body-fixed frame and lights with Lambert on it, faded across the geometric terminator (|N·L| < 0.02) so that sunlit slopes do not light the night side. Mountains do not cast shadows.
  - **Other bodies:** at `ReliefStrength` 0 the lighting is exactly M12's.
  - **Earth:** no relief layer. Its Blue Marble map already has shaded topography, and a second layer would shade it twice.
- **Landing and the near-surface patch:**
  - **Surface radius:** the flight model's surface is the mean radius plus the grid's bilinear elevation (`FRueFlightBody::Relief`). Altitude, the landing autopilot, touchdown and surface contact all use it.
  - **Saves:** a landed pose from a save made on the mean sphere moves onto the terrain.
  - **Patch:** its vertices are displaced to the same surface, with normals left radial because the slope map shades it.
  - **Globe:** while a relief body's patch is shown, its globe sinks below the deepest terrain (−0.2 % more for the facets), so it cannot hide basin floors. The patch covers 1.3 horizon radii, so the shrink is never seen.
  - **Ship spawn:** entering the ship keeps its minimum height above the terrain, not above the mean sphere.
  - **Scale band:** a camera below the mean sphere (in a basin) counts as "Planet approach". The M7 rule had used a non-negative altitude as its test for a focus body. `RUE.Runtime.GalaxyScenario` caught it: the exploration scenario's Moon landing now ends at −738 m.
  - **Mars datum:** elevations are relative to the areoid and drawn on the mean sphere. Absolute radii therefore differ from the real ones by the areoid's departure from that sphere: up to about 10 km, mostly its flattening. The globe is drawn with the catalog's triaxial radii, but the near-surface patch, the landing surface and the free camera's floor use the mean sphere, so they do not model it (corrected in M16).
- **UI:**
  - **HUD:** over a relief body the ship's altitude is "above the terrain", followed by the ground's elevation above the datum and the model's name.
  - **Inspector:** names the model, its range and its datum.
- **Not done:**
  - Relief for Venus (Magellan radar altimetry exists but is not visual), the icy moons and Earth (shaded in its map).
  - Cast shadows from terrain.
  - Detail below the grid and map resolution: 0.25° cells for landing; 2.7 km per pixel for shading on the Moon, 5.2 km on Mars, 3.7 km on Mercury.
  - Close to the ground the patch is smooth at 7.6 km per cell on the Moon.

## ADR-033 — Production models: ship v003, station v002, asteroid v002, astronaut and rover (M14)

- Date: 2026-12-01
- Status: Accepted (M14).
  - The owner wrote: "the model is not realistic, all model and characters must be perfect and realistic".
  - The M3–M9 models were blockouts: primitives with flat colours and no textures.
  - The design boards also show an astronaut and a rover. These were "Out (first release)" in `DESIGN_BOARDS.md`, so the owner's "characters" are read as those two.
  - All five models are original designs: no franchise resemblance, no agency insignia, flags or names.
- **Toolkit** (`Tools/Blender/scripts/rue_pbr.py` 1.0.0):
  - **Modelling:** hard-surface primitives (lofts, lathes, chamfered boxes, grid boxes, tubes). Every part is a closed shell welded on its own; there is no asset-wide weld, which would join coaxial rings into non-manifold edges.
  - **Panel lines:** plates are sunk 5–8 mm inside a 2.5–5 cm rim, so the seams read as painted lines. An explicit per-face inset is used: `bmesh.ops.inset_individual` returned zero offsets for runs of adjacent faces in Blender 5.2.
  - **Surfaces:** 22 physically based surfaces (paint, metal, glass, radiator, MLI foil, solar cells, suit fabric, rock, emissive lights). Each computes colour, roughness, metallic, a bump normal and emission from procedural nodes: per-panel tone and object-space grime.
  - **Texturing:**
    - one UV atlas (smart project, packed);
    - a Cycles CPU bake into float images (colour, roughness, metallic and emission through an emission shader; ambient occlusion; tangent-space normal);
    - NumPy composites them: base colour × softened AO, because space has no sky light; ORM; emissive;
    - a minimal PNG encoder writes the maps, so no colour management alters the data maps.
  - **Preview:** studio-free renders (hard key sun, faint fill, AgX).
- **Models** (all pass the closed-mesh, UV and dimension checks):

  | Asset | Script | Triangles | Notes |
  |---|---|---|---|
  | Ship | `make_spacecraft_explorer_v003.py` 3.0.0 | 13,600 | Exactly 28.5 × 18.2 × 6.7 m.<br>• Faceted two-tone hull with panel seams, an accent band and lit cabin windows<br>• Framed canopy; swept wings with radiators and wingtip pods carrying the navigation lights<br>• Twin nacelles with nozzle bells and glow; a stern thruster; a dorsal radiator fin with a strobe<br>• Spine, greebles, dish, antennas, sensor dome, RCS clusters, running lights<br>• Landing gear: pad soles 3.36 m below the pivot |
  | Station | `make_space_station_v002.py` 2.0.0 | 33,796 | Same 76.9 m span as v001, so the catalog's radius is unchanged.<br>• Plated hub with a gold MLI midsection, docking ports and approach lights<br>• Segmented habitat ring (18 m radius) with 192 lit window panes in pairs; four spokes with conduits<br>• Open lattice truss: longerons, frames, diagonal braces<br>• Four solar wings of 192 framed cells each; radiators, a high-gain antenna, navigation lights |
  | Asteroid | `make_asteroid_v002.py` 2.0.0 | 20,480 / 1,280 | Seed 7341. Six-octave relief (ridged at fine scales) and 34 power-law craters with rims; dark rock (albedo about 0.08) |
  | Astronaut | `make_astronaut_v001.py` 1.0.0 | 14,592 | 1.90 m, generic EVA suit:<br>• bearings, knee and elbow convolutes, hard upper torso with chest module and umbilicals<br>• life-support backpack, gloves with curled fingers, boots<br>• helmet: clear bubble, white visor assembly, gold sun visor, lights<br>• red thigh stripes. Pivot between the soles |
  | Rover | `make_rover_v001.py` 1.0.0 | 16,464 | Six wheels with chevron treads on struts and rockers; a windowed cabin with seams and an accent band; roof solar array; camera mast, beacon, dish, headlights. Pivot on the ground |

- **Unreal** (`import_assets.py` 1.1.0):
  - **Textures:** the baked maps are imported with the classic texture factory (Interchange stores absolute paths). BaseColor and Emissive are sRGB; ORM is linear masks; Normal is BC5 with green flipped (Blender bakes OpenGL normals).
  - **Material:** one lit material per asset under `/Game/Generated/Materials/Assets`, assigned to the mesh's single slot. Its `EmissiveStrength` comes from the manifest: ship 2.2, station 2.5, rover 2.5, astronaut 2. Blender's strength of 8 blew the engine glows and windows out to white in the first gallery. The engine glow also gets a dark saturated base colour, so sunlight does not wash it out.
  - **Path check:** every created package is checked for absolute local paths.
  - **Selective import:** `RUE_IMPORT_ASSETS` imports only the named manifests.
- **In the app:**
  - **Ship:** `FRueFlightTuning::ClearanceM` is 3.37 m. `RUE.Assets.GeneratedMeshes` checks it against the manifest's `landingClearanceM`.
  - **Crew:** while the ship is landed, the spacecraft view places the astronaut and the rover beside it. They stand on the local horizontal through the pad soles: the astronaut 8 m ahead and 7.5 m to the right, facing the ship; the rover 4 m ahead and 12.5 m to the right. Both are in view of the chase camera, clear of the nacelle and the wing. They are lit by the same key and fill lights. They are static props: no walking, no driving.
  - **Parked ship:** a landed ship now stays drawn at its body-fixed landing pose when the camera leaves it (free or orbit camera), until it is launched again. Before, it vanished. A parked ship rests on the terrain: the same settle as the flight model's landed branch. A gallery stop had placed the ship on the mean sphere, and before this fix the ship and its crew floated about 4 km above a low Martian site. A new gallery framing (`LandedCrew`) uses this: a free camera at eye height on the terrain, about 19 m from the astronaut.
  - **Free camera:** within 0.2 radii of a body the free camera's up axis (roll, yaw, vertical movement) is the local vertical, so the horizon is level near a surface. Before, it was always ecliptic north, which tilted the horizon on most of a planet. A `-RueGalleryOnly=<a>+<b>` option runs selected gallery framings (development aid).
  - **Inspector flicker:** the Shipping launch check of the first 1.3.0 build caught the inspector's rows drawn on top of each other. The inspector rebuilds its rows every 0.25 s during the widget tick, after Slate's layout prepass, so in that frame they had no desired size. This had been the case since M2, a one-frame glitch at each rebuild. The overlay now runs the prepass on the rebuilt inspector at once.
  - **Station:** the catalog's source identifier names v002.
- **Not done:**
  - These are procedural, hand-tuned models, not sculpted or photoscanned. Up close, the astronaut and the rover read as good game props, not film-grade characters.
  - No animation or rigging; no on-foot or rover gameplay.
  - The asteroid is still not drawn in the app (as in M3).
  - The ship's engine glow is static.

## ADR-034 — Narrated video guide and first-use fixes (M15)

- Date: 2026-12-01
- Status: Accepted (M15).
  - The owner wrote: "I don't understand anything how to use this program, make a video guide for use", then "go end to end".
- **Video:** `Docs/Guide/RealisticUniverseExplorer_VideoGuide.mp4`, with English subtitles in the `.srt` beside it.
  - It runs about four minutes, in 23 chapters: starting the program, the screen, visiting and looking around a planet, time, search, the system map, flying the ship, landing on the Moon, walking around beside the astronaut and the rover, bookmarks and saving, the galaxy map, coming home, settings, and a quick-reference card of the main keys.
  - Everything shown is filmed from the real program. The highlights, key badges, captions, and the title and reference cards are drawn on afterwards (until M16, the typing in the search box was too; since M16 the tour types into the real search box).
- **Pipeline** (`Tools/Guide/README.md`), made only with what is on the machine:
  - **Script:** `video_script.json` holds the narration and overlays.
  - **Voice:** `make_narration.ps1` uses the offline Windows speech voice (System.Speech).
  - **Filming:** the automation test `RUE.Runtime.VideoTour` acts out each chapter for as long as its narration lasts. It runs rendered at a fixed 20 fps time step and saves every frame. The landing is filmed as a 4× time-lapse.
  - **Composing:** `compose_video.py` adds the highlights (one at a time, in step with the narration), key badges, typing in the search box, a caption band with the chapter and subtitles, and title and reference cards. It mixes the narration and encodes H.264 + AAC with ffmpeg.
  - The tour starts at the full moon of 2024-04-23 and changes settings only in a scratch file.
- **Capture lessons:**
  - A screenshot request is fulfilled by the next frame's draw, so each chapter waits one frame before the next one changes the scene. Before this, every still showed the following chapter.
  - Flying straight at the ground ends in a gentle 2 m/s touchdown of its own, so the tour stops its approach at about 120 km and lets J do the landing.
  - One capture session hung (one core busy, no frames for 17 minutes) while other projects' editors shared the iGPU. That session was stopped and the capture run again.
- **First-use fixes found while scripting the narration:**
  - **Re-entering a parked ship:** near a parked ship (within 100 km), V gets back into it. Before, V launched a new ship at the camera and abandoned the parked one.
  - **Braking:** assisted flight brakes with a 0.25 s response (`BrakeTimeS`) and still accelerates with 0.6 s. The target speed falls with the altitude, so with the old 0.6 s lag a head-on approach was underdamped. Holding W towards the Moon hit the ground from 95 km at 248 km/s (seen in the tour's HUD). It now slows to a gentle touchdown, which `RUE.Exploration.Flight` checks. Boost could still make a hard contact, and so could movement speeds above about 1.1× (superseded in M16: braking is at least critically damped at every speed and with Boost, ADR-035).
  - **Free-camera speed:** the free camera and assisted flight take their speed from the distance to the terrain where a body has relief, not to the mean sphere. Near a high site the camera no longer rushes away.
  - **Walking around a parked ship:** the free camera now travels with the nearest body, and within 0.2 radii of its surface it also turns with it, as if standing on it (`CarryWithFreeAnchor`).
    - Before, the free camera stayed fixed in space. Stepping out of a landed ship (V) left it behind at the Moon's orbital speed, and within seconds the screen showed only stars (seen in the tour).
    - The clock advances after the actors tick. A switch to free flight (V, Tab) therefore comes with the camera placed at the previous clock time.
    - The anchor (`RecordFreeAnchor`) is recorded every frame in every mode, from the states the camera was placed with. When it was taken only once free flight began, the first free frame started 1.5 km behind at 1 s/s (20 fps), inside the Moon.
    - `RUE.Runtime.ReliefScenario` steps out at Tycho while time runs at 3600×. The Moon moves 143,145 km, and the camera stays 34.93 m from the ship with the same bearing, as in the chase view.
    - The step-out message now says how to get back in.
  - **One time per frame:** the simulation clock now advances before any actor ticks (`FWorldDelegates::OnWorldPreActorTick`), not as a tickable subsystem.
    - Tickables run between `TG_PostPhysics` and `TG_PostUpdateWork`. The pawn (`TG_PrePhysics`) therefore placed the camera and the ship one clock step before the views drew the bodies.
    - A landed ship sat about 1.5 km off the Moon's drawn terrain at 1 s/s and 20 frames/s (the Moon moves about 30 km/s), so the landing and the landed crew showed no ground. At high time rates, orbit views were off-centre by a body's motion per frame.
    - This had been in place since M1. The gallery did not show it because it films with the clock paused.
    - `RUE.Runtime.ReliefScenario` now checks a landed ship at 3600× against the Moon's state of the same frame: 0.000 m.
  - **Walking:** the free camera keeps at least 1.7 m (eye height) above a solid surface, on the terrain where the body has an elevation grid (`KeepFreeCameraAboveSurface`). Its slowest speed is now 3 m/s near the ground (0.6 × max(distance, 5 m)) instead of 60 m/s (100 m floor).
    - Holding Q with Shift at Tycho stops at 1.700 m (`RUE.Runtime.ReliefScenario`).
    - Before, a few seconds of walking forward along a downward view went through the ground and showed only stars.
  - **Filming off-screen:** the tour is filmed with `-RenderOffScreen`. In a visible window, frames stopped being saved partway through one capture, while the tour logic carried on (probably a minimised window or a locked remote session).
  - **Building beside another project:** `Tools\build.ps1` passes `-NoHotReloadFromIDE` when only another project's Live Coding session runs. UBT refuses to build during any Live Coding session for the same executable, and every launcher-engine project shares `UnrealEditor.exe`. The guard is kept when this project's own session runs.
- **Not done:** the narration is a synthetic voice in English only, and there is no interactive in-app tutorial.

## ADR-035 — Deep audit and fixes (M16)

- Date: 2026-12-02 to 2026-12-04
- Status: Accepted (M16). The owner asked to "check deeply and deeply to find any bugs and complete all end to end". Two points are the owner's to decide (see the end).
- **Audit:** 17 independent reviewers (11 by area, 6 by lens) plus 5 sent by a completeness critic found 125 raw findings, 83 after merging. Each finding was checked by three independent skeptics (code path, reachability, documented intent) and counted with at least two votes: all 83 were confirmed. The list, with the outcome of each, is `Docs/AUDIT_M16.md`.
- **How it was fixed:** nine groups of files in parallel (no builds), each reviewed independently and refined, then the cross-file changes and the overlay layout. The integrator built, tested and documented everything (STATUS M16).
- **Decisions made by the fixes** (each amends the ADR named):
  - **Floating point (ADR-006):** the module is IEEE-precise for every target (`FPSemanticsMode.Precise`). Packaged builds up to 1.3.1 were compiled with `/fp:fast`, which folded the clock's double-double sum away: from about 1e13 s the rate was wrong, and from 2^48 s time stalled at 1 s/s. The packaged smoke test now runs the clock, time-scale, validity and procedural unit specs on game-target code.
  - **Validity spans (ADR-015):**
    - Outside an orbit's validity span the a, e and i rates are held at the span's edges, while the node, the argument of periapsis and the mean anomaly keep their rates. Every catalog orbit stays a bound ellipse over the whole ±1e17 s clock range; before, the planets fell into the Sun from +10.6 kyr (Saturn) to +38 kyr (Earth).
    - Rotation blocks whose IAU pole has linear terms (Mercury, Earth, the Moon, Mars, Jupiter, Saturn) carry a validity span of J2000 ± 20 Julian centuries (years 0-4000), written by `build_solar_system_catalog.py` 1.2.0. Outside it the linear pole terms are held; W and the periodic terms keep running. Earth's axial tilt therefore stays 23.44-23.50° at any time (before: 35.6° at ±10 kyr, 92.5° at ±20 kyr).
    - The span is a project choice: the IAU gives no span. Over ±20 centuries Earth's linear pole stays within 0.146° of the IAU 1976 precession, and the builder fails above 0.15°. The owner may choose another span.
    - The inspector shows a notice outside either span and tags the axial tilt "approximate". There is no long-term precession model.
  - **Orbit lines (ADR-020):** a body placed by the Moon table or the N-body model gets the osculating ellipse of its current state as its line, so the line passes through the drawn body again (the Moon's missed it by 1.5-4.7 lunar radii, and the N-body planets' lines by 2-30 radii).
  - **Views and saves (ADR-021):**
    - A free view within 1.2 radii of a body is saved in the body's own frame, marked with the optional view key `"bodyFixed": true` (the schema version stays 1, and files without the key keep their meaning). Builds up to 1.3.1 load such a view with a warning and place it in ecliptic axes.
    - The camera reaches the frame's clock time right after the clock steps (`URueClockSubsystem::OnClockTicked`), so B, F5/F9, M/N and V never see the previous frame's camera. Before, V beside a parked ship discarded it at 600× and above, and bookmarks came back about 1 km off at 1× and thousands of km off at 3600×.
    - Saved distances are bounded by 1e25 m (`Rue::Save::MaxViewDistanceM`) instead of 1e22 m, and azimuths are wrapped in constant time (a hand-edited 1e17 used to hang the game).
    - A load or bookmark jump whose anchor check fails restores the previous system, so it changes nothing.
    - The system map and the galaxy map replace each other, and any other change of view (a focus, a bookmark, a load, the ship, Tab) leaves both.
    - Tab during a fly-to ends the flight where it is; Tab after a seamless system entry orbits the nearest body of the new system.
  - **Flight (ADR-021, ADR-034):**
    - Assisted flight brakes at least critically damped at every gain: brake time min(0.25 s, 1/(4k)), with k = 0.6 × speed multiplier × boost. The cruise target is measured to the landing gear.
    - A head-on approach touches down at 2 m/s or less at every speed multiplier from 0.01 to 100, with Boost, at 10-60 fps (192 cases in `RUE.Audit.Flight`). Before, multipliers above about 1.1× hit the ground at up to 32 km/s.
    - Every touchdown leaves the ship upright on its gear, keeping its heading. Before, a head-on landing stood the ship on its nose, 14 m underground.
    - Releasing the controls stops the ship faster above 1.67× and with Boost than at 1×. That is intended.
  - **Procedural generation (ADR-022, ADR-025):**
    - Generator `rue.starsystem` 1.2.0: synchronous moons spin at exactly the mean motion the propagator uses. The seed-42 golden fixture was regenerated, with 18 lines changed (versions, one rate and its note). Saves are unaffected, because IDs carry the seed, not the version.
    - `FRueRandom::PoissonTruncated` tabulates only the terms that can change the draw, and the draws stay bit-identical (23,040 draws compared with the full table).
    - "New system" (G) picks its star with `FRueGalaxyModel::RandomStarNear`: about 20 ms near the Sun, instead of a 6-9 s freeze listing 760,465 cells.
    - The real sky replaces the naked-eye procedural stars only while the real star catalog is loaded.
  - **Eclipses (ADR-026):**
    - The EVENTS tab searches its window in 16-day chunks on the whole-day grid from J2000, within a 3 ms budget per frame. The chunks are cached, so a moved window searches only its new chunks. The relative dates ("in N d", "today") are computed when drawn. Before, a 4-year search ran in one frame every 180 simulated days.
    - The eclipse source propagates only Earth's orbit for the Sun: bit-identical, and about 24 times cheaper.
    - Searches that start at a non-whole day find greatest instants up to a second different from before. The NASA comparisons allow 60 s.
    - Go keeps the movement speed.
  - **Rendering (ADR-020, ADR-027, ADR-032):**
    - The near-surface patch appears 200 km above the drawn surface, including the equatorial bulges of Earth, Jupiter and Saturn. While it is shown, every globe sinks below it, but the atmosphere and cloud shells keep their size.
    - A body hides markers below the horizon down to its deepest ground, so this works in basins such as Tycho and the lunar maria.
    - The player's ship lights the scene only while flown or parked within 100 km, the V re-entry range.
    - The station is drawn at any distance.
    - The real-sky layer is anchored near the camera when the camera is far from the Sun, so named stars no longer vanish when flown to.
    - Relief has one height at each pole: the last half cell blends to the polar row's mean.
  - **Input and settings (ADR-018, ADR-021, ADR-028, ADR-029):**
    - **Gamepad:** RB selects the body or marker nearest the centre of the view.
    - **Escape:** it closes an open settings panel before it deselects, and Escape can be given back to Deselect in the panel.
    - **Refused keys:** F11 (the viewport's fullscreen toggle) and, in development builds, the console key cannot be bound.
    - **Engine debug keys:** `DefaultInput.ini` clears the engine's debug key bindings (`!DebugExecBindings=ClearArray`). In development builds, F5 also switched to the shader-complexity view and F9 wrote a screenshot.
    - **Display mode:** the panel shows the window mode actually in effect.
    - **Key names:** messages and labels name the keys currently bound.
    - **Clicks:** panel backgrounds take their own clicks. A click on an object-list row selects, and a second click within 0.35 s flies there, as in the 3D view and the guide.
    - **Inspector:** it has "Show orbit" / "Hide orbit" for the selected body (drawn even with orbit lines off, until O or a star-system change). "Bookmark" anchors the bookmark to the selected object.
  - **Overlay layout (ADR-028):** the overlay works at every text size (75-200 %).
    - Rows of buttons wrap, and the side panels widen above 100 %.
    - Drawing order: the search results above everything, then the settings panel above the inspector and the bars.
    - The status line ends with an ellipsis and shows the whole line as a tooltip.
    - HUD labels follow the text size, contrast and DPI.
    - A text-size or contrast change keeps the tab, the search, the scroll positions and any key capture.
    - Visible changes at 100 %:
      - the tabs take two rows;
      - Galaxy sits below New system / Sol;
      - a fourth inspector button goes on a second row;
      - EVENTS details take two lines;
      - F3 is a dark panel between the left panel and the inspector.
  - **Search:**
    - It finds designations printed in names (NGC 6822) and IDs typed with spaces or punctuation (HIP 677, M 31).
    - Procedural galaxy stars are found by their stable ID, and by their PS- name while on screen.
  - **Tests and tools:**
    - **Scratch settings:** every game-session scenario, the gallery and the video tour use their own settings file (`Rue::Tests::BeginRuntimeScenario`). `Tools\test.ps1 -Runtime` and the packaged smoke test pass `-RueUserSettings=rue_user_settings_session.json`, so the user's `Saved/rue_user_settings.json` is never read or written.
    - **Video tour:** it fails on missing frames and on a hard landing. `compose_video.py` refuses an incomplete capture.
    - **Launch check:** it watches `%LOCALAPPDATA%\UniverseExplorer\Saved\Crashes`, where Shipping writes crash reports. Before, it watched only the package folder, where Shipping never writes. That folder was found empty on 2026-12-02, so no crash was missed for 1.0.0-1.3.1. The check also requires a clean exit.
    - **Blender:** `run_blender.ps1` keeps Blender's whole output and decides by its exit code. The M14 scripts bake into `Saved/RueBakeStaging` and move the maps into `Art/` only after validation.
    - **Asset import:** `import_assets.py` checks the manifest hashes before it imports anything.
    - **Downloads:** the fetch scripts download to `.part` files and move them into place only when they are complete. `-UseCache` keeps a cached file only if it matches its manifest.
    - **Data:** `build_m8_data.py` 1.2.1 tags all 338 named stars with their constellation. 40 had lost it, including those of the constellations whose abbreviation has a second capital, such as UMa and CMa.
  - **Repository sync (ADR-024):**
    - The public mirror's gate refuses content it cannot read (zstd, gzip, xz, bzip2, 7-Zip), opens zip archives, looks for user paths in binary files and checks file paths. `-CheckPublicOnly` runs the gate alone.
    - The Blender save files (`Art/Source`) are no longer mirrored. The scripts in `Tools/Blender` rebuild them.
    - A transcript over 32 MB is stored as gzip parts of at most 32 MB of JSONL each. A finished part never changes, and each part is written to a temporary file first. Before, an oversized transcript truncated the previous snapshot and then deleted it, so the session had not been backed up since 2026-12-01 15:57.
  - **Video guide (ADR-034):**
    - The narration no longer overstates:
      - the period key is pressed a few times;
      - the bottom lines are the keyboard shortcuts, not all of them;
      - the keys of most actions can be changed;
      - the Galaxy button opens and closes the map;
      - the galaxy map is a model.
    - The tour types into the real search box and presses Faster step by step.
    - The reference card gained Esc and G.
- **Owner's decisions:**
  - **Public repository history (F51):** Blender saves zstd-compressed, which the old gate could not read. So the .blend files published since 2026-11-30 contain a user path (`C:\Users\...\Documents`), and one of them contains the client folder name. They stay in the public repository's history and LFS storage until the repository is deleted and recreated from a clean snapshot. That is a destructive, public action, so it has not been done.
  - **Search aliases (F116):** alias lists that are not part of a name (Luna, NGC 224, Bayer names) need an optional `aliases` field in the catalog schema, filled by the data builders. It has not been added.
- **Not done:** the gas giants' floor and patch still use the mean sphere, so below the cloud tops the patch lies 1,581 km (Jupiter) or 2,036 km (Saturn) under the drawn equator. Rotation and orbits have no long-term (multi-millennium) model. The other limitations are listed in STATUS.
