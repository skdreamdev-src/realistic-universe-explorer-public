# Release audit — Realistic Universe Explorer 1.2

Date: 2026-12-01 · Engine: UE 5.8.3 · Platform: Win64

This release adds one milestone to 1.1 (`Docs/RELEASE_AUDIT_1.1.md`): M13, terrain relief (ADR-032).

The owner asked for the project to be completed "without any condition by yourself end to end". Every number below comes from a command run for this release.

## 1. What is new

| Item | Result | Evidence |
|---|---|---|
| Terrain relief (M13) | The Moon, Mars and Mercury are shaded with their true slopes from public-domain elevation models:<br>• LRO LOLA for the Moon;<br>• MGS MOLA for Mars;<br>• the USGS MESSENGER DEM for Mercury.<br>The ship lands on the terrain: on the Olympus Mons summit 19.7 km above the Martian datum, or 2.3 km below the Moon's mean sphere in Tycho. The near-surface patch follows the elevation grid | `RUE.Relief`, `RUE.Runtime.ReliefScenario`; STATUS "M13 evidence" |

## 2. Builds and tests

| Check | Command | Result |
|---|---|---|
| Editor and Game targets | `Tools\build.ps1`; `Tools\build.ps1 -Target UniverseExplorer` | Succeeded |
| Unit tests | `Tools\test.ps1` | **175 / 175 passed** |
| Runtime scenarios | `Tools\test.ps1 -Runtime` | **11 / 11 passed** |
| Visual review | `Tools\test.ps1 -Gallery` (62 framings) | Passed; `Docs/Evidence/M13/`. Frame rates were not measured: other projects' rendered sessions shared the GPU |
| Packaged Development | `Tools\package.ps1 -Smoke` | BUILD SUCCESSFUL (1,035 MB). **11 / 11 runtime scenarios passed inside the packaged game**. They include the relief scenario, which proves the elevation grids are staged and the slope textures cooked |
| Packaged Shipping | `Tools\package.ps1 -Configuration Shipping -LaunchCheck -Zip -Version 1.2.0`, run from a neutral drive (`Docs/RELEASE_AUDIT_1.1.md` §3) | BUILD SUCCESSFUL. Launch check passed: rendered 40 s at 1280×720, closed cleanly, no crash report; screenshot `Docs/Evidence/M13/shipping_launch_1.2.0.png`. `UniverseExplorer-1.2.0-Win64-Shipping.zip`: 333 MB (349,424,779 bytes), 72 entries, no debug symbols, no Saved folder, `THIRD_PARTY_NOTICES.md` included.<br>SHA-256 `94ca9cf2ceef7049b017e9c2427460b632fd83a63f00f7f560701405b74d600a` |

The first Shipping attempt failed within a minute: another project's UnrealBuildTool held the engine-wide build mutex ("conflicting instance", reported by AutomationTool as `Error_SDKNotFound`). The retry waited until no other build was running, and succeeded. The other project's processes were not touched.

## 3. Binary hygiene: no local paths

- **Every file in the zip** was scanned, as ASCII and UTF-16, for local folder names, the user profile path, the project folder suffix and an email domain: **no hits**.
- **The executable** has two of the project's source-file paths, both neutral (`R:\Source\UniverseExplorer\...`). The other embedded paths belong to the build machines of Epic and of the engine's third-party libraries.

## 4. Publication

- The annotated tags `m13` and `v1.2.0` are pushed to the **private** repository. The public mirror receives the sources and documents, not the binary; that is the owner's standing choice.
- **GitHub release:** not created. Claude Code's permission check refused `gh release create` three times for earlier versions. To publish, the owner can run:

  `gh release create v1.2.0 Saved/Packaged/UniverseExplorer-1.2.0-Win64-Shipping.zip --repo skdreamdev-src/realistic-universe-explorer --verify-tag`
- **Public binary:** with §3, nothing in this zip names the build machine's folders. Publishing a binary publicly is still the owner's decision.

## 5. Release notes (1.2.0)

- **Terrain relief:** the Moon (LRO LOLA), Mars (MGS MOLA) and Mercury (MESSENGER) show their real slopes, most clearly near the terminator. Craters, basins and the Tharsis volcanoes stand out.
- **Landing on the terrain:** the landing autopilot sets down on the local surface, from the Olympus Mons summit to crater floors below the mean sphere. The HUD shows the altitude above the terrain and the ground's elevation; the inspector names each elevation model and its datum.

## 6. Known limitations

As listed in `Docs/Spec/12_ROADMAP/STATUS.md` ("Known limitations (after M13)"). In short:
- Mountains cast no shadows.
- The elevation grids have 0.25° cells (7.6 km on the Moon), so the ground is smooth close up.
- No relief for Earth (its map already has shaded relief), Venus or the moons of the outer planets.
- No surface maps for Venus, Saturn, Uranus, Neptune or the moons.
- No binary stars.
- N-body mode has no asteroid, Pluto or J2 perturbers.
- Windows only.
- Performance has been measured only on the audited Intel UHD 630.
