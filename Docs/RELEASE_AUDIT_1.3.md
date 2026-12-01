# Release audit — Realistic Universe Explorer 1.3

Date: 2026-12-01 · Engine: UE 5.8.3 · Platform: Win64

This release adds one milestone to 1.2 (`Docs/RELEASE_AUDIT_1.2.md`): M14, production models (ADR-033).

The owner's request was: "the model is not realistic, all model and characters must be perfect and realistic". Every number below comes from a command run for this release.

## 1. What is new

| Item | Result | Evidence |
|---|---|---|
| Production models (M14) | **Rebuilt** with real detail and baked physically based textures (colour, roughness/metal, normal detail, crevice shading, lights):<br>• the ship (v003, the boards' 28.5 × 18.2 × 6.7 m)<br>• the Tessera station (v002)<br>• the asteroid (v002)<br>**New:** the boards' astronaut (generic EVA suit, no insignia) and pressurised rover. They stand beside the ship whenever it has landed.<br>**Ship behaviour:** a landed ship now stays parked on the terrain when the camera leaves it. | `RUE.Assets.GeneratedMeshes`, `RUE.Runtime.ReliefScenario`; STATUS "M14 evidence"; `Art/Previews/` |
| Fixes | • The free camera keeps a level horizon near a surface.<br>• The inspector no longer flickers when its rows refresh. | ADR-033 |

## 2. Builds and tests

| Check | Command | Result |
|---|---|---|
| Editor and Game targets | `Tools\build.ps1`; `Tools\build.ps1 -Target UniverseExplorer` | Succeeded |
| Unit tests | `Tools\test.ps1` | **175 / 175 passed** |
| Runtime scenarios | `Tools\test.ps1 -Runtime` | **11 / 11 passed**, after the final code change |
| Visual review | `Tools\test.ps1 -Gallery` (68 framings) | Passed; `Docs/Evidence/M14/` |
| Packaged Development | `Tools\package.ps1 -Smoke` | BUILD SUCCESSFUL (1,062 MB). **11 / 11 runtime scenarios passed inside the packaged game** |
| Packaged Shipping | `Tools\package.ps1 -Configuration Shipping -LaunchCheck -Zip -Version 1.3.0`, run from a neutral drive (`Docs/RELEASE_AUDIT_1.1.md` §3) | BUILD SUCCESSFUL. Launch check passed: rendered 40 s at 1280×720, no crash report; screenshot `Docs/Evidence/M14/shipping_launch_1.3.0.png`. `UniverseExplorer-1.3.0-Win64-Shipping.zip`: 360 MB (377,425,864 bytes), 72 entries, no debug symbols, no Saved folder, `THIRD_PARTY_NOTICES.md` included.<br>SHA-256 `6765f1e78f6ee561409347cb4f12ba7954bb7cb50b1c5b3e30cf451ea896081f` |

The first 1.3.0 Shipping build's launch screenshot caught a bug: the inspector's rows were drawn on top of each other. It was a one-frame glitch at each of the inspector's four-per-second refreshes, present since M2. It was fixed, then runtime, Development smoke and Shipping were run again; the numbers above are from that second build.

## 3. Binary hygiene: no local paths

- **Every file in the zip** was scanned, as ASCII and UTF-16, for local folder names, the user profile path, the project folder suffix and an email domain: **no hits**.
- **The executable:** the project's only source-file paths in it are neutral (`R:\Source\UniverseExplorer\...`).
- **Previews:** Blender wrote render metadata (the .blend path) into the preview PNGs. It was stripped from the committed previews, and the renderer no longer writes it.

## 4. Publication

- The annotated tags `m14` and `v1.3.0` are pushed to the **private** repository. The public mirror receives the sources and documents, not the binary.
- **GitHub release:** not created; the upload stays with the owner, as for 1.0–1.2:

  `gh release create v1.3.0 Saved/Packaged/UniverseExplorer-1.3.0-Win64-Shipping.zip --repo skdreamdev-src/realistic-universe-explorer --verify-tag`
- **Public binary:** nothing in this zip names the build machine's folders. Publishing a binary publicly is still the owner's decision.

## 5. Release notes (1.3.0)

- **New ship, station and asteroid models:**
  - The ship has a plated, faceted hull with panel seams, a framed canopy, lit windows, swept wings with radiators, twin engines with a blue glow, a radiator fin and detailed landing gear.
  - The station has a lattice truss, solar wings of individual cells, a gold-insulated hub and a lit habitat ring.
  - The asteroid is cratered.
- **An astronaut and a rover** stand beside your ship whenever it has landed. Step out with the free camera (Tab) and look around at eye level: a landed ship now stays parked on the surface.
- **Fixes:** the free camera keeps a level horizon near a surface, and the inspector no longer flickers.

## 6. Known limitations

As listed in `Docs/Spec/12_ROADMAP/STATUS.md` ("Known limitations (after M14)"). In short:
- The models are procedural, hand-tuned and baked: good game assets, but not sculpted, photoscanned or animated. The astronaut and the rover are static props.
- Mountains cast no shadows.
- No binary stars.
- Windows only.
- Performance has been measured only on the audited Intel UHD 630.
