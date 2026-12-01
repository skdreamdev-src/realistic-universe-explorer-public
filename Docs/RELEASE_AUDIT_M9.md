# Release readiness audit — Realistic Universe Explorer (M9)

Date: 2026-11-30 · Engine: UE 5.8.3 · Platform: Win64 · Audit procedure: `Docs/Spec/09_CLAUDE_CODE/PROMPT_05_RELEASE_AUDIT.md`

> Superseded for the release by `Docs/RELEASE_AUDIT_1.0.md` (M10, 2026-12-01); this file is the release-candidate record.

**Verdict: release candidate, pending the owner's approval.** All P0 and P1 requirements are met with evidence, and every P2 requirement except RUE-020 (P3, VR) is met. No known crash or data-corruption defect is open. Every number below comes from a command that was run for this audit; nothing is carried over unverified.

What still needs a decision:
- the release itself (packaging a Shipping build and publishing it);
- a target PC for performance claims (all figures are from the audited Intel UHD 630 iGPU over RDP);
- whether to fetch licence-reviewed planetary imagery (an asset download behind the approval gate).

## 1. Requirements → implementation and evidence

| ID | Pri | State | Evidence |
|---|---|---|---|
| RUE-001 | P0 | Met | Development editor and Win64 packaged builds launch into the 3D scene. The packaged game ran all 7 runtime scenarios headless with 0 failures (`Tools\package.ps1 -Smoke`). |
| RUE-002 | P0 | Met | Stable-ID and duplicate-ID tests (`RUE.ObjectId`, catalog tests). Datasets with external parents are also checked across datasets. |
| RUE-003 | P0 | Met | SI units and a provenance block on every science value (test "provenance on every science block"). Import reports: `Data/Reports/*`. |
| RUE-004 | P0 | Met | Coordinate and scaled-space round trips from 1 km to 10 Mpc (`RUE.Coordinates`, `RUE.Galaxy`). |
| RUE-005 | P0 | Met | Clock tests; pause, rate, reverse and step at runtime (`RUE.Runtime.SolarSystemScenario`). |
| RUE-006 | P0 | Met | Selection by click, list and search, with the inspector (runtime and UI tests). |
| RUE-007 | P0 | Met | Kepler orbits and IAU rotation, visible and Horizons-validated (`RUE.SolarSystem`). |
| RUE-008 | P0 | Met | 152 unit tests and 7 runtime scenarios, all passing (section 3). |
| RUE-009 | P1 | Met | Kepler propagation against 36 JPL Horizons vectors. |
| RUE-010 | P1 | Met | Multi-scale navigation from 3 m (landed) to 1e24 m; monotonic flight from Earth to Andromeda; seamless system entry. |
| RUE-011 | P1 | Met (illustrative) | Configurable body materials, shells, rings and eclipse shadows; asset validation and gallery. |
| RUE-012 | P1 | Met | Search by ID, name, prefix and tag across the system and galaxy catalogs. |
| RUE-013 | P1 | Met | Deterministic generator, golden fixture, seed and version recorded. |
| RUE-014 | P1 | Met | GPU-placed instanced sprites (no actor per star) with LOD and quality presets; profiling in section 6. |
| RUE-015 | P1 | Met | JSON save and load round trip; runtime save/load/reject scenario. |
| RUE-016 | P2 | Met (prototype) | Controlled landing tests (unit and runtime). |
| RUE-017 | P2 | Met | Procedural Milky Way: determinism, statistics and performance profile. |
| RUE-018 | P2 | Met | Selective N-body: energy, momentum, reversibility and determinism tests; ≤ 1.53″ from Horizons. |
| RUE-019 | P2 | Met | Every import records URL, retrieval time, SHA-256 and licence (manifests and reports). |
| RUE-020 | P3 | Not started | VR is out of scope for this release. |

Non-functional requirements:
- **Accessibility:** scalable text, high contrast, colour never the only indicator, adjustable sensitivity and speed, file-based keyboard remapping. There is no in-app rebinding UI.
- **Offline:** no account or network is used at runtime. Data fetches are separate developer tools.
- **Reproducibility:** procedural seeds and versions are recorded, and every data build checks source hashes.
- **Stability:** no known crash.
- **Performance:** see section 6. The 60 FPS goal can't be evaluated without a target PC.

## 2. Clean builds

| Configuration | Command | Result |
|---|---|---|
| Editor, Development | `Tools\build.ps1` | Succeeded |
| Game, Development | `Tools\build.ps1 -Target UniverseExplorer` | Succeeded |
| Game, Shipping | `Tools\build.ps1 -Target UniverseExplorer -Configuration Shipping` | Succeeded (tests compiled out) |
| Win64 package, Development | `Tools\package.ps1 -Smoke` | BUILD SUCCESSFUL; `Saved/Packaged/Development/Windows/UniverseExplorer.exe`, 981 MB staged |

## 3. Tests

| Suite | Command | Result |
|---|---|---|
| Unit (headless, `-nullrhi`) | `Tools\test.ps1` | **152 / 152 passed** |
| Runtime scenarios (game session) | `Tools\test.ps1 -Runtime` | **7 / 7 passed**: solar system, exploration, procedural, galaxy, advanced simulation, polish (settings), gallery |
| Packaged build | `Tools\package.ps1 -Smoke` | **7 / 7 passed** inside the packaged game (headless), exit code 0 |
| Visual review (rendered) | `Tools\test.ps1 -Gallery` | 50 framings; evidence in `Docs/Evidence/M2`–`M9` |

## 4. Asset and content validation

- **Blender** (`Tools\Blender\run_blender.ps1 …`):
  - ship v002: PASS, 4,964 triangles, 28.5 × 18.2 × 6.7 m;
  - Tessera Station: PASS, 4,624 triangles, 38.1 × 76.9 × 40.8 m;
  - the M3 assets are unchanged.
  - Each asset is closed, with outward normals, UVs in the unit square, expected material slots and transforms applied (manifests in `Art/Manifests`).
- **Unreal import** (`Tools\Unreal\run_python.ps1 Tools\Unreal\import_assets.py`):
  - 8 of 8 assets passed the bounds, axes and slot checks (`Data/Reports/asset_import_report.json`).
  - The commandlet's exit code 255 comes from linker warnings on the regenerated folders, not from a failed check.
- **Materials** (`create_materials.py` v1.3.1): 0 Python errors.
- **Data:** every catalog loads with 0 errors and 0 warnings in the tests (solar system, deep sky, named stars, fictional station). The star catalog, leap seconds and Moon table pass their strict loaders.

## 5. Functional checks (automated, in the runtime scenarios)

Covered: launch; orbit and free camera; selection by click, list and search; time controls (pause, rate, reverse, step); save, load and rejection of bad saves; bookmarks; system map and galaxy map; ship flight and landing; procedural systems; flights across scales; gravity mode; eclipse "Go"; flying to the station; settings.

## 6. Profiling (audited hardware)

Hardware: Intel UHD 630 iGPU (driver deny-listed by UE 5.8), used over RDP. Window 1280×720, project renderer settings (ADR-017). Source: `Docs/Evidence/M9/gallery_fps.csv`, average FPS over 2 s per framing.

| Framing | Low | Medium | High |
|---|---|---|---|
| Earth from orbit | 39.2 | 36.5 | 32.4 |
| Towards the Galactic centre (from the Sun) | 26.6 | 18.0 | 16.2 |
| Galaxy sprites drawn near Earth | 45,356 | 86,352 | 167,991 |

Other framings at High: Moon 37 FPS, Sun 38 FPS, solar eclipse 32–33 FPS, station close-up 26 FPS, Orion sky 46 FPS, Andromeda 55 FPS.

The first shot of a session shows a one-off hitch of about 0.6 s (shader warm-up). These are iGPU figures and are not a release-grade target.

## 7. Provenance, licences and notices

- **Data:** every value carries `source` provenance. Raw downloads have manifests with SHA-256, kept byte-exact (`Data/Sources/** -text`). Import reports: `Data/Reports/`.
- **Notices:** `THIRD_PARTY_NOTICES.md` covers Unreal Engine (EULA), Blender (tool only), and NASA/JPL/NAIF/NSSDC/GSFC, IERS, IAU, ESA Hipparcos via VizieR/CDS, SIMBAD/CDS and the cited papers (excerpts only).
- **Assets:** generated meshes are original (manifests state the licence). No third-party asset ships.
- **Labels:** fictional content (procedural systems, the Tessera Station, presentation colours) is labelled in data and UI.

## 8. Logs

- **Editor-session runtime log:** no project (`LogRue`) warnings or errors. The only warnings are from editor-only UI modules loaded because the tests run the editor binary in game mode.
- **Packaged game log:** no project warnings or errors and no engine warnings. The one error line is the automation framework's HTML report template, which is not staged in packaged builds; the JSON report was written normally.

## 9. Known defects, unsupported scenarios, limitations

No open crash or data-corruption defect. Defects found and fixed in this milestone:
- the packaged build did not cook the generated meshes and materials;
- applying the window mode at startup overrode the launch resolution;
- the star-sprite count missed the catalogue layer;
- automatic system entry ran during fly-to flights (M8).

Limitations, all disclosed in `Docs/Spec/12_ROADMAP/STATUS.md`:
- Visuals are illustrative: no mapped imagery, no terrain relief, a rim-glow atmosphere.
- Physics scope: assisted flight with no mass model; N-body is point masses only; eclipse paths are not computed; UTC after June 2027 is an estimate.
- The procedural galaxy has main-sequence stars only. Catalogue stars are points without proper motion.
- Keyboard remapping is through the settings file only.
- Windows only.
- Performance is measured only on an iGPU.

## 10. Release notes (1.0 candidate)

- **Explore** the Solar System at true scale: JPL-validated orbits, IAU rotation, a Horizons Moon, sourced temperatures. Fly a spacecraft (28.5 m explorer, 0.35 c cap), land on bodies, and visit the fictional Tessera Station.
- **Navigate** from a planet's surface to the Local Group in one continuous camera: system map, galaxy map, search, bookmarks, save and load.
- **See** the real night sky (8,785 Hipparcos stars, 338 named) over a procedural Milky Way built from published structure, with 15 real galaxies, nebulae and clusters at catalogue positions.
- **Simulate:** time control from real time to centuries per second; optional N-body gravity; eclipses predicted and shown (NASA 2021–2030 reproduced within a minute); UTC with leap seconds.
- **Generate** reproducible procedural star systems by seed, around any star of the procedural galaxy.
- **Adjust** text size, high contrast, look sensitivity, speed, quality (Low, Medium, High), brightness (enhanced or realistic), window mode and keyboard remapping.

## 11. Prioritised remediation plan

1. **(Decision) Target PC and performance goal.** Profile on a discrete GPU, set the 60 FPS preset target, and review visuals on proper hardware. Blocks performance claims, not the build.
2. **(Decision) Release approval.** Package Shipping (`Tools\package.ps1 -Configuration Shipping`), run a manual pass of the packaged game on a clean machine, then publish.
3. **(Approval needed) Real imagery.** Licence-reviewed planetary maps (for example NASA public-domain mosaics) for the major bodies, behind the presentation styles.
4. **UX.** An in-app key-rebinding screen; a settings reset button.
5. **Simulation.** Asteroid and Pluto perturbers and Earth's J2 for the N-body Moon; eclipse paths and local circumstances.
6. **Content.** Proper motion for catalogue stars; giants and binaries in the procedural galaxy; terrain relief near the surface (Stretch).
