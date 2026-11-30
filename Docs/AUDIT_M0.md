# M0 Audit Report — Repository and Environment

- **Date:** 2026-11-29
- **Scope:** `Docs/Spec/09_CLAUDE_CODE/PROMPT_00_REPOSITORY_AUDIT.md`
- **Status:** Audit reviewed and plan approved by the user on 2026-11-29.

All facts below were observed with commands run on the development machine. Nothing here is assumed.

## 1. Environment summary

| Item | Observed | Assessment |
|---|---|---|
| OS | Windows 11 Pro 10.0.26200, x64 | OK |
| Unreal Engine | **5.8.3** launcher build at `C:\Program Files\Epic Games\UE_5.8` (CL 58210709). `UnrealEditor.exe`, `UnrealEditor-Cmd.exe`, `Build.bat`, `RunUAT.bat` and UBT are present | OK |
| C++ toolchain | VS **Build Tools** 2022 17.14.41 (no VS IDE). MSVC toolset folder `14.44.35207`, compiler `19.44.35229` | OK: UBT selected "Visual Studio 14.44.35229 toolchain" in the M0 build (see §6) |
| Windows SDK | 10.0.22621 (UE 5.8 `MainVersion`) and 10.0.26100 | OK |
| Clang | Not installed | Optional for UE 5.8; not needed |
| .NET | .NET SDK 10.0.403; UE bundles .NET 10 for UBT | OK |
| Blender | **5.2.2 LTS**, portable, at `<local folder>\tools\blender-5.2.2-windows-x64\blender.exe`. That folder belongs to a different project. Background Python works (Python 3.13.13), and the glTF and FBX add-ons are present | Usable. The path must be configurable (ADR-007) |
| GPU | **Intel UHD Graphics 630** (integrated) only. Driver 26.20.100.7642, dated 2020-01-21. A GeForce GT 710 is registered but not present | **Blocker for M2+ visual work** (see §4) |
| CPU / RAM | Intel i7-8700, 6 cores / 12 threads, 64 GB RAM | OK for compiling |
| Disk | C: 359 GB free; D: 670 GB free (project drive) | OK |
| Session | Remote Desktop (`RDP-Tcp#0`), 1024×768 | Limits interactive editor use |
| Tools | Git 2.55, Git LFS 3.7.1 (global filter configured), Python 3.12.10, GitHub CLI (authenticated). No CMake, clang-format or Perforce | OK |

## 2. Repository map (before M0 setup)

The folder was **not** a git repository and had no Unreal project. It contained:

- `Realistic_Universe_Explorer_Claude_Code_Package_v1.0.zip`, the specification package (31 files, Markdown plus one PNG)
- `Explorateur d'univers réaliste _ dossier de conception futuriste.png`, byte-identical to the package's `05_VISUAL_DESIGN/DESIGN_ASSETS/cover_concept.png`
- `Realistic Universe Explorer Design Package.png` and `Realistic Universe Explorer Showcase.png`, distinct concept images that are not in the package

Conclusion: **new repository**, with no existing functionality to preserve.

## 3. Specification gaps

1. **The sample fixture can't drive Keplerian propagation.** `07_DATA/sample_solar_system.json` gives only `semiMajorAxisM`, `orbitalPeriodS` and `eccentricity`. It has no `i`, `Ω`, `ω` or `M0`, no gravitational parameter, no rotation data and no provenance records. M2 needs a sourced, licence-checked dataset.
2. **The time standard is unspecified.** Proposal: internal time is seconds since J2000.0 on the TDB scale. Calendar display is TDB-labelled until a leap-second table exists for UTC.
3. **Unit encoding.** The data dictionary allows either unit-suffixed keys or a unit metadata object. The fixture uses suffixes. Proposal: suffixes are the rule.
4. **Version fields overlap.** `schemaVersion` (per file) and `dataVersion` (per object) both appear. Proposal: `schemaVersion` is required per file; `dataVersion` is an optional per-object data revision.
5. **Barycentre.** The architecture defines barycentric frames, but the fixture parents planets to `sol`. This is acceptable for M1 if recorded as an approximation.
6. **Test framework.** The spec asks for "pure C++ unit tests" plus Unreal automation tests. Proposal for M1: Unreal Automation tests run headless (`-nullrhi`), with numerical code kept engine-light.

## 4. Version and API risks

| Risk | Detail | Mitigation |
|---|---|---|
| GPU / driver deny-list | UE 5.8 `Engine/Config/BaseHardware.ini` deny-lists this Intel driver for **D3D12**: Gen 7–10 needs ≥ 101.2140, and the installed one is 100.7642. It also deny-lists it for **D3D11** (driver date before 2020-08-06). The iGPU can't meaningfully preview Lumen, atmosphere or Nanite, and a 60 FPS target can't be measured here | M1 runs headless. Decide target hardware before M2. A driver update needs user approval |
| Banned MSVC range | UE 5.8 bans 14.44.0–14.44.35210. The folder name is 14.44.35207, but the compiler is 19.44.35229 | **Resolved:** UBT used 14.44.35229 and the build succeeded |
| No VS IDE | Command-line builds work; debugging needs VS Code, Rider or a later VS install | Accepted for now |
| Path with spaces and parentheses | The project path contains `(` `)` and spaces | **Resolved:** `Build.bat` handled the quoted `-Project=` argument |
| Blender in a foreign folder | The other project could move or delete it | Configurable path (ADR-007) |

## 5. Approved plan

- **M0 (this report):** UE 5.8 C++ project `UniverseExplorer` in the repository root; specification in `Docs/Spec/`; root `CLAUDE.md`; `Tools/build.ps1`; git with LFS rules; one local baseline commit, no remote.
- **M1:** stable IDs, unit conversions, explicit-unit data structures, versioned catalog parser and validator, simulation clock, double-precision coordinate frames with camera-relative conversion, universe and clock subsystems, sample fixture loading, debug overlay, automated tests.
- **Before M2:** decide target hardware; select and licence-check an orbital-elements dataset.

## 6. M0 build evidence

Command:

```
powershell -NoProfile -ExecutionPolicy Bypass -File Tools\build.ps1
```

This runs `Build.bat UniverseExplorerEditor Win64 Development -Project=<root>\UniverseExplorer.uproject -WaitMutex`.

Observed result: `Using Visual Studio 14.44.35229 toolchain ... and Windows 10.0.22621.0 SDK`, 7 actions, `Result: Succeeded`, UBT exit code 0, about 98 s.
