# Release audit — Realistic Universe Explorer 1.3.2

Date: 2026-12-04 · Engine: UE 5.8.3 · Platform: Win64

This release adds one milestone to 1.3.1 (`Docs/RELEASE_AUDIT_1.3.1.md`): M16, the fixes from a deep audit of the whole project (ADR-035, `Docs/AUDIT_M16.md`).

The owner's request was: "check deeply and deeply to find any bugs and complete all end to end". Every number below comes from a command run for this release.

## 1. What is new

| Item | Result | Evidence |
|---|---|---|
| Deep audit (M16) | **83 confirmed findings** (2 high, 29 medium, 52 low): 82 fixed, 1 partly fixed (search aliases, which need a schema decision). | `Docs/AUDIT_M16.md`; STATUS "M16 evidence" |
| Fixes you can see | • **"New system"** no longer freezes the game for 6-9 s (about 20 ms now).<br>• **Flying at the ground:** it ends in a gentle touchdown at every movement speed and with Shift, and the ship lands upright on its pads.<br>• **Large text:** the interface works from 75 % to 200 %. Panels, buttons and lists stay on screen, and the settings panel scrolls.<br>• **Object list:** a click selects and a double click flies, as the guide says.<br>• **Inspector:** has "Show orbit" / "Hide orbit".<br>• **Escape** closes the settings first.<br>• **Gamepad:** RB selects what is at the centre of the view.<br>• **Bookmarks, saves and the maps** come back to the same spot on the ground, even while time runs.<br>• **Far future and past:** planets no longer fall into the Sun after 10,000 years, and Earth's axis no longer tips over.<br>• **Orbit lines** pass through the Moon again, and through the planets in N-body mode.<br>• **Eclipse list (EVENTS):** no more stalls, and its "in N days" stays current. | STATUS "M16 evidence"; `Docs/Evidence/M16/` |
| Fixes under the hood | • The packaged game compiled the program with fast floating point, which broke the clock's precision far from today. It is now precise, as in the editor where the tests run.<br>• The tests never read or write the user's settings file.<br>• The video test fails if any frame is missing. | ADR-035 |
| Video guide | **Filmed again** after the interface changes: 4 min 27 s, 23 chapters. The narration was corrected (time speed, shortcut lists, the Galaxy button, rebindable keys, how to visit another star). The search chapter now types into the real search box, and the quick-reference card gained Esc and G. **In the zip beside `UniverseExplorer.exe`.** | `Docs/Guide/`; `Docs/Evidence/M16/video_*.png` |

## 2. Builds and tests

| Check | Command | Result |
|---|---|---|
| Editor and Game targets | `Tools\build.ps1`; `Tools\build.ps1 -Target UniverseExplorer` | Succeeded, no warnings; the Game target now compiles with `/fp:precise` |
| Unit tests | `Tools\test.ps1` | **259 / 259 passed** (83 new) |
| Runtime scenarios | `Tools\test.ps1 -Runtime`, and again with `-Rendered` | **17 / 17 passed** both times; the user's settings file byte-identical before and after |
| Visual review | `Tools\test.ps1 -Gallery` (75 framings, including the layout at 75 %, 150 % and 200 %) and the video tour (2,663 frames, 0 missing) | Reviewed. Earth at High runs at 34.5-34.7 FPS (M9 benchmark: 32.4) |
| Tools | `python -I Tools\Data\tests\test_audit_tools.py` | **22 / 22 passed** |
| Packaged Development | `Tools\package.ps1 -Smoke` | BUILD SUCCESSFUL (1,066 MB). **38 / 38 passed inside the packaged game**: the 17 runtime scenarios plus 21 unit specs whose numerics depend on the game build (the clock, time scales, orbit and rotation validity, procedural systems) |
| Packaged Shipping | `Tools\package.ps1 -Configuration Shipping -LaunchCheck -Zip -Version 1.3.2`, run from a neutral drive (`Docs/RELEASE_AUDIT_1.1.md` §3) | BUILD SUCCESSFUL. **Launch check passed: closed cleanly, no crash report**. The check now also watches `%LOCALAPPDATA%\UniverseExplorer\Saved\Crashes`, where Shipping writes them. Before 1.3.2 it watched only the package folder; that per-user folder was empty, so no crash was missed. The first launch's window was found minimised, so its screenshot showed only a title bar. A second launch of the same binary rendered normally at 1280×720 (`Docs/Evidence/M16/shipping_launch_1.3.2.png`). The check now restores a minimised window before the screenshot.<br>`UniverseExplorer-1.3.2-Win64-Shipping.zip`: 373 MB (390,980,792 bytes), 74 entries, no debug symbols, no Saved folder; `THIRD_PARTY_NOTICES.md` and the video guide with its subtitles included.<br>SHA-256 `f5c4690eff10504e4ad42d99b5ec72873f866bd0bb16966a38eff4d037bfee9a` |

## 3. Binary hygiene: no local paths

- **Every file in the zip** was scanned, as ASCII and UTF-16, for local folder names, the user profile path, the project folder suffix, other projects' folders and email fragments: **no hits**.
- **The executable:** the project's only source-file path in it is neutral (`R:\Source\UniverseExplorer`).
- **The video and subtitles** show and name only the program's own interface. Their text was checked for local paths and email fragments too.
- **The public source mirror:** since M16 its gate also reads inside zip archives, looks for user paths in binary files, and refuses compressed files it cannot read. That is how the Blender save files were caught: they were published before this fix, and they contain a user path and, in one file, the client folder name. They are no longer mirrored. Purging them from the public history needs the owner's decision (ADR-035).

## 4. Publication

- The annotated tags `m16` and `v1.3.2` are pushed to the **private** repository. The public mirror receives the sources, the documents and the video guide, not the binary.
- **GitHub release:** not created; the upload stays with the owner, as for 1.0–1.3.1:

  `gh release create v1.3.2 Saved/Packaged/UniverseExplorer-1.3.2-Win64-Shipping.zip --repo skdreamdev-src/realistic-universe-explorer --verify-tag`
- **Public binary:** nothing in this zip names the build machine's folders. Publishing a binary publicly is still the owner's decision.

## 5. Release notes (1.3.2)

- **Fixed:**
  - "New system" (G) no longer freezes the game.
  - Flying straight at a planet or moon always ends in a gentle landing, with the ship standing upright.
  - Bookmarks, saves and the system and galaxy maps return to exactly where you were, also on the ground while time runs.
  - Planets stay on their orbits however far you move time.
  - The eclipse list updates smoothly.
  - Packaged builds keep exact time far from today.
- **Easier to use:**
  - Every text size from 75 % to 200 % works.
  - Clicking a name in the list selects it, and a double click flies there.
  - "Show orbit" in the information panel.
  - Escape closes the settings first.
  - Gamepad RB selects.
  - Messages name the keys you chose.
- **Video guide:** filmed again for the new layout, with corrected narration.

## 6. Known limitations

As listed in `Docs/Spec/12_ROADMAP/STATUS.md` ("Known limitations (after M16)"). In short:
- Search finds names, designations and IDs, but not alias lists.
- Far from today, orbits and poles keep their last modelled values, and the information panel says so.
- The guide is in English only, with a synthetic voice.
- The models are not animated.
- Mountains cast no shadows.
- No binary stars.
- Windows only.
- Performance has been measured only on the audited Intel UHD 630.
