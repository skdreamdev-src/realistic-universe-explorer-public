# Release audit — Realistic Universe Explorer 1.3.1

Date: 2026-12-01 · Engine: UE 5.8.3 · Platform: Win64

This release adds one milestone to 1.3 (`Docs/RELEASE_AUDIT_1.3.md`): M15, the narrated video guide, and the first-use fixes found while filming it (ADR-034).

The owner's request was: "I don't understand anything how to use this program, make a video guide for use", then "go end to end". Every number below comes from a command run for this release.

## 1. What is new

| Item | Result | Evidence |
|---|---|---|
| Video guide (M15) | **New:** `RealisticUniverseExplorer_VideoGuide.mp4` (4 min 12 s, narrated, 23 chapters) and its English subtitles (`.srt`), **in the zip beside `UniverseExplorer.exe`**. It is filmed from the real program, with highlights and key badges, and ends with a quick-reference card of every key. | STATUS "M15 evidence"; `Docs/Guide/`; `Docs/Evidence/M15/` |
| Fixes | • **Landed ship on the ground:** time is now advanced once at the start of each frame. Before, the camera and the ship were placed one time step behind the planets, and at normal speed a landed ship sat about 1.5 km off the Moon's drawn terrain (no ground visible).<br>• **Flying at the ground:** the ship brakes faster than it accelerates. Holding W towards the Moon now ends in a gentle touchdown, not a 248 km/s crash.<br>• **Walking around:** after stepping out (V), the free camera moves and turns with the body it is on, stays at eye height (1.7 m) above the terrain, and walks at about 3 m/s near the ground.<br>• **Getting back in:** V near a parked ship gets back into it (before, it launched a new ship). | ADR-034; `RUE.Runtime.ReliefScenario`, `RUE.Exploration.Flight` |

## 2. Builds and tests

| Check | Command | Result |
|---|---|---|
| Editor and Game targets | `Tools\build.ps1`; `Tools\build.ps1 -Target UniverseExplorer` | Succeeded |
| Unit tests | `Tools\test.ps1` | **176 / 176 passed** |
| Runtime scenarios | `Tools\test.ps1 -Runtime` | **12 / 12 passed** after the final code change (11 scenarios, plus the video tour, which skips without its flag) |
| Visual review | The video tour: 2,278 rendered frames with the clock running, reviewed frame by frame (`Docs/Evidence/M15/`) | Passed. The 68-framing gallery was not run again: it films with the clock paused, which the clock change does not affect |
| Packaged Development | `Tools\package.ps1 -Smoke` | BUILD SUCCESSFUL (1,062 MB). **12 / 12 runtime scenarios passed inside the packaged game** |
| Packaged Shipping | `Tools\package.ps1 -Configuration Shipping -LaunchCheck -Zip -Version 1.3.1`, run from a neutral drive (`Docs/RELEASE_AUDIT_1.1.md` §3) | BUILD SUCCESSFUL. Launch check passed: rendered 40 s at 1280×720, no crash report; screenshot `Docs/Evidence/M15/shipping_launch_1.3.1.png`. `UniverseExplorer-1.3.1-Win64-Shipping.zip`: 372 MB (390,027,993 bytes), 74 entries, no debug symbols, no Saved folder; `THIRD_PARTY_NOTICES.md` and the video guide with its subtitles included.<br>SHA-256 `a70a81482dfe16c1910b94fe17690a50ec230c652c9926de2516b017a30f61ff` |

## 3. Binary hygiene: no local paths

- **Every file in the zip** was scanned, as ASCII and UTF-16, for local folder names, the user profile path, the project folder suffix, other projects' folders and an email domain: **no hits**.
  - A first scan matched the bare word for another project's folder inside "physical", in engine and Microsoft DLLs. The search was narrowed to that project's path and project file.
- **The executable:** the project's only source-file path in it is neutral (`R:\Source\UniverseExplorer`).
- **The video and subtitles** show and name only the program's own interface.

## 4. Publication

- The annotated tags `m15` and `v1.3.1` are pushed to the **private** repository. The public mirror receives the sources, the documents and the video guide, not the binary.
- **GitHub release:** not created; the upload stays with the owner, as for 1.0–1.3:

  `gh release create v1.3.1 Saved/Packaged/UniverseExplorer-1.3.1-Win64-Shipping.zip --repo skdreamdev-src/realistic-universe-explorer --verify-tag`
- **Public binary:** nothing in this zip names the build machine's folders. Publishing a binary publicly is still the owner's decision.

## 5. Release notes (1.3.1)

- **New: video guide.** Open `RealisticUniverseExplorer_VideoGuide.mp4` next to `UniverseExplorer.exe`. In about four minutes it shows how to explore the solar system, control time, search, fly the ship, land on the Moon, walk around, save, visit the galaxy and change the settings. Subtitles are in the `.srt` file beside it.
- **Fixed:** a landed ship now stands on the drawn ground while time runs. Flying straight at a surface ends in a gentle touchdown. Stepping out of a landed ship (V) keeps you beside it at eye height, walking pace and above the ground. V near the parked ship gets back in.

## 6. Known limitations

As listed in `Docs/Spec/12_ROADMAP/STATUS.md` ("Known limitations (after M15)"). In short:
- The guide is in English only, with a synthetic voice, and there is no in-program tutorial.
- The models are procedural, hand-tuned and baked props, and are not animated.
- Mountains cast no shadows.
- No binary stars.
- Windows only.
- Performance has been measured only on the audited Intel UHD 630.
