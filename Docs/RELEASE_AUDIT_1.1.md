# Release audit — Realistic Universe Explorer 1.1

Date: 2026-12-01 · Engine: UE 5.8.3 · Platform: Win64

This release adds two milestones to 1.0 (`Docs/RELEASE_AUDIT_1.0.md`):
- M11, stellar populations (ADR-030);
- M12, mapped planetary imagery (ADR-031).

The owner asked for the project to be completed "100% end to end without me". Every number below comes from a command run for this release.

## 1. What is new

| Item | Result | Evidence |
|---|---|---|
| Red giants and white dwarfs (M11) | The procedural Milky Way gains its evolved stars:<br>• red giants from the local luminosity function measured from Hipparcos;<br>• white dwarfs from the Gaia local density, the Kalirai initial–final mass relation and the Montreal cooling sequence.<br>Visiting one generates the planets that survived its evolution | `RUE.Populations`, `RUE.Runtime.PopulationScenario`; STATUS "M11 evidence" |
| Planetary imagery (M12) | Public-domain NASA/USGS maps for Mercury, Earth, the Moon, Mars and Jupiter, aligned to each body's IAU rotation model:<br>• the 2024-04-08 eclipse path lies over Mexico, the US and New England;<br>• the Moon shows its near side to Earth | `RUE.Imagery`, `RUE.Runtime.ImageryScenario`; STATUS "M12 evidence" |

## 2. Builds and tests

| Check | Command | Result |
|---|---|---|
| Editor and Game targets | `Tools\build.ps1`; `Tools\build.ps1 -Target UniverseExplorer` | Succeeded |
| Unit tests | `Tools\test.ps1` | **169 / 169 passed** |
| Runtime scenarios | `Tools\test.ps1 -Runtime` | **10 / 10 passed**; no project warnings or errors |
| Visual review | `Tools\test.ps1 -Gallery` (57 framings) | Passed; `Docs/Evidence/M11/`, `Docs/Evidence/M12/` |
| Packaged Development | `Tools\package.ps1 -Smoke` | BUILD SUCCESSFUL (998 MB). **10 / 10 runtime scenarios passed inside the packaged game**, including the imagery scenario, which proves the textures are cooked and the map file is staged |
| Packaged Shipping | `Tools\package.ps1 -Configuration Shipping -LaunchCheck -Zip -Version 1.1.0`, run from a neutral drive (§3) | BUILD SUCCESSFUL. Launch check passed: rendered 40 s at 1280×720, closed cleanly, no crash report; screenshot `Docs/Evidence/M12/shipping_launch_1.1.0.png`. `UniverseExplorer-1.1.0-Win64-Shipping.zip`: 296 MB (310,717,618 bytes), 72 entries, no debug symbols, no Saved folder, `THIRD_PARTY_NOTICES.md` included.<br>SHA-256 `0a89fc6373fce180414a0c83eab5061f6d349ffafc0488f2bf1772351dcb07e2` |

## 3. Binary hygiene: no local paths

The 1.0 executable contained three source-file paths of the build machine. Unreal's widget debug information records `__FILE__`, and those paths named local folders (`Docs/RELEASE_AUDIT_1.0.md` §7). The 1.1 build was compiled from a neutral drive letter mapped onto the project folder.

Procedure:
1. `subst R: <project folder>`.
2. `$env:uebp_LogFolder = 'R:\Saved\Logs\UAT'`. AutomationTool otherwise logs under a folder containing a space; from the mapped drive, that `-log` argument reached UnrealBuildTool unquoted and broke the build.
3. Run `R:\Tools\package.ps1 ...`.
4. `subst R: /D`.

Verification:
- **Every file in the zip** was scanned, as ASCII and UTF-16, for local folder names, the user profile path and the project folder suffix: **no hits**.
- **The executable** has two source-file paths, both neutral (`R:\Source\UniverseExplorer\...`).

`Tools\package.ps1` now passes `-WaitForUATMutex`. Another project's packaging run on this machine had made the first attempt fail with "a conflicting instance of AutomationTool is already running".

## 4. Publication

- The annotated tags `m11`, `m12` and `v1.1.0` are pushed to the **private** repository. The public mirror receives the sources and documents, not the binary; that is the owner's standing choice.
- **GitHub release:** not created. Claude Code's permission check refused the `gh release create` upload three times, the last time after the owner's "complete this project end to end by yourself" (2026-12-01). To publish, the owner can run:

  `gh release create v1.1.0 Saved/Packaged/UniverseExplorer-1.1.0-Win64-Shipping.zip --repo skdreamdev-src/realistic-universe-explorer --verify-tag`
- **Public binary:** with §3, nothing in this zip names the build machine's folders. Publishing a binary publicly is still the owner's decision.

## 5. Release notes (1.1.0)

- **Real planetary imagery:** Mercury (MESSENGER), Earth (Blue Marble), the Moon (LRO LROC), Mars (Viking) and Jupiter (Cassini), from public-domain NASA and USGS maps. The other bodies keep the illustrative look, and the inspector says which is which.
- **Red giants and white dwarfs** in the procedural Milky Way, with systems laid out from their progenitors: inner planets engulfed, a white dwarf's survivors moved outwards. The inspector shows the stage, initial mass and cooling age.

## 6. Known limitations

As listed in `Docs/Spec/12_ROADMAP/STATUS.md` ("Known limitations (after M12)"). In short:
- No surface maps for Venus, Saturn, Uranus, Neptune or the moons.
- No terrain relief.
- No binary stars.
- N-body mode has no asteroid, Pluto or J2 perturbers.
- Assisted flight has no mass model.
- Windows only.
- Performance has been measured only on the audited Intel UHD 630.
