# Project Status

Status: RELEASE 1.3.2 built and verified (M16 deep audit, 83 confirmed findings; `Docs/RELEASE_AUDIT_1.3.2.md`); GitHub release uploads are pending the owner  
Current milestone: M16 — Deep audit and fixes (post-release)  
Last updated: 2026-12-04

## Milestone status

- [x] M0 Audit and project setup. Evidence: `Docs/AUDIT_M0.md` §6; commit `8f086f7`.
- [x] M1 Core foundation. Evidence: see "M1 evidence"; commit `9a49c1e`.
- [x] M2 Solar-system slice. Evidence: see "M2 evidence"; commit `a6bad6f`.
- [x] M3 Visual production pipeline. Evidence: see "M3 evidence"; tag `m3`.
- [x] M4 Planet presentation. Evidence: see "M4 evidence"; tag `m4`.
- [x] M5 Exploration gameplay. Evidence: see "M5 evidence"; tag `m5`.
- [x] M6 Procedural star systems. Evidence: see "M6 evidence"; tag `m6`.
- [x] M7 Galaxy-scale representation. Evidence: see "M7 evidence"; tag `m7`.
- [x] M8 Advanced simulation. Evidence: see "M8 evidence"; tag `m8`.
- [x] M9 Polish and release. Evidence: see "M9 evidence"; tag `m9`. The owner approved the release on 2026-12-01 ("complete this project end to end", in reply to the release question).
- [x] M10 Completion (post-release-candidate remediation, ADR-029): in-app key rebinding, star proper motion, eclipse ground tracks; Shipping package. Evidence: see "M10 evidence"; tag `m10`.
- [x] M12 Mapped planetary imagery (after the release, ADR-031): public-domain NASA/USGS global maps of Mercury, Earth, the Moon, Mars and Jupiter. Evidence: see "M12 evidence"; tag `m12`. Not in the 1.0.0 zip.
- [x] M14 Production models (after the release, ADR-033): the ship (v003), the station (v002) and the asteroid (v002) rebuilt with real detail and baked PBR textures, and the boards' astronaut and rover modelled and shown beside the landed ship. Evidence: see "M14 evidence"; tag `m14`. Not in the 1.2.0 zip.
- [x] M16 Deep audit (ADR-035): a multi-agent audit confirmed 83 findings (2 high, 29 medium, 52 low); 82 are fixed and 1 is partly fixed (search aliases need the owner's decision). They are listed with their fixes in `Docs/AUDIT_M16.md`. Highlights:
  - the packaged game's clock lost precision (`/fp:fast`);
  - "New system" froze the game for 6-9 s;
  - head-on landings crashed at higher speed settings, or ended nose-down;
  - saved views near a surface returned to the wrong spot;
  - planets fell into the Sun after 10,000 years;
  - the overlay broke at large text sizes;
  - the backup sync deleted the session snapshot, and the public mirror's gate could not read compressed Blender files.
  Evidence: see "M16 evidence"; tag `m16`. In the 1.3.2 zip, with the re-filmed video guide.
- [x] M15 Video guide (after the release, ADR-034): a narrated, subtitled four-minute guide filmed from the real program (`Docs/Guide/RealisticUniverseExplorer_VideoGuide.mp4`). Making it found and fixed: the clock stepping between the camera and the views (a landed ship sat 1.5 km off the drawn terrain), head-on flights overshooting into the ground, the free camera left behind by the moving Moon or sinking below the ground, and V not re-entering a parked ship. Evidence: see "M15 evidence"; tag `m15`. In the 1.3.1 zip, which carries the guide beside the executable.
- [x] M13 Terrain relief (after the release, ADR-032): LOLA, MOLA and MESSENGER elevation models shade the Moon, Mars and Mercury with their true slopes, and the ship lands on the terrain. Evidence: see "M13 evidence"; tag `m13`. Not in the 1.1.0 zip.
- [x] M11 Stellar populations (after the release, ADR-030): red giants and white dwarfs in the procedural galaxy, and systems around them laid out from their progenitors. Evidence: see "M11 evidence"; tag `m11`. Not in the 1.0.0 zip.

## Design boards (2026-11-30)

The owner's three concept boards are traced in `Docs/Spec/05_VISUAL_DESIGN/DESIGN_BOARDS.md` (ADR-023). Every board element is marked Done, Planned (with a milestone), Stretch or Out. The adopted parameters are:
- ship 28.5 × 18.2 × 6.7 m, 120 t, max 0.35 c (M9, done);
- a sourced "Avg Temp" data row (M8, done);
- galaxies and nebulae (M7);
- simulation settings: gravity mode (M8, done), display mode and quality level (M9, done).

## M16 evidence (2026-12-02 to 2026-12-04)

Scope: ADR-035; `Docs/AUDIT_M16.md` lists the findings. The owner asked to "check deeply and deeply to find any bugs and complete all end to end".

| Check | Command | Observed result |
|---|---|---|
| Audit | Multi-agent workflow: 17 finders, a completeness critic with 5 gap finders, merging, 3 skeptics per finding | 125 raw findings, 83 after merging. All 83 confirmed by at least 2 of 3 skeptics (code path, reachability, documented intent): 2 high, 29 medium, 52 low |
| Fixes | Workflow of 33 agents: 9 groups owning disjoint files (no builds), each reviewed by an independent agent and refined, then integration and layout. F51 and F52 were fixed first by hand, because the sync runs after every turn | 82 fixed, 1 partly fixed (F116: alias lists need the owner's decision). 102 files changed before integration |
| Sync gate (F51) | Gate functions tested on scratch files; `Tools\Sync\sync_to_github.ps1 -CheckPublicOnly` | **16 / 16 tests passed**:<br>• all 16 `.blend` files refused as unscannable;<br>• the spec package zip opened and clean;<br>• a leak found inside a deflated zip entry;<br>• gzip refused;<br>• a UTF-16 user path found.<br>The real mirror passed (522 files). The daily syncs of 12-02 and 12-03 passed the stricter gate |
| Session backup (F52) | Same tests; `Saved/Logs/RueSync.log` | The 172 MB session was stored as 6 gzip parts (largest 19.5 MB) and restored byte for byte. Finished parts stay unchanged after an append. The syncs at 05:52 and 21:00 on 12-02 and at 21:00 on 12-03 stored it |
| Build | `Tools\build.ps1`; `Tools\build.ps1 -Target UniverseExplorer` | Succeeded with no warnings. In the Game target, `UniverseExplorer.Shared.rsp` holds `/fp:precise` and no `/fp:fast`, and UBT built the `FPPrecise` shared PCH (F3) |
| Golden fixture (F9) | `$env:RUE_WRITE_FIXTURES='1'; Tools\test.ps1 -Filter "StartsWith:RUE.Procedural"`, then again without the variable | Exactly the predicted 18 lines changed: 16 version strings, the moon's rotation rate (2.5854811036761222e-05 to 2.5852489751930697e-05) and its note. Nothing else in the generated system changed |
| Unit tests | `Tools\test.ps1` | **259 / 259 passed** (83 new `RUE.Audit.*`). Measured:<br>• 192 / 192 head-on approaches touch down gently, the fastest at 2.000 m/s;<br>• 23,040 Poisson draws identical to the full table;<br>• 24 "New system" picks in 0.48 s;<br>• the 4-year EVENTS search takes 3.3 ms in 92 steps (longest 0.05 ms);<br>• the Earth-only Sun takes 0.71 ms against 16.85 ms;<br>• 66 overlay layouts checked |
| Runtime | `Tools\test.ps1 -Runtime` | **17 / 17 passed**: the 12 earlier scenarios, now including the gallery and the video tour, plus 5 new audit scenarios. `Saved/rue_user_settings.json` was byte-identical before and after (SHA-256, timestamp and size) |
| Rendered runtime | `Tools\test.ps1 -Runtime -Rendered` | **17 / 17 passed**, including the paint-time checks:<br>• the inspector's header kept through four refreshes of its rows (F34);<br>• RB picks Earth at the view centre (F119) |
| Gallery | `Tools\test.ps1 -Gallery`, then `-ExtraArgs "-RueGalleryOnly=73_layout+74_layout+75_back"` for the two added stops | Passed: 73 framings, then 3 more. Earth at High ran at 34.5-34.7 FPS (M9 benchmark: 32.4); `Docs/Evidence/M16/gallery_fps_m16.csv`. The layout shots at 75 %, 150 % and 200 % were reviewed: the settings panel above the bars and scrollable to its end, search results above the left panel, EVENTS rows wrapping with Go inside the panel, Visit system visible, the status line ending in "…", and no markers drawn on the ground in Tycho (F30). `Docs/Evidence/M16/` |
| Tools | `python -I Tools\Data\tests\test_audit_tools.py` | **22 / 22 passed** |
| Narration | `Tools\Guide\make_narration.ps1` | 23 segments, 242.0 s of speech (`Docs/Evidence/M16/narration_timing.json`). Corrected lines: the period key, the shortcut lines, the Galaxy button, the galaxy model, the rebindable keys, and star travel in "back home" |
| Filming | `Tools\test.ps1 -Gallery -Filter RUE.Runtime.VideoTour -ExtraArgs "-RueVideoTour -UseFixedTimeStep -FPS=20 -RenderOffScreen" -TimeoutSeconds 3600` | Passed: 2,663 frames requested by 17 filmed segments, **0 missing on disk**. The landing touched down after 40.1 s of game time at 1.50 m/s. Contact sheets were reviewed: real typing in the search box, and the rate climbing from 10 s/s to 1 h/s |
| Video | `python -I Tools\Guide\compose_video.py` | 266.8 s, 5,335 frames, 1280 × 820 H.264 at 20 fps with AAC (22,050 Hz), 13.8 MB; 59 subtitle cues; preview GIF 26.5 s (6.3 MB). Frames taken from the MP4 were reviewed: every highlight sits on its control after the layout change, and the card lists Esc and G. `Docs/Evidence/M16/video_*.png` |
| Packaged Development | `Tools\package.ps1`, then `Tools\package.ps1 -SkipPackage -Smoke` | BUILD SUCCESSFUL (1,066 MB). **38 / 38 passed inside the packaged game**: the 17 runtime scenarios and 21 numeric unit specs, including the clock's large-time precision on game-target code. The package's own settings file was unchanged |
| Packaged Shipping 1.3.2 | `Tools\package.ps1 -Configuration Shipping -LaunchCheck -Zip -Version 1.3.2`, built from a neutral drive letter | BUILD SUCCESSFUL. Launch check passed: "closed cleanly, no crash report", now also watching `%LOCALAPPDATA%\UniverseExplorer\Saved\Crashes` (F53). The first launch's window was found minimised, so its screenshot was 160 × 28. A second launch of the same binary rendered at 1280 × 720 (`Docs/Evidence/M16/shipping_launch_1.3.2.png`), and the check now restores a minimised window before the screenshot. Zip 373 MB, 74 entries, with the new video guide (identical to `Docs/Guide`); SHA-256 `f5c4690e…4d037bfee9a`. Every file was scanned: **no local paths**. `Docs/RELEASE_AUDIT_1.3.2.md` |

## M15 evidence (2026-12-01)

Scope: ADR-034. The owner could not work out how to use the program and asked for a video guide, then said "go end to end". The guide is filmed from the real program by an automation test, narrated by the offline Windows voice and composed with ffmpeg (`Tools/Guide/README.md`). Making it showed what a first-time user would hit, and those problems were fixed in the program.

| Check | Command | Observed result |
|---|---|---|
| Narration | `Tools\Guide\make_narration.ps1` | 23 segments, 227.2 s of speech ("Microsoft Zira Desktop", 22,050 Hz). Timing: `Docs/Evidence/M15/narration_timing.json` |
| Build | `Tools\build.ps1`; `Tools\build.ps1 -Target UniverseExplorer` | Succeeded. `build.ps1` now skips UBT's Live Coding guard (`-NoHotReloadFromIDE`) when only another project's Live Coding session runs: another project's open editor had blocked the build, because all launcher projects share `UnrealEditor.exe` |
| Unit tests | `Tools\test.ps1` | **176 / 176 passed**. New in `RUE.Exploration.Flight`: flying straight at Earth from 5,000 km ends in a gentle touchdown (`BrakeTimeS` 0.25 s) |
| Runtime | `Tools\test.ps1 -Runtime` | **12 / 12 passed** (11 scenarios, plus the video tour, which skips without `-RueVideoTour`). New in `RUE.Runtime.ReliefScenario` at Tycho, with time at 3600×:<br>• the landed ship is placed 0.000 m from its spot on the Moon at the frame's time (the clock now steps before the actors tick)<br>• after stepping out (V), the camera stays 34.93 m from the ship with the same bearing (cos 0.9954) while the Moon moves 143,027 km<br>• holding Q with Shift, the free camera stops 1.700 m above the terrain |
| Filming | `Tools\test.ps1 -Gallery -Filter RUE.Runtime.VideoTour -ExtraArgs "-RueVideoTour -UseFixedTimeStep -FPS=20 -RenderOffScreen" -TimeoutSeconds 3600` | Passed. 2,278 frames in 17 filmed chapters; the landing touches down in the time-lapse; after stepping out, the camera stays 34.93 m from the ship and walks to 28.7 m. Eleven captures in all; review of the frames found:<br>• every still showing the next chapter (a screenshot is taken at the next draw: a drain frame per chapter)<br>• the ship hitting the Moon at 248 km/s (braking)<br>• a black screen after stepping out (the camera left behind, then the clock step, then sinking below the ground)<br>• a capture that hung and one that stopped saving frames in a visible window (now `-RenderOffScreen`) |
| Video | `python -I Tools\Guide\compose_video.py` | `Docs/Guide/RealisticUniverseExplorer_VideoGuide.mp4`: 252.0 s, 5,039 frames, 1280 × 820 H.264 at 20 fps with AAC (22,050 Hz mono), 12.9 MB; 56 subtitle cues in the `.srt` (no local paths). Audio: mean −21.2 dB, peak −2.2 dB. Frames taken from the MP4 were reviewed: highlights, key badges, typing and two-line subtitles (the caption band grew from 80 to 100 px after the second line was clipped). Every key on the quick-reference card matches `FRueUserSettings::DefaultKey`. Frames: `Docs/Evidence/M15/video_*.png` |
| Packaged Development | `Tools\package.ps1 -Smoke` | BUILD SUCCESSFUL (1,062 MB); **12 / 12 runtime scenarios passed inside the packaged game** |
| Packaged Shipping 1.3.1 | `Tools\package.ps1 -Configuration Shipping -LaunchCheck -Zip -Version 1.3.1`, built from a neutral drive letter | BUILD SUCCESSFUL. Launch check passed (rendered 40 s, no crash report; `Docs/Evidence/M15/shipping_launch_1.3.1.png`). Zip 372 MB, 74 entries, with the video guide and its subtitles beside the executable; SHA-256 `a70a8148…a30f61ff`. Every file was scanned: **no local paths**. `Docs/RELEASE_AUDIT_1.3.1.md` |

## M14 evidence (2026-12-01)

Scope: ADR-033. The owner found the models unrealistic. The M3–M9 blockouts (primitives, flat colours) are replaced by production models with baked PBR textures, and the design boards' astronaut and rover are added.

| Check | Command | Observed result |
|---|---|---|
| Blender | `Tools\Blender\run_blender.ps1 Tools\Blender\scripts\<script>` for the five scripts (toolkit `rue_pbr.py`) | All pass the closed-mesh, UV, slot and dimension checks:<br>• ship v003: 13,600 triangles, exactly 28.5 × 18.2 × 6.7 m, pad soles 3.3617 m below the pivot<br>• station v002: 33,796 triangles, 76.9 m span as in the catalog<br>• asteroid v002: 20,480 / 1,280 triangles<br>• astronaut: 14,592 triangles, 1.900 m<br>• rover: 16,464 triangles, 3.75 × 2.64 × 2.87 m<br>Previews: `Art/Previews/SM_*.png` |
| Unreal import | `$env:RUE_IMPORT_ASSETS=...`; `Tools\Unreal\run_python.ps1 Tools\Unreal\import_assets.py` | All passed: meshes, 4 baked maps each (BC5 normals with green flipped, linear ORM), one lit material each, no absolute path in any created package |
| Build | `Tools\build.ps1`; `Tools\build.ps1 -Target UniverseExplorer` | Succeeded |
| Unit tests | `Tools\test.ps1` | **175 / 175 passed**. `RUE.Assets.GeneratedMeshes` now also checks each production asset's material and texture settings, and that the flight clearance (3.37 m) rests the v003 pads on the ground |
| Runtime | `Tools\test.ps1 -Runtime` | **11 / 11 passed**. `RUE.Runtime.ReliefScenario` now checks the crew on the Olympus Mons summit: the astronaut and the rover stand at 19,723.83 m, exactly on the terrain, 11.5 m and 13.6 m from the ship |
| Visual review | `Tools\test.ps1 -Gallery` (68 framings) | Passed. `Docs/Evidence/M14/`:<br>• the ship sunlit over Earth (64) and in orbit (13)<br>• the station (37) and close up (63)<br>• landed on the Moon with the astronaut and the rover (14, 66)<br>• the parked ship, the astronaut and the rover at eye height on the Martian terrain (67), from a free camera with a level horizon<br>Model previews: `Art/Previews/SM_*.png`.<br>The review found and fixed:<br>• engine glows and windows blown out to white (emissive strengths)<br>• a parked ship and its crew floating 4 km above a low site (now settled on the terrain)<br>• a tilted horizon in the free camera (now the local vertical) |
| Performance | gallery runs | A clean run (the other projects' sessions idle) matched or beat M12 on every comparable framing: Moon 35.2 (M12 33.3), Mars 35.4 (32.3), ship over Earth 30.4 (27.3), ship landed on the Moon 30.4 (30.0), station 27.4 (25.2); the new framings ran at 29–32 FPS. That run's CSV was overwritten by the later runs. The stored `Docs/Evidence/M14/gallery_fps.csv` is from the final run (after the parked-ship and free-camera fixes), when other projects' sessions shared the iGPU again (about 20 FPS throughout) |
| Packaged Development | `Tools\package.ps1 -Smoke` | BUILD SUCCESSFUL (1,062 MB); **11 / 11 runtime scenarios passed inside the packaged game** |
| Packaged Shipping 1.3.0 | `Tools\package.ps1 -Configuration Shipping -LaunchCheck -Zip -Version 1.3.0`, built from a neutral drive letter | BUILD SUCCESSFUL. Launch check passed (rendered 40 s, no crash report; `Docs/Evidence/M14/shipping_launch_1.3.0.png`). The first build's launch screenshot caught the inspector's rows drawn on top of each other: a one-frame glitch at each 0.25 s refresh, present since M2. It was fixed, and everything was rebuilt and re-run. Zip 360 MB, SHA-256 `6765f1e7…a896081f`. Every file was scanned: **no local paths**. `Docs/RELEASE_AUDIT_1.3.md` |

## M13 evidence (2026-12-01)

Scope: ADR-032. Terrain relief of the Moon, Mars and Mercury from public-domain elevation models: slope maps shade the globes and the near-surface patch, and elevation grids carry the landing surface.

| Check | Command | Observed result |
|---|---|---|
| Data | `Tools\Data\fetch_relief_sources.ps1` (four files, about 630 MB, cached outside the repository), then `python -I Tools\Data\build_relief.py` | Three 4096 × 2048 slope maps and three 1440 × 720 elevation grids.<br>• Datums and units come from the sources: quoted SVS and USGS statements, the MOLA PDS label, and the GeoTIFF tags. The Mercury DEM's GDAL metadata declares 0.5 m units.<br>• Extremes as published: Moon −8982 / +10686 m (Antoniadi, far-side summit); Mars −8177 / +21171 m (the label's values); Mercury −5382 / +4497 m (Becker et al.).<br>• Tycho, Copernicus, Argyre, Hellas, Rachmaninoff and Rembrandt lie below their rims.<br>• A hillshade of each slope map lines up with the M12 imagery: `Docs/Evidence/M13/relief_hillshade_vs_imagery.png`.<br>Report: `Data/Reports/relief_import_report.md` |
| Textures | `$env:RUE_IMPORT_KINDS='relief'`; `Tools\Unreal\run_python.ps1 Tools\Unreal\import_textures.py` | **3 / 3 relief textures passed** (8 / 8 in the report: the M12 entries were kept, not regenerated). Linear BC5, 4096 × 2048, no absolute source path |
| Build | `Tools\build.ps1`; `Tools\build.ps1 -Target UniverseExplorer` | Succeeded |
| Unit tests | `Tools\test.ps1` | **175 / 175 passed**. New `RUE.Relief` (6 specs):<br>• data file, rejections, stale and truncated grids<br>• exact bilinear sampling of a little-endian grid<br>• known features: Olympus Mons 19724 m, Hellas −6100 m, the far-side summit 10278 m, Antoniadi −8057 m, Rachmaninoff −5216 m; Tycho's floor 3.1 km below its rim<br>• the slope textures rise towards Olympus Mons on all four flanks (2.6–6.2°) and agree in sign with the grids at 1555 of 1557 steep points<br>• the flight model lands on raised, lowered and flat ground |
| Runtime | `Tools\test.ps1 -Runtime` | **11 / 11 passed**. New `RUE.Runtime.ReliefScenario`:<br>• Olympus Mons: landed in 23.7 s, 19727.98 m above the mean sphere (ground 19723.83 m plus the 4.15 m clearance); the patch centre is at 19722 m.<br>• Tycho: landed at −2322.29 m (ground −2326.44 m); the patch centre is at −2331 m.<br>• The Mars inspector names MGS MOLA and the areoid.<br>The first run caught a regression: `RUE.Runtime.GalaxyScenario` read "Stellar system" at Earth because the exploration scenario's Moon landing now ends at −738 m and the scale band treated a negative altitude as "no focus". Fixed with `HasFocusBody()` |
| Visual review | `Tools\test.ps1 -Gallery` (62 framings) | Passed. `Docs/Evidence/M13/`:<br>• the first-quarter Moon (58): craters along the terminator<br>• a low pass with the Sun 7° up (59), and the ship landed 713 m below the Moon's datum (14)<br>• Mars at the terminator with Olympus Mons and the Tharsis volcanoes in relief (60)<br>• Mercury's craters (61) and the Moon close up (12)<br>The run predates the final wording of the inspector's relief range ("−8.6 to 10.4 km" instead of "-8613 m to 10 km") |
| Performance | same run, `Docs/Evidence/M13/gallery_fps.csv` | **Not measured.** Three other projects' rendered editor sessions shared the iGPU during the run, and the rates swung from 3 FPS (Earth, 29 in M12) to 21 FPS (shot 55, 15 in M12) within it. The relief adds one texture sample and one small node per body pixel |
| Packaged Development | `Tools\package.ps1 -Smoke` | BUILD SUCCESSFUL (1,035 MB); **11 / 11 runtime scenarios passed inside the packaged game** (including the relief scenario: grids staged, slope textures cooked) |
| Packaged Shipping 1.2.0 | `Tools\package.ps1 -Configuration Shipping -LaunchCheck -Zip -Version 1.2.0`, built from a neutral drive letter | BUILD SUCCESSFUL on the second attempt (the first met another project's build mutex). Launch check passed (rendered 40 s, no crash report; `Docs/Evidence/M13/shipping_launch_1.2.0.png`). Zip 333 MB, SHA-256 `94ca9cf2…74d600a`. Every file was scanned: **no local paths** (the executable's own source paths are `R:\Source\...`). `Docs/RELEASE_AUDIT_1.2.md` |

## M12 evidence (2026-12-01)

Scope: ADR-031. Public-domain global maps for Mercury, Earth, the Moon, Mars and Jupiter, sampled by body-fixed longitude and latitude in `M_RueBody`.

| Check | Command | Observed result |
|---|---|---|
| Data | `Tools\Data\fetch_imagery_sources.ps1` (seven files, about 1.6 GB, cached outside the repository), then `python -I Tools\Data\build_imagery.py` | Five 4096 × 2048 maps.<br>• Projections read from the GeoTIFF tags (Mars left edge −180.008°, Mercury −180.000°) and from the quoted SVS/Photojournal statements.<br>• Earth's hemispheres match SVS's global map (mean difference 0.67; swapped 39.6).<br>• Feature checks pass: deserts against ocean, maria against highlands, Syrtis Major and Acidalia against Hellas and Arabia, Jupiter's equatorial zone against its belts.<br>Report: `Data/Reports/imagery_import_report.md` |
| Textures | `Tools\Unreal\run_python.ps1 Tools\Unreal\import_textures.py` | **5 / 5 passed** (4096 × 2048, sRGB, no absolute source path in the assets). The first attempt, through Interchange, stored the absolute local path and was caught by the import check; the textures are now imported with the classic factory |
| Build | `Tools\build.ps1` | Succeeded |
| Unit tests | `Tools\test.ps1` | **169 / 169 passed**. New `RUE.Imagery` (4 specs):<br>• the data file and its rejections (including a boolean given as a string, which the JSON reader would have accepted)<br>• `MapUv` at known points<br>• the imported textures sampled at known features through `MapUv` |
| Runtime | `Tools\test.ps1 -Runtime` | **10 / 10 passed**. New `RUE.Runtime.ImageryScenario`: all five maps drawn at Sol; Earth's inspector names the NASA imagery, Venus stays illustrative |
| Visual review | `Tools\test.ps1 -Gallery` (57 framings) | Passed. `Docs/Evidence/M12/`:<br>• the 2024-04-08 central line over Mexico, the US and New England on the Blue Marble map<br>• the Moon's near side from the Earth side at full moon<br>• Mars, Jupiter and Mercury<br>The illustrative cloud shell is no longer drawn over mapped bodies |
| Performance | same run, `Docs/Evidence/M12/gallery_fps.csv` | Within a few per cent of M11 for the same framings: Moon 33.3 vs 34.4, Jupiter 33.1 vs 35.0, Mars 32.3 vs 34.3, Earth close 29.2 vs 26.6. Another project's editor session ran at the same time. The new framings 55 (Moon) and 56 (Mercury) run at about 15 FPS: they look towards the Galactic centre, like M9's shot 46 (16.0), with the same 187,026 sprites |
| Packaged Development | `Tools\package.ps1 -Smoke` | BUILD SUCCESSFUL (998 MB); **10 / 10 runtime scenarios passed inside the packaged game** (including the imagery scenario: textures cooked, map file staged) |
| Packaged Shipping 1.1.0 | `Tools\package.ps1 -Configuration Shipping -LaunchCheck -Zip -Version 1.1.0`, built from a neutral drive letter | BUILD SUCCESSFUL. Launch check passed (rendered 40 s, no crash report; `Docs/Evidence/M12/shipping_launch_1.1.0.png`). Zip 296 MB, SHA-256 `0a89fc63…dcb07e2`. Every file was scanned: **no local paths** (the executable's source paths are `R:\Source\...`). `Docs/RELEASE_AUDIT_1.1.md` |

## M11 evidence (2026-12-01)

Scope: ADR-030. Red giants (the Hipparcos luminosity function) and white dwarfs (Gaia density, Kalirai initial-final masses, Montreal cooling) become populations of the procedural galaxy. Visiting one generates its planets around the main-sequence progenitor.

| Check | Command | Observed result |
|---|---|---|
| Data | `Tools\Data\fetch_deep_sky_sources.ps1 -Only ...` (three new files), then `python -I Tools\Data\build_deep_sky_catalog.py` | Galaxy profile with `evolvedStars`: 884 Hipparcos giants within 100 pc give 2.57e-4 pc^-3 in 11 bins (peak at the red clump). White dwarfs 4.49e-3 pc^-3 (Hollands et al. 2018). Initial-final mass fit 0.520 Msun at Kalirai's measured 1.16 -> 0.53 Msun point. 53 Montreal cooling rows, recomputed T_eff within 0.25%. Report: `Data/Reports/deep_sky_import_report.md` |
| Build | `Tools\build.ps1`; `Tools\build.ps1 -Target UniverseExplorer` | Both succeeded |
| Unit tests | `Tools\test.ps1` | **165 / 165 passed**. New `RUE.Populations` (6 specs):<br>• 5,455 main-sequence stars identical with and without the evolved section<br>• the Montreal sequence reproduced (T_eff 10,000 K at 0.6328 Gyr)<br>• giants and white dwarfs on their relations, with round-tripping `g`/`w` IDs<br>• mean giant mass 1.34 Msun; white dwarfs: mean 0.68 Msun, 88% fainter than 1e-3 Lsun, coolest 4,500 K, oldest 9.9 Gyr<br>• 120 evolved systems: 153 planets engulfed, 164 survived, survivors exactly the progenitor's planets with scaled orbits<br>The seed-42 fixture was regenerated for `rue.starsystem` 1.1.0: only its 16 version strings changed |
| Runtime | `Tools\test.ps1 -Runtime` | **9 / 9 passed**, no project warnings or errors. New `RUE.Runtime.PopulationScenario`: flew to a G III giant 67 pc from the Sun (7.3 Lsun, 3.3 Rsun; 4 planets survive) and to a 1.07 Msun white dwarf 1.9 pc away (from a 6.2 Msun progenitor; no planet survived). The M7 galaxy scenario now visits the nearest *main-sequence* star: the nearest star is now that white dwarf, which is Earth-sized |
| Budget | `RUE.Galaxy` | Around the Sun: 118,115 main-sequence stars (unchanged, budget 120,000), 32,038 red giants, 32 white dwarfs; 99,370 are drawn (the rest are Hipparcos stars). The budget for all populations is 160,000 |
| Visual review | `Tools\test.ps1 -Gallery` (54 framings) | Passed. `Docs/Evidence/M11/53_red_giant_system.png`: a G III giant's system with its surviving planets |
| Performance | same run, `Docs/Evidence/M11/gallery_fps.csv` | 187,026 galaxy sprites drawn at Earth (M9: 167,991). FPS 5–12% below M9 (Earth 31.2 vs 32.9). Another project's headless game session ran throughout: shot 20, whose sprite count is unchanged, lost 5.5% as well. The giants' own cost is at most a few per cent |
| Release | — | The 1.0.0 zip is unchanged (M11 is on `main` after the release). The GitHub release upload was retried after the owner's "complete this project end to end by yourself" and denied again by Claude Code's permission check. It was not retried; the owner must run it or allow it |

## M10 evidence (2026-12-01)

Scope: the M9 remediation items that needed no approval, then the release (ADR-029). Release audit: `Docs/RELEASE_AUDIT_1.0.md`.

| Check | Command | Observed result |
|---|---|---|
| Build | `Tools\build.ps1` | Succeeded |
| Unit tests | `Tools\test.ps1` | **159 / 159 passed**. New `RUE.Completion`:<br>• proper motion: five stars within 0.04 arcsec of SIMBAD J2000, mu Cas 1.0 arcsec (astrometric binary)<br>• GMST and precession against Meeus examples<br>• all 22 solar eclipses of 2021–2030 against NASA: gamma 0.0007, magnitude 0.0016, greatest-eclipse point 0.57 deg, width 3% and duration 6.3 s (hybrid aside, ADR-029)<br>`RUE.Polish`: rebinding rules |
| Runtime | `Tools\test.ps1 -Runtime` | **8 / 8 passed**. `RUE.Runtime.PolishScenario`: live rebinding, including real Slate key events ("Capture through Slate key events: yes"). New `RUE.Runtime.CompletionScenario`: "Go" to the 2027-02-06 annular eclipse draws its central line (224 segments), none a day later; Arcturus moves 227.9 arcsec in 100 years. No project warnings or errors |
| Visual review | `Tools\test.ps1 -Gallery` (52 framings) | Kept in `Docs/Evidence/M10/`:<br>• the settings panel with the keyboard section<br>• the 2024-04-08 total eclipse with its central line, the Moon's shadow on it<br>• the 2027-02-06 annular eclipse |
| Performance | same run, `gallery_fps.csv` | Not comparable: another Unreal project's game session ran on the machine during both M10 gallery runs. Earth at High measured 26.9–28.3 FPS against 32.4 at M9. M10 adds no per-frame work of that size (cached eclipse path lookup, a 4 Hz proper-motion check), so the M9 figures remain the benchmark. Correction (M16 audit, F103): the EVENTS tab did add such work. It searched four years of eclipses, with ground tracks, in one frame every 180 simulated days (50-100 ms or more). Since M16 it searches in cached 16-day chunks within 3 ms per frame (the whole window takes 3.3 ms in total) |
| Packaged Development | `Tools\package.ps1 -Smoke` | BUILD SUCCESSFUL (982 MB); **8 / 8 runtime scenarios passed inside the packaged game**; no project warnings or errors |
| Packaged Shipping | `Tools\package.ps1 -Configuration Shipping -LaunchCheck -Zip -Version 1.0.0` | BUILD SUCCESSFUL (642 MB). Launch check passed: rendered for 40 s, closed cleanly, no crash report; screenshot `Docs/Evidence/M10/shipping_launch_1.0.0.png`. Zip 282 MB, without symbols; SHA-256 in `Docs/RELEASE_AUDIT_1.0.md` |
| Release | Tags `m10`, `v1.0.0` pushed (private repository) | The GitHub release with the zip is pending: the upload was blocked by Claude Code's permission check and needs the owner (`Docs/RELEASE_AUDIT_1.0.md` §7). Public binaries also need the executable's embedded source paths removed first |

## M9 evidence (2026-11-30)

Gate: all P0 requirements pass, no unresolved critical defects, the owner approves the release (IMPLEMENTATION_ROADMAP.md). Design: ADR-028. Full audit: `Docs/RELEASE_AUDIT_M9.md`.

| Check | Command | Observed result |
|---|---|---|
| Builds | `Tools\build.ps1`; `-Target UniverseExplorer`; `-Target UniverseExplorer -Configuration Shipping` | Editor, Game Development and Game Shipping all succeeded |
| Unit tests | `Tools\test.ps1` | **152 / 152 passed**. New `RUE.Polish`:<br>• settings round trip<br>• bad values reported with defaults kept (strict booleans)<br>• key-binding validation<br>• 0.35 c cap and the v002 clearance |
| Runtime | `Tools\test.ps1 -Runtime` | **7 / 7 passed**. New `RUE.Runtime.PolishScenario`: settings applied live (sensitivity, speed, realistic brightness), Low quality draws 10,735 star sprites against 89,120 at High, saved and reloaded |
| Packaged build | `Tools\package.ps1 -Smoke` | Win64 Development package (981 MB): **7 / 7 runtime scenarios passed inside the packaged game**, no project warnings or errors. Two cook defects were found and fixed first: generated assets not cooked; tests not compiled into the dev game target |
| Ship v002 | `Tools\Blender\run_blender.ps1 Tools\Blender\scripts\make_spacecraft_explorer_v002.py`, then `import_assets.py` | Blender PASS at exactly 28.5 × 18.2 × 6.7 m (4,964 triangles); import 8 of 8 passed |
| Visual review | `Tools\test.ps1 -Gallery` (50 framings) | Kept in `Docs/Evidence/M9/`:<br>• the ship with its design panel<br>• the settings panel in high contrast at 125%<br>• Andromeda in enhanced and in realistic brightness<br>• the station over Earth<br>• quality presets at Earth and towards the Galactic centre |
| Performance | same run, `gallery_fps.csv`, 1280×720, UHD 630 | Earth: Low 39.2 / Medium 36.5 / High 32.4 FPS. Galactic centre: 26.6 / 18.0 / 16.2 FPS. A startup window-mode bug that rendered the gallery at 1920×1080 was found by this benchmark and fixed |
| Release audit | PROMPT_05 | `Docs/RELEASE_AUDIT_M9.md`: requirement map, builds, tests, assets, logs, provenance and `THIRD_PARTY_NOTICES.md`, release notes, remediation plan |

## M8 evidence (2026-11-30)

Gate: numerical stability and provenance review (IMPLEMENTATION_ROADMAP.md). Design: ADR-026, ADR-027.

| Check | Command | Observed result |
|---|---|---|
| Source retrieval | `Tools\Data\fetch_m8_sources.ps1` (`-Only` re-fetches named files) | 10 files with URL, time and SHA-256 in `Data/Sources/m8/manifest.json`:<br>• the IERS leap-second table<br>• the NSSDC planetary fact sheet<br>• the NASA/GSFC eclipse tables 2021–2030<br>• Hipparcos V < 6.5 (VizieR I/239, CfA mirror)<br>• the IAU star-name catalogue<br>• four JPL Horizons requests for the daily geocentric Moon 1950–2050 |
| Data build | `python -I Tools\Data\build_m8_data.py` (1.1.0), `build_solar_system_catalog.py` (1.1.0), `build_deep_sky_catalog.py` (1.1.0), `build_fictional_station.py` (1.0.0) | Data files:<br>• leap seconds: 28 entries, expires 2027-06-28<br>• `bright_stars.json`: 8,785 stars<br>• `named_stars.json`: 338 stars<br>• the Moon table: 36,526 rows, estimated interpolation error ≤ 5 km<br>• NASA test vectors: 22 solar and 22 lunar eclipses<br>• solar-system catalog: temperatures for 10 bodies and J2000 state vectors (with barycentre GM) for 9<br>• galaxy profile: `realSkyLimitingMagnitude` 6.5<br>• the fictional station dataset<br>Hashes are checked against the manifests on every build |
| Blender asset | `Tools\Blender\run_blender.ps1 Tools\Blender\scripts\make_space_station_v001.py`, then `Tools\Unreal\run_python.ps1 Tools\Unreal\import_assets.py` | Station: validation PASS (closed, 4,624 triangles, 38 × 77 × 41 m, 6 material slots), preview kept in `Docs/Evidence/M8/`. Import: 8 of 8 assets passed the bounds, axes and slot checks (the commandlet exits 255 on linker warnings for the regenerated folders; the script reports success) |
| Materials | `Tools\Unreal\run_python.ps1 Tools\Unreal\create_materials.py` (v1.3.1) | Eclipse-shadow node in the body, atmosphere and cloud materials; star `BoostSlope`; 0 Python errors |
| Editor / Game build | `Tools\build.ps1` / `-Target UniverseExplorer` | Both succeeded |
| Unit tests | `Tools\test.ps1` | **149 / 149 passed**. New `RUE.Advanced` (18 cases):<br>• UTC across the 2016 leap second; J2000 = 11:58:55.816 UTC; estimate and before-1972 labels<br>• temperature and state-vector blocks; Jupiter −110 °C<br>• N-body: two-body closure, energy and angular momentum over 100 years (2e-13, 4e-14), 20 years forward and back within 35 m, bit-identical results whatever came before (including a split step budget)<br>• Horizons 1950/2026/2050: planets ≤ 1.53″ against the Kepler model's 400″<br>• Moon table ≤ 1.9 km from Horizons mid-interval<br>• **44 / 44 NASA eclipses with their types; worst greatest-eclipse time 41 s**<br>• the Hipparcos sky (Sirius 2.64 pc, 23.5 Lsun), named stars, real-sky replacement (StarsNear has no naked-eye procedural star)<br>• the station loads only after its external parent; 600 km, 96.7 min, 47° |
| Runtime | `Tools\test.ps1 -Runtime` | **6 / 6 passed**. New `RUE.Runtime.AdvancedScenario`:<br>• N-body switch: Earth moves 2,735 km against Kepler; the first evaluation takes 27 frames and a 40-year jump catches up over 40 frames, one step budget per frame<br>• eclipse "Go" for the 2027-02-06 annular and the 2028-12-31 total lunar eclipse: time paused at the greatest instant, framed; the renderer's shadow occluder is the Moon on Earth and Earth on the Moon<br>• flight to the station: mesh drawn at 154 m<br>• the 8,785-star layer<br>The galaxy scenario passes again after the fly-to fix (ADR-026) |
| Visual review | `Tools\test.ps1 -Gallery` (40 framings) | Kept in `Docs/Evidence/M8/`:<br>• the Moon's shadow on Earth (2027-02-06 annular: soft penumbra; 2027-08-02 total: umbra and penumbra)<br>• the dark-red Moon of 2028-12-31, labelled "UTC (estimate)" beyond the leap-second table<br>• the sunlit station with Earth behind<br>• Orion from the Solar System with Betelgeuse, Rigel, the belt and M42 in place |
| Performance | same run, `gallery_fps.csv` | Earth 34.0 FPS (M7: 32.5), 168,000 galaxy sprites drawn (M7: 197,000; naked-eye procedural stars replaced by 8,785 real ones), towards the Galactic centre 16.6 FPS (M7: 17), station close-ups 24–28 FPS |

## M7 evidence (2026-11-30)

Gate: performance benchmark and scale-transition review (IMPLEMENTATION_ROADMAP.md). Design: ADR-025.

| Check | Command | Observed result |
|---|---|---|
| Source retrieval | `Tools\Data\fetch_deep_sky_sources.ps1` | 8 files, manifest with SHA-256. SIMBAD via the IDIA mirror (the CDS host's query endpoints answered 404); BHG2016 values verified against the review's full text and kept as quoted excerpts only |
| Data build | `python -I Tools\Data\build_deep_sky_catalog.py` | `deep_sky.json`: 15 objects. Galaxy profile `milkyway-v1`. Report: `Data/Reports/deep_sky_import_report.md` |
| Material generation | `Tools\Unreal\run_python.ps1 Tools\Unreal\create_materials.py` (v1.2.2) | `M_RueGalaxyPoints` and `SM_RueSprite` added; 0 Python errors |
| Editor / Game build | `Tools\build.ps1` / `-Target UniverseExplorer` | Both succeeded |
| Unit tests | `Tools\test.ps1` | **131 / 131 passed**. New `RUE.Galaxy` (20 cases): frames (Hipparcos rotation, pole and centre, published l/b of M31, LMC and Sgr A* within 0.01°, Sgr A* at the origin, round trips from 1 km to 3e23 m), catalog validation and rejection, profile parsing, local density reproduced to 1e-9, scale lengths, bulge share, arm-factor mean, band coverage, cell determinism and ID round trips, 1 pc exclusion around the Sun, statistics (118,115 generated vs 118,306 expected around the Sun), galaxy-star systems (0 parser errors, deterministic), integrated light, deep-sky imagery and M31 orientation (PA 35°, cos i = axis ratio) and L_V 2.0e10 Lsun. The M6 golden fixture still matches (the standalone generator path is unchanged) |
| Scale transitions | `Tools\test.ps1 -Runtime` | **5 / 5 passed**. New `RUE.Runtime.GalaxyScenario`: galaxy map at 45 kpc and back (view and selection restored); flight from Earth to Andromeda (2.4e22 m) with a distance that never increased and stayed finite every frame, selection kept; save at M31 → Sol → load restores the deep-sky anchor; visiting the galaxy star nearest the Sun moved the camera by less than 1,000 km (test bound; the conversion rounding of an 8 kpc offset is ~3e4 m) across the system switch; flying back to the Sun re-entered the solar system on its own |
| Scale-transition review | `Tools\test.ps1 -Gallery` (33 framings) | 12 new galaxy-scale framings, kept in `Docs/Evidence/M7/`:<br>• Earth orbit: black sky, resolved stars<br>• from the Sun: a Milky Way band, dimmed by dust towards the centre<br>• 30 pc: neighbouring procedural stars with markers<br>• the Galaxy face-on (barred spiral) and edge-on<br>• Andromeda at 70 kpc<br>• the Orion Nebula, Ring Nebula and Pleiades<br>• the Sombrero<br>• the Local Group from 2.3 Mpc<br>• a visited galaxy-star system with its PROCEDURAL banner<br>Markers, labels and the inspector are correct at every scale |
| Performance benchmark | same run, `gallery_fps.csv` (A/B framings) and `-ExtraArgs -RueProfileGpu` | Audited UHD 630, 1280×720:<br>• solar-system framings **26–37 FPS** (M6: 33–58)<br>• galaxy framings **34–57 FPS**<br>• the view towards the centre 17 FPS<br>• galaxy layers ~8 ms at Earth (32.5 vs 42.2 FPS hidden) for ~197,000 drawn sprites; 0 actors per star<br>The first version cost 12–24 ms (ProfileGPU: 17.6 ms in translucency); reduced by fewer particles, deep-sky LOD, invisible-sprite collapse and dust |

## M6 evidence (2026-11-30)

Gate: reproducibility and scientific-labelling review (IMPLEMENTATION_ROADMAP.md). Design: ADR-022.

| Check | Command | Observed result |
|---|---|---|
| Editor / Game build | `Tools\build.ps1` / `-Target UniverseExplorer` | Both succeeded |
| Unit tests | `Tools\test.ps1` | **111 / 111 passed**. New `RUE.Procedural` (10 cases, listed below) |
| Reproducibility | same run | Same seed gives byte-identical catalog JSON, independent of generation order; golden fixture `Data/TestVectors/procedural_neighbourhood-v1_seed42.json` matches (generator 1.0.0, profile v1) |
| Validity sweep | same run | 300 seeds → 300 valid systems, 879 planets, 236 moons, 20 ringed bodies. Every system parses with 0 errors and 0 warnings and evaluates to finite states. Planets keep ≥ 8 mutual Hill radii between apoapsis and periapsis; moons lie within 3 R to 0.4 R_Hill |
| Population | same run | 20,000 stars: each spectral class within 4σ of the profile's LeDrew (2001) fractions; masses within class ranges |
| Runtime | `Tools\test.ps1 -Runtime` | **4 / 4 passed**, including `RUE.Runtime.ProceduralScenario`: visit seed 42 via the console, search, focus a generated planet, save → Sol → load regenerates the system, a bookmark into the system works from Sol |
| Labelling review | `Tools\test.ps1 -Gallery` | System PS-3F3 (seed 1011): PROCEDURAL banner, message line, inspector notice, `procedural` classification and provenance rows, "(procedural)" in search. Kept in `Docs/Evidence/M6/` |

New `RUE.Procedural` cases: SplitMix64 known answers (independent Python check), distributions, profile parsing and rejection, physics relations, ID round trip, reproducibility, golden fixture, 300-seed validity, class statistics.

## M5 evidence (2026-11-30)

Gate: end-to-end exploration scenarios pass (IMPLEMENTATION_ROADMAP.md, TEST_PLAN.md "Runtime acceptance scenarios"). Design: ADR-021.

| Check | Command | Observed result |
|---|---|---|
| Editor / Game build | `Tools\build.ps1` / `-Target UniverseExplorer` | Both succeeded |
| Unit tests | `Tools\test.ps1` | **101 / 101 passed**. New: `RUE.Exploration.Flight` (11 cases, including landing from 10 km on the Moon in under 60 s at ≤ 3 m/s, never penetrating a surface, determinism, non-finite input), `RUE.Save.ExplorationState` (8 cases: exact round trip, newer-version / schema / NaN / range / ID / duplicate rejection, all-or-nothing, atomic write with `.bak`, slot names), 3D marker occlusion, speed formatting |
| End-to-end scenario | `Tools\test.ps1 -Runtime` | **3 / 3 passed**. `RUE.Runtime.ExplorationScenario` (21 s) covers:<br>• launch on Earth (logged; the Sun is not falsely "visited")<br>• search Mars and fly there (distance strictly decreasing every frame: no coordinate jumps)<br>• map and back, with the selection and view restored exactly<br>• bookmark round trip<br>• save → perturb → load (time bit-exact, selection, view and log restored)<br>• corrupt save rejected with no state change<br>• ship landing autopilot from 300 m on the Moon (touchdown ≤ 3 m/s, resting on the 3 m gear)<br>• save while landed → lift off → load (landed again at the same body-fixed spot) |
| Visual review | `Tools\test.ps1 -Gallery` | 14 framings, adding the ship in low Earth orbit and landed on the Moon (near-surface patch, horizon, star-lit ship, no markers below the horizon). Kept in `Docs/Evidence/M5/` |
| Performance profile | same run, `gallery_fps.csv` | Ship framings: **33–45 FPS** average on the audited iGPU (the lit ship adds a shadow-casting directional light); other framings unchanged (33–58 FPS) |

## M4 evidence (2026-11-30)

Gate: visual review and performance profile (IMPLEMENTATION_ROADMAP.md). Design: ADR-020.

| Check | Command | Observed result |
|---|---|---|
| Material generation | `Tools\Unreal\run_python.ps1 Tools\Unreal\create_materials.py` (v1.1.0) | 7 materials (adds `M_RueAtmosphere`, `M_RueClouds`; ring shadow in `M_RueRing`), 0 Python errors |
| Editor / Game build | `Tools\build.ps1` / `-Target UniverseExplorer` | Both succeeded. The Game target first failed because an M3 asset test used the editor-only `UStaticMesh::IsNaniteEnabled`; game builds now check `HasValidNaniteData()` instead |
| Unit tests | `Tools\test.ps1` | **81 / 81 passed** (new: orbit drawing path passes exactly through the body, refined to < 1e-6 of the circumference) |
| Runtime scenario | `Tools\test.ps1 -Runtime` | 2 / 2 passed |
| Visual review | `Tools\test.ps1 -Gallery` | 12 framings reviewed. Earth: lit-limb atmosphere and a rotating cloud layer. Crescent: no orbit line across the disc after the sampling fix. Saturn 2017 solstice: planet shadow falls across the rings on the antisolar side. Close approach (Earth at 2,629 km, Moon at 1,263 km altitude): smooth LOD0 silhouettes, no jitter. Kept in `Docs/Evidence/M4/` |
| Performance profile | same run, `gallery_fps.csv` | Audited iGPU (UHD 630), 1280×720: **36–58 FPS average** per framing; worst frame 28–48 ms, except one 0.64 s hitch on the first shot (first-use shader/streaming) |

## M3 evidence (2026-11-30)

| Check | Command | Observed result |
|---|---|---|
| Blender generation (5.2.2 LTS, headless) | `Tools\Blender\run_blender.ps1 Tools\Blender\scripts\make_{planet_kit,spacecraft_explorer,asteroid}_v001.py` | 7 assets, all validations passed. Planet sphere LOD0 16,128 tris and LOD1 2,208; ring annulus 512; spacecraft 4,532 tris, 21.6 × 11.3 × 5.9 m, nose +X; collision proxy 12; asteroid LOD0 5,120 and LOD1 320 (seed 7341) |
| Unreal import | `Tools\Unreal\run_python.ps1 Tools\Unreal\import_assets.py` | 7 / 7 passed bounds and axis checks (cm, Y mirrored); Nanite disabled. Report: `Data/Reports/asset_import_report.json` |
| Fresh-process verification | `Tools\test.ps1` | **80 / 80 passed**, including `RUE.Assets.GeneratedMeshes` (triangles, slots and bounds exactly equal Blender) |
| In-app use | `Tools\test.ps1 -Gallery` | Bodies use the Blender spheres (LOD0 above 48 px) and Saturn uses the annulus; smooth silhouettes confirmed visually |

Previews: `Art/Previews/*.png`. Sources: `Art/Source/*.blend`. Manifests: `Art/Manifests/*.json`.

## M2 evidence (2026-11-30)

| Check | Command | Observed result |
|---|---|---|
| Data import | `python -I Tools\Data\build_solar_system_catalog.py` | 10 objects, 36 Horizons vectors. Worst planet error is 4.50× JPL nominal (acceptance ≤ 5×); Moon worst is 13,587 km (≤ 25,000 km). Report: `Data/Reports/solar_system_import_report.md` |
| Material generation | `Tools\Unreal\run_python.ps1 Tools\Unreal\create_materials.py` | 5 materials generated, 0 Python errors |
| Editor build / Game build | `Tools\build.ps1` / `-Target UniverseExplorer` | Both succeeded with no warnings |
| Unit tests | `Tools\test.ps1` | **79 / 79 passed**: orbit, Horizons validation, IAU rotation, parser v2, scaled space, search, inspector, formatting, plus all M1 tests |
| Horizons validation (in the tests) | — | C++ against the Python reference: worst 0.006 m. Worst error / bound: 0.90 |
| Rotation model | — | All 8 planetary obliquities match NSSDC values (Mars 25.19° needs the IAU periodic terms); Earth sidereal day 86,164.09 s; Venus 243.02 d retrograde |
| Runtime scenario | `Tools\test.ps1 -Runtime` | Passed: 10 body visuals, search/select/reject, Saturn focus transition, and time flow at 86,400× tracking Earth's orbital motion (sim 386,115 s vs 386,108 s expected) |
| Visual review | `Tools\test.ps1 -Gallery` | 8 framings captured; key shots kept in `Docs/Evidence/M2/`. Rendered at **41 FPS** on the audited iGPU |

## Requirement coverage

| ID | State | Evidence / gap |
|---|---|---|
| RUE-001 | Met | Launches into the 3D solar system with UI; the Win64 packaged build runs all runtime scenarios (M9) |
| RUE-002 | Met | Stable ID tests |
| RUE-003 | Met | SI units and provenance on every science block (test "provenance on every science block") |
| RUE-004 | Met | Frame and scaled-space tests; camera-relative rendering replaces origin rebasing (ADR-016) |
| RUE-005 | Met | Clock tests plus runtime checks |
| RUE-006 | Met | Click, list and search selection with an inspector (runtime scenario, UI tests) |
| RUE-007 | Met | Kepler orbits, IAU rotation, orbit lines through the body (Horizons-validated). M16: also for bodies placed by the Moon table or the N-body model (osculating ellipses); orbits and poles stay valid over the whole clock range, held at their validity spans' edges with a notice |
| RUE-008 | Met | 259 unit tests and 17 runtime scenarios (M16); the runtime scenarios, the clock and the numeric audit specs also run inside the packaged build |
| RUE-009 | Met | Validated against 36 JPL Horizons vectors |
| RUE-010 | Met | Orbit, free, ship, system-map and galaxy-map views; log-speed flights from 3 m (landed) to 1e24 m with a monotonic approach verified (Earth to Andromeda in the galaxy scenario); scale bands from planet approach to extragalactic; seamless system entry without camera jumps (ADR-025) |
| RUE-011 | Met | Blender LOD spheres, per-body styles, atmosphere and cloud shells, rings with planet shadow (M3/M4). M12: public-domain NASA/USGS maps for Mercury, Earth, the Moon, Mars and Jupiter (ADR-031); the other bodies keep the illustrative look, disclosed in the inspector; M13: true slopes of the Moon, Mars and Mercury from LOLA, MOLA and the MESSENGER DEM (ADR-032); M14: production models of the ship, station, asteroid, astronaut and rover with baked PBR textures (ADR-033) |
| RUE-012 | Met, except alias lists | Search by exact ID (also ignoring spaces and punctuation, M16), name (including designations printed in it, such as NGC 6822), prefix, word and tag, with parent disambiguation; procedural galaxy stars by stable ID, and by PS- name while on screen. Alias lists that are not part of a name (Luna, NGC 224, Bayer names) need a schema change awaiting the owner's decision (ADR-035) |
| RUE-013 | Met | Deterministic generator: byte-identical output per seed, golden fixture, seed and generator version recorded in every dataset (ADR-022) |
| RUE-014 | Met | Distant objects are instanced (GPU-placed sprites, 41 instanced components for ~245,000 sprites, no actor per star) with brightness LOD for stars and size LOD for deep-sky objects; profiling evidence in "M7 evidence" (A/B FPS, ProfileGPU) |
| RUE-015 | Met | JSON exploration state (time, view, selection, bookmarks, discoveries): exact round-trip test and runtime save/load/reject scenario |
| RUE-016 | Met (prototype) | Landing autopilot: controlled landing unit test (10 km, Moon) and runtime landing (300 m); near-surface patch. M13: landings on the Moon, Mars and Mercury follow their elevation grids, and the patch follows the terrain (Olympus Mons summit and Tycho in the runtime scenario). M16: every touchdown, manual or autopilot, leaves the ship upright on its gear, and head-on approaches touch down at 2 m/s or less at every speed setting |
| RUE-017 | Met | Procedural Milky Way from a published structure model: repeatable generation (determinism and statistics tests, ID round trips) and a performance profile; M11: red giants and white dwarfs as their own deterministic populations (ADR-030) |
| RUE-018 | Met | Optional selective N-body (Sun, planets, Moon): stability tests (energy, angular momentum, reversibility, determinism), accuracy against Horizons, bounded per-frame cost, Kepler fallback outside ±500 years (ADR-026) |
| RUE-019 | Met | Every M8 import (IERS, NSSDC, NASA eclipses, Hipparcos, IAU names, Horizons Moon) records URL, retrieval time, SHA-256 and licence; reports in `Data/Reports/m8_import_report.md` and the catalogs' provenance blocks |

## Known limitations (after M16)

- Surface appearance: Mercury, Earth, the Moon, Mars and Jupiter show public-domain NASA/USGS maps (M12; Jupiter's longitude placement is approximate). The other bodies are procedural and illustrative (disclosed in the inspector). The Moon, Mars and Mercury are shaded with their true slopes (M13: LOLA, MOLA, MESSENGER DEM), but mountains cast no shadows, and there is no detail texture: up close the maps are soft (about 2.7 km per pixel on the Moon, 10 km on Earth). Earth has no relief layer (its map has shaded topography), no night lights and no real clouds.
- The atmosphere is a rim-glow shell, not a scattering model. Clouds rotate with the body and have no weather motion.
- The planet shadows the rings, but the rings don't shadow the planet. Eclipse shadows use one occluder per body (the nearest to its Sun line); the umbra's red tint is illustrative.
- The orbit camera always centres the focused body; horizon views use the ship or the free camera.
- Spacecraft flight is assisted (speed scales with distance to the nearest surface), not orbital mechanics. There is no gravity or damage model.
- The models (M14) are procedural, hand-tuned hard-surface models with baked PBR textures, not sculpted or photoscanned. Up close, the astronaut and the rover read as good game props, not film-grade characters. They are static: no rig, no animation, no on-foot or rover gameplay. The engine glow is static. The asteroid model is not drawn in the app. A parked ship is not saved with the view: a load leaves it where it is until the ship is launched again.
- The near-surface patch follows the elevation grid on the Moon, Mars and Mercury (M13), but the grid has 0.25° cells (7.6 km on the Moon), so close to the ground the terrain is smooth; there is no detail texture, and the ship casts no shadow on the ground. Elevations are drawn on the mean sphere: on Mars, absolute radii differ from the real ones by the areoid's departure from it (up to about 10 km, mostly the flattening). Other bodies land on their mean sphere.
- The video guide (M15) is English only, with a synthetic voice. It shows the 1280 × 720 layout, and there is no interactive tutorial in the program. It must be filmed again after user-interface changes (`Tools/Guide/README.md`).
- The free camera keeps eye height (1.7 m) above the surface of the solid body it is near, and cannot go inside it or below a gas giant's mean sphere. Catalog spacecraft are open structures it can enter. Below Jupiter's and Saturn's drawn cloud tops, the near-surface patch, the landing surface and the free camera's floor use the mean sphere. Descending over the equator, the view therefore switches from the drawn cloud tops to the patch 200 km above them, with the ground 1,581 km (Jupiter) or 2,036 km (Saturn) lower. The orbit camera never gets that close.
- Validity spans (M16):
  - Outside 1800-2050 (the Moon: 1990-2030), the a, e and i of the approximate orbital elements are held at the span's edges, while the orbits keep precessing.
  - Outside J2000 ± 2000 years, the linear pole terms of Mercury, Earth, the Moon, Mars, Jupiter and Saturn are held. That span is a project choice; the IAU gives none.
  - There is no long-term secular or precession model. Axial tilts measured against the orbit plane of date therefore drift far from J2000 (Mercury by 1.2° at ±10 kyr).
  - The inspector shows a notice and tags the tilt "approximate".
- Search has no alias lists (Luna, NGC 224, Bayer names). They need an optional `aliases` field in the catalog schema, which awaits the owner's decision (ADR-035). Procedural galaxy stars are found by stable ID at any time, and by their PS- name only while marked, focused or selected.
- Flight (M16):
  - Assisted-flight braking is firmer above 1.67× and with Boost than at 1×.
  - An oblique approach at a very high gain can slide for one frame before it touches down, for example 30× or more with Boost, or 100× at 10-20 fps.
  - During a fly-to, V, B, F5, M and N still see the camera one clock step old.
- Builds up to 1.3.1 load a body-fixed free view saved by 1.3.2 (near a surface) with a warning, and place it in ecliptic axes.
- "New system" in sparse space (about 1.3-21 kpc above the disc at the Sun's radius, or near the disc's edge) lists the whole 50 pc sphere: a hitch of about 0.1-0.2 s. Near the Galactic centre a pick takes a few tens of ms.
- Near a relief pole the surface is a cone towards the polar row's mean: it has one height and no steps, but it is not smooth at the pole point itself.
- Overlay:
  - Text that wraps automatically learns its width at its first paint. In a new overlay (startup, or a text-size or contrast change), the hints, the scale note, the settings notes and the developer panel stay on one line for their first frame.
  - On windows that are not 16:9, the bottom rows lay out 1880 units wide for the very first frame after startup.
  - The mouse wheel over a panel still zooms the view.
  - Under `-nullrhi`, Slate does not paint, so paint-time behaviour is checked only in rendered runs (the EVENTS dates, the inspector's header surviving its refresh, panel clicks).
- The fetch scripts cannot check the size of a download whose server announces no Content-Length: the chunked VizieR, SIMBAD TAP and Horizons queries.
- Saves are JSON files in `Saved/SaveGames/` with no cloud or versioned migration yet (schema v1 only).
- One star system is loaded at a time. Every star of the procedural Milky Way can be visited (its system is generated on entry), and standalone M6 systems (`rue.System.Generate <seed>`) are shown at the Sun's place in the galaxy.
- The naked-eye sky is the real Hipparcos catalogue (points), moved by its proper motions as linear space motion (M10; no radial velocities, so nearby fast stars drift slightly in distance only to second order). Procedural galaxy stars are main-sequence stars, red giants and white dwarfs (M11). There are no binaries, supergiants, neutron stars or black holes, and no proper motion or Galactic rotation over time; evolved stars follow the systems' spatial density (no separate scale heights for old stars); extinction is applied only to the Milky Way's integrated light seen from inside.
- N-body mode: point masses (no asteroids, Pluto, figures or tides); after a long time jump Kepler is shown for a few dozen frames while it catches up. The Moon's N-body orbit is coarse (0.9–1.9 Mm in 50 years); the Horizons table is used in 1950–2050.
- Eclipse predictions exist only in 1950–2050 (the Moon table). Ground tracks (M10: greatest-eclipse point, central line, duration and width at greatest eclipse) need UTC, so they exist from 1972 on; there are no northern/southern limit lines or circumstances for an arbitrary observer, and lunar limb profile is not modelled. UTC after June 2027 is an estimate (no future leap seconds known), and so is UT1 for ground tracks after it.
- The fictional station flies a two-body orbit (no drag or J2 precession).
- Deep-sky imagery is illustrative particle models; galaxy light and nebulae use display gains (x120, x16). Nebula and cluster brightness is illustrative (no sourced integrated photometry); the Carina Nebula's size is illustrative.
- The galaxy layers cost ~8 ms per frame at High on the audited iGPU (about 168,000 sprites near Earth; 187,000 with the M11 red giants); Medium and Low cut the sprites to 86,000 and 45,000.
- Procedural systems are bit-reproducible on the same build and platform only (std math library); a different compiler may need the golden fixture regenerated after review (ADR-022).
- Procedural systems have one star and no binaries. Galaxy stars can be red giants or white dwarfs, whose planets were laid out around the progenitor; the inner ones were engulfed, and a white dwarf's survivors moved out with its mass loss (M11). Standalone systems (`rue.System.Generate`) are main-sequence. Planet radii follow the mean mass–radius relation, without scatter.
- The first gallery shot has a one-off hitch of about 0.6 s (first-use shaders and streaming).
- The clock is per game world (ADR-006).
- Duplicate JSON keys are not detected.
- Keyboard remapping covers the 22 single-key actions (settings panel, M10). Movement (WASD/QE), roll (Z/C), the mouse and the gamepad are fixed. F11 (fullscreen) and, in development builds, the console key cannot be bound (M16). The gamepad selects with RB, the body or marker nearest the view centre (M16). The panels, lists and search need the mouse and keyboard.
- Windows only. Performance figures are from the audited iGPU over RDP; there is no agreed target PC.
- Mapped imagery covers five bodies (M12) and relief three (M13). Venus has no visual surface map (its surface is only known by radar), and Saturn, Uranus, Neptune and the other moons have none in this release.

## Current blockers

- None for the release. Open owner decisions (not blockers): a target PC for performance claims (figures are from the audited iGPU only), and whether any binary should be published publicly. Since M16, two more:
  - whether to delete and recreate the public mirror repository, to purge the Blender files that were published before the gate could read them (F51, ADR-035);
  - whether to add an optional `aliases` field to the catalog schema for search (F116). Planetary imagery was settled in M12. The GitHub release uploads (1.0.0 to 1.3.0) need the owner: Claude Code's permission check refused them three times.

## Update rules

Update this file after every accepted milestone. Do not check a box without evidence.
