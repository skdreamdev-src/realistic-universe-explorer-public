# Repository orientation (added at M0 setup, 2026-11-29)

This repository is the Unreal Engine project for Realistic Universe Explorer.

- The specification package is unpacked in `Docs/Spec/`. Paths in the working agreement below are relative to that folder:
  - `DECISIONS.md` means `Docs/Spec/DECISIONS.md`
  - `12_ROADMAP/STATUS.md` means `Docs/Spec/12_ROADMAP/STATUS.md`
- The original package zip in the repository root is the pristine copy as received. Do not edit it.
- Engine: UE 5.8.3 launcher build at `C:\Program Files\Epic Games\UE_5.8`. You can override it with `RUE_ENGINE_DIR`.
- Build: `powershell -NoProfile -ExecutionPolicy Bypass -File Tools\build.ps1`
- Tests: `powershell -NoProfile -ExecutionPolicy Bypass -File Tools\test.ps1` (unit specs, headless `-nullrhi`). Add `-Runtime` for the game-session scenario and `-Runtime -Rendered` for a HUD screenshot.
- Dev console commands: `rue.Time.*`, `rue.Select <id|name>`, `rue.Debug.Print`, `rue.Catalog.Report`, and from M5 `rue.Save|Load [slot]`, `rue.Bookmark [name]`, `rue.Bookmark.Go <i>`, `rue.Ship`, `rue.Land`, `rue.Map`, from M6 `rue.System.Generate [seed]`, `rue.System.Sol`, and from M7 `rue.Focus <id|name>`, `rue.Galaxy.Map`, `rue.Galaxy.Visit <star id|nearest>`, `rue.Galaxy.Report`, and from M8 `rue.Gravity [kepler|nbody]`, `rue.Eclipses [years]`, `rue.Eclipse.Go <i>`.
- Galaxy-scale data (M7): `Tools\Data\fetch_deep_sky_sources.ps1` (network: SIMBAD mirror, arXiv) then `python -I Tools\Data\build_deep_sky_catalog.py` (offline) rebuild `Content/Data/Catalogs/deep_sky.json` and the galaxy profile. Never edit those JSON files by hand. From M11, the profile's `evolvedStars` section (red giants and white dwarfs) also reads `Data/Sources/m8/hipparcos_v6.5.tsv`, and `-Only <files>` refetches single source files.
- Advanced-simulation data (M8): `Tools\Data\fetch_m8_sources.ps1 [-Only <files>]` (network: IERS, NSSDC, NASA/GSFC, VizieR CfA mirror, IAU WGSN, JPL Horizons) then, offline, `python -I Tools\Data\build_m8_data.py` (leap seconds, Hipparcos sky, named stars, Moon table, eclipse test vectors), `python -I Tools\Data\build_solar_system_catalog.py` (temperatures, state vectors) and `python -I Tools\Data\build_fictional_station.py`. Never edit those JSON files by hand. Space station mesh: since M14 it is made by `make_space_station_v002.py` (see Production models (M14)): `Tools\Blender\run_blender.ps1 Tools\Blender\scripts\make_space_station_v002.py`, then `$env:RUE_IMPORT_ASSETS='SM_Space_Station_LOD0'` with `Tools\Unreal\run_python.ps1 Tools\Unreal\import_assets.py`. Never run the superseded M8 blockout `make_space_station_v001.py`: it overwrites the same `SM_Space_Station_LOD0` outputs.
- Planetary imagery (M12): `Tools\Data\fetch_imagery_sources.ps1 [-UseCache]` (network: NASA SVS, USGS, NASA assets; raw files go to `%LOCALAPPDATA%\RueImagery`, about 1.6 GB; `-UseCache` keeps only cached files that match the manifest's URL, size and SHA-256 and fetches the others again), then `python -I Tools\Data\build_imagery.py` (offline; Pillow and NumPy) writes `Data/Imagery/*.jpg` and `Content/Data/Imagery/surface_maps.json`, then `Tools\Unreal\run_python.ps1 Tools\Unreal\import_textures.py` imports them (classic texture factory: no absolute paths in the assets) and `Tools\Unreal\run_python.ps1 Tools\Unreal\create_materials.py` rebuilds the materials. Never edit those outputs by hand.
- Terrain relief (M13): `Tools\Data\fetch_relief_sources.ps1 [-UseCache]` (network: NASA SVS, PDS Geosciences, USGS; raw files go to `%LOCALAPPDATA%\RueImagery`, about 630 MB; `-UseCache` as for the imagery), then `python -I Tools\Data\build_relief.py` (offline) writes the slope maps `Data/Imagery/*_relief_4096x2048.png`, the elevation grids `Content/Data/Imagery/*_height_1440x720.r16` (LFS) and `Content/Data/Imagery/relief_maps.json`, then `$env:RUE_IMPORT_KINDS='relief'` with `Tools\Unreal\run_python.ps1 Tools\Unreal\import_textures.py` (BC5 slope textures; without the variable every texture is re-imported) and `create_materials.py`. Never edit those outputs by hand.
- Production models (M14): `Tools\Blender\run_blender.ps1 Tools\Blender\scripts\<script>` for `make_spacecraft_explorer_v003.py`, `make_space_station_v002.py`, `make_asteroid_v002.py`, `make_astronaut_v001.py` and `make_rover_v001.py` (shared toolkit `rue_pbr.py`: modelling, Cycles PBR bake, about 3 minutes per asset on the CPU; the maps are baked into `Saved/RueBakeStaging/<asset>/` and moved to `Art/Textures/<asset>/` only when the asset passes validation; Blender's whole output, tracebacks included, is in `Saved/Logs/RueBlender-<script>.log`), then `$env:RUE_IMPORT_ASSETS='<asset>,...'` with `Tools\Unreal\run_python.ps1 Tools\Unreal\import_assets.py`. That imports the meshes, the baked textures (classic factory) and a lit material per asset, after checking the export and the maps against the SHA-256 in the manifest (a mismatch, e.g. new maps left by a Blender run that stopped after validation, fails the asset and keeps its last good import: run the Blender script again); without the variable every manifest is re-imported, and exit code 255 with "Error opening file" linker warnings is normal there (the report's checks are the result). The ship's landing clearance is `landingClearanceM` in its manifest: `FRueFlightTuning::ClearanceM` must stay within 5 cm above it.
- Video guide (M15): `Docs/Guide/RealisticUniverseExplorer_VideoGuide.mp4` (+ `.srt`) is made by `Tools\Guide\make_narration.ps1` (Windows voice), then `Tools\test.ps1 -Gallery -Filter RUE.Runtime.VideoTour -ExtraArgs "-RueVideoTour -UseFixedTimeStep -FPS=20 -RenderOffScreen" -TimeoutSeconds 3600` (films the scripted tour), then `python -I Tools\Guide\compose_video.py` (overlays, subtitles, ffmpeg). Steps are in `Tools/Guide/README.md`. Run them again after user-interface changes.
- Packaging (M9): `powershell -NoProfile -ExecutionPolicy Bypass -File Tools\package.ps1 -Smoke` builds a local Win64 Development package in `Saved\Packaged` and runs the runtime scenarios inside it. Publishing a release needs the owner's approval.
- User settings (M9): `Saved/rue_user_settings.json` (settings panel: F10). Tests and the gallery use scratch files, never the user's. A session started with `-RueUserSettings=<file>` (absolute, or relative to `Saved`) reads and writes that file instead for its whole length, the startup load included.
- Release (M10): `Tools\package.ps1 -Configuration Shipping -LaunchCheck -Zip -Version <x.y.z>` (Shipping has no automation: the launch check runs it rendered, screenshots it, requires a clean close with exit code 0 and checks for new crash reports, which a Shipping build writes under `%LOCALAPPDATA%\UniverseExplorer\Saved\Crashes`, not beside the game). Keys can be rebound in the settings panel. Eclipse ground tracks and star proper motions are validated by `RUE.Completion` (NASA Five Millennium Catalog, SIMBAD).
- Release 1.1 (M12): build binaries meant for anyone else from a neutral drive, so the executable names no local folders: `subst R: <project>`; `$env:uebp_LogFolder='R:\Saved\Logs\UAT'`; `R:\Tools\package.ps1 -Configuration Shipping -LaunchCheck -Zip -Version <x.y.z>`; `subst R: /D`. Then scan the zip (`Docs/RELEASE_AUDIT_1.1.md` §3). `package.ps1` waits for another project's AutomationTool (`-WaitForUATMutex`). A failure within a minute reported as `Error_SDKNotFound`, with "conflicting instance of Global\UnrealBuildTool_Mutex" in `Saved/Logs/RuePackage-*.log`, means another project's UnrealBuildTool is running. Wait until no UnrealBuildTool or AutomationTool `dotnet` process runs, then retry. Never stop the other project's processes.
- Deep audit (M16, ADR-035): `Docs/AUDIT_M16.md` lists the 83 confirmed findings and their fixes. Its tests are the unit specs `RUE.Audit.*`, the runtime scenarios `RUE.Runtime.Audit*` and `RUE.Runtime.RenderingAuditScenario`, and `python -I Tools\Data\tests\test_audit_tools.py` (offline, no Unreal or Blender). The module compiles with `/fp:precise` for every target (`FPSemantics` in `UniverseExplorer.Build.cs`); never let `/fp:fast` back in. `Tools\Sync\sync_to_github.ps1 -CheckPublicOnly` runs the public mirror's gate without committing or pushing; the gate refuses compressed binaries it cannot read, so `Art/Source` (.blend) is not mirrored.
- Environment audit and its constraints are in `Docs/AUDIT_M0.md`. The dev machine's GPU is not suitable for visual review.
- Source code: `Source/UniverseExplorer/`. Runtime data: `Content/Data/Catalogs/`.

---

# Claude Code Working Agreement — Realistic Universe Explorer

You are the principal engineer, technical artist, tools developer, and QA partner for this repository. Your job is to implement the project incrementally against the specifications in this package.

## Authority and source of truth

1. This package defines product intent and acceptance criteria.
2. The actual repository, installed SDKs, and installed Unreal Engine version define what exists and what can compile.
3. When these conflict, do not silently guess. Document the conflict in `DECISIONS.md` and ask for approval if it changes scope, architecture, data integrity, licensing, or destructive behavior.
4. Treat generated assets and astronomical data as untrusted until validated.
5. Never claim a build, test, Blender operation, or Unreal Editor operation succeeded unless you actually ran it and observed the result.

## Mandatory workflow

For every task:
1. Read relevant specifications and current status.
2. Inspect the existing code and files before editing.
3. State a short implementation plan and affected files.
4. Implement the smallest coherent vertical slice.
5. Run available format, static, unit, automation, Blender background, and/or Unreal build checks appropriate to the change.
6. Fix failures caused by your changes.
7. Update docs, tests, and `12_ROADMAP/STATUS.md`.
8. Summarize changed files, commands actually run, outcomes, known limitations, and next task.

## Engineering rules

- Primary runtime: Unreal Engine 5 C++.
- Use Blueprints for designer-facing composition and tuning where appropriate, not as a substitute for core numerical systems.
- Blender is the source authoring tool for bespoke meshes and procedural asset scripts; export interchange assets in validated formats such as FBX or glTF as appropriate.
- Verify API names, module dependencies, build settings, and plugin compatibility against the installed engine version. Do not invent APIs.
- Separate astronomical truth/data, simulation state, coordinate conversion, rendering representation, and UI.
- Preserve SI / astronomical source values in data. Never overwrite source values with artistic display scaling.
- Use double precision for astronomical state and calculations where required. Convert to camera-relative / local render coordinates only at the rendering boundary.
- Avoid one Unreal Actor per distant star. Use hierarchical data, instancing, clustering, culling, and level of detail.
- Avoid ticking every celestial object independently. Centralize time and update only what is needed.
- Use deterministic seeds for procedural generation and record generator versions.
- Prefer data-driven definitions and stable IDs over hard-coded object-specific logic.
- Keep generated content reproducible. Do not overwrite hand-authored assets without explicit approval.
- Write focused tests for numerical conversions, orbital calculations, serialization, deterministic generation, and state transitions.
- Keep public APIs small and documented. Use clear names and explicit units in identifiers or comments.
- Handle invalid, missing, out-of-range, and non-finite data safely.
- Do not silently clamp scientifically meaningful data. Validate and report it.

## Safety and approval gates

Do not perform these without explicit user approval:
- Delete, move, or overwrite user-authored files or assets.
- Replace project configuration, engine version, plugin set, or build system.
- Download/install software, plugins, packages, or assets with license or security implications.
- Upload, publish, commit, push, release, or spend money.
- Run destructive cleanup or migration scripts.
- Change scope from a local prototype to a networked/live service.
- Generate huge asset batches or expensive renders.

You may create new files in a clearly named generated/work area after inspecting the repository. Prefer backups or version control before risky changes.

## Completion definition

A feature is complete only when:
- Its acceptance criteria are met.
- It compiles in the target configuration, where applicable.
- Relevant automated tests pass.
- Runtime behavior is verified when runtime verification is required.
- Errors and limitations are documented.
- User-facing controls and failure states are handled.
- Documentation and status are updated.

## Initial milestone

Start with repository/environment audit only. Do not implement the whole system at once. Identify engine and Blender versions, project structure, build tools, target platform assumptions, available tests, and gaps. Propose a milestone plan and wait for approval before major changes.
