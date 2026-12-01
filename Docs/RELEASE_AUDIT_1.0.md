# Release audit — Realistic Universe Explorer 1.0

Date: 2026-12-01 · Engine: UE 5.8.3 · Platform: Win64 · Procedure: `Docs/Spec/09_CLAUDE_CODE/PROMPT_05_RELEASE_AUDIT.md`

The release candidate audit is `Docs/RELEASE_AUDIT_M9.md`. This document records what changed after it (M10, ADR-029) and the release itself. The owner approved the release on 2026-12-01. Every number below comes from a command run for this release.

## 1. What changed since the release candidate (M10)

The engineering items of the M9 remediation plan that needed no approval:

| Item | Result | Evidence |
|---|---|---|
| In-app key rebinding and reset (UX) | Settings panel lists the 22 single-key actions. "Change" captures the next key (Escape cancels) and applies it at once. The panel gives the reason it refuses movement keys, mouse and gamepad keys and keys already in use. "Reset keys" and "Reset all settings" restore the defaults. | `RUE.Polish` (validation), `RUE.Runtime.PolishScenario` (live rebinding, Slate key capture: "Capture through Slate key events: yes") |
| Proper motion for the real sky (content) | The 8,785 Hipparcos stars and the 338 named stars move with simulation time (linear space motion from J1991.25). Labels and fly-to follow the sprites. | `RUE.Completion.ProperMotion`: five stars within 0.04 arcsec of SIMBAD's J2000 positions, mu Cas (astrometric binary) 1.0 arcsec; `RUE.Runtime.CompletionScenario`: Arcturus moves 227.9 arcsec in 100 years |
| Eclipse paths and local circumstances (simulation) | For each solar eclipse:<br>• where greatest eclipse is seen;<br>• gamma, magnitude and the Sun's altitude;<br>• for central eclipses, duration, path width and the central line drawn on the globe.<br>Shown in the Events tab. | `RUE.Completion.EclipseGround`: all 22 solar eclipses of 2021–2030 against NASA's Five Millennium Catalog. Gamma within 0.0007, magnitude 0.0016, point 0.57 deg, Sun altitude 0.5 deg; width and duration within 3% / 6.3 s except the hybrid of 2023 (sensitivity explained in ADR-029). `RUE.Runtime.CompletionScenario`: the central line is drawn after "Go" (224 segments) and is gone a day later |

Still open (unchanged):
- Asteroid and Pluto perturbers and Earth's J2 for the N-body Moon (the Horizons table covers 1950–2050).
- Giants and binaries in the procedural galaxy.
- Terrain relief (Stretch).
- Mapped planetary imagery (needs the owner's approval).

## 2. Builds

| Configuration | Command | Result |
|---|---|---|
| Editor, Development | `Tools\build.ps1` | Succeeded |
| Win64 package, Development | `Tools\package.ps1 -Smoke` | BUILD SUCCESSFUL; 982 MB staged |
| Win64 package, Shipping | `Tools\package.ps1 -Configuration Shipping -LaunchCheck -Zip -Version 1.0.0` | BUILD SUCCESSFUL; 642 MB staged. `UniverseExplorer-1.0.0-Win64-Shipping.zip`: 282 MB, 72 entries, SHA-256 `91c05ec5959b3c534a3a4d2928068333c25f9ff15b0e759faa733fdf80b4ec62`. The zip holds no debug symbols and no Saved folder, and includes `THIRD_PARTY_NOTICES.md` |

## 3. Tests

| Suite | Command | Result |
|---|---|---|
| Unit (headless) | `Tools\test.ps1` | **159 / 159 passed** (new: `RUE.Completion`, 6 specs; `RUE.Polish` rebinding) |
| Runtime scenarios | `Tools\test.ps1 -Runtime` | **8 / 8 passed** (new: `RUE.Runtime.CompletionScenario`); no project warnings or errors in the log |
| Packaged Development build | `Tools\package.ps1 -Smoke` | **8 / 8 runtime scenarios passed inside the packaged game** (headless), exit code 0; no project warnings or errors. The one error line is the missing HTML report template, which is not staged in packaged builds; the JSON report was written |
| Packaged Shipping build | launch check (rendered, 40 s, screenshot, crash reports) | **Passed**:<br>• the game binary ran 40 s rendered at 1280×720 (≈580 MB working set);<br>• it closed cleanly (exit code 0) with no crash report;<br>• screenshot `Docs/Evidence/M10/shipping_launch_1.0.0.png` shows the solar system, the UI and the clock advancing.<br>Defects in the check itself, found and fixed first:<br>• it watched the root bootstrap stub instead of the game;<br>• the desktop copy fails in a non-interactive session (now `PrintWindow`);<br>• `Compress-Archive` wrote backslash zip entries (now `tar`);<br>• the PDB, which records local source paths, was in the zip (now excluded) |
| Visual review | `Tools\test.ps1 -Gallery` (52 framings) | Passed; evidence in `Docs/Evidence/M10/`: the settings panel with the keyboard section, and the 2024-04-08 central line with the Moon's shadow on it. FPS from this run are not comparable: another project's game session shared the machine. The M9 benchmark stands |

## 4. Data provenance (M10 additions)

- `Data/Sources/m8/hipparcos_v6.5.tsv` refetched with `pmRA` and `pmDE` (VizieR I/239, CfA mirror); SHA-256 in the manifest.
- `Data/Sources/m8/simbad_high_pm_j2000.tsv`: SIMBAD TAP, six stars. Test vectors only.
- `Data/Sources/m8/nasa_solar_eclipse_catalog_2001_2100.html`: NASA/GSFC Five Millennium Catalog (Espenak & Meeus). Test vectors only.
- Rebuilt offline by `Tools/Data/build_m8_data.py` 1.2.0. The Moon table and leap seconds changed only in their generator version.
- `THIRD_PARTY_NOTICES.md` updated (Hipparcos proper motions, SIMBAD test positions, NASA catalogue).

## 5. Release notes (1.0)

Everything in the 1.0 candidate notes (`Docs/RELEASE_AUDIT_M9.md` §10), plus:
- **Rebind keys** in the settings panel (F10), with reset buttons; hints and tooltips show your keys.
- **Stars move:** the real night sky follows proper motion over the ±500-year time range.
- **Eclipse paths:** the Events tab says where each solar eclipse is greatest, how long totality or annularity lasts there and how wide the path is. "Go" draws the central line on Earth.

## 6. Known limitations

As listed in `Docs/Spec/12_ROADMAP/STATUS.md` ("Known limitations (after M10)"). In short:
- illustrative visuals with no mapped imagery or terrain relief;
- assisted flight with no mass model;
- Windows only;
- performance measured only on the audited Intel UHD 630 over RDP; no agreed target PC.

## 7. Publication

- The annotated tags `m10` and `v1.0.0` are pushed to the **private** repository.
- The GitHub release `v1.0.0`, with the Shipping zip as its asset, is **not yet created**: Claude Code's permission check blocked the upload, and it waits for the owner (2026-12-01). The zip is built and verified locally: `Saved/Packaged/UniverseExplorer-1.0.0-Win64-Shipping.zip`, with the SHA-256 in §2.
- 2026-12-01, later: the owner wrote "complete this project end to end by yourself". The upload was retried once with the same script and denied again by the permission check. It was not retried after that. To publish, the owner can run `gh release create v1.0.0 Saved/Packaged/UniverseExplorer-1.0.0-Win64-Shipping.zip --repo skdreamdev-src/realistic-universe-explorer --verify-tag` or allow the action.
- The public mirror stays sources-only (the owner's standing choice): it receives the M10 sources and documents, not the binary.
- **Before any public binary release:** the Shipping executable contains three source-file paths of the build machine. They come from Unreal's widget-construction debug information (`SNew` records `__FILE__`) and name local folders. Build the public release from a neutral directory (for example `C:\Build\RUE`) or add a path-trimming compiler option, then repeat the zip scan in §2. The content paks, the bootstrap executable and the manifests contain no such paths.
