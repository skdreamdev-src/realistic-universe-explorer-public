# REALISTIC UNIVERSE EXPLORER
## Master Design, Architecture & Claude Code Development Package

**Vision:** An expandable, scientifically grounded, cinematic universe exploration and simulation application built with Unreal Engine 5, C++, and Blender.

**Design direction:** Hybrid Scientific + Cinematic  
**Scope:** Extremely ambitious, expandable universe  
**Primary implementation agent:** Claude Code  
**Modeling workflow:** Blender driven through scripts and repeatable asset-generation tasks  
**Package version:** 1.0 — initial production blueprint

---

## Read this first

1. Read `CLAUDE.md` completely.
2. Read `01_PROJECT/PROJECT_VISION.md` and `02_ARCHITECTURE/SYSTEM_ARCHITECTURE.md`.
3. Inspect the user's existing repository and installed Unreal Engine / Blender versions.
4. Do not assume the engine version, project name, plugins, hardware, or repository state.
5. Produce an environment and repository audit before changing anything.
6. Implement in the order specified by `12_ROADMAP/IMPLEMENTATION_ROADMAP.md`.
7. Keep `12_ROADMAP/STATUS.md` and `DECISIONS.md` current.
8. Build and test each milestone. Do not report a feature complete merely because source files were written.

## What this package is

This is a product and engineering specification, not a finished game, not a verified Unreal project, and not a guarantee of fully autonomous completion. It defines the intended product, architecture, constraints, visual language, Blender pipeline, data contracts, prompts, and acceptance gates. Claude Code must validate all implementation details against the installed engine and actual repository.

## Package map

- `01_PROJECT/` — vision, scope, user stories, requirements
- `02_ARCHITECTURE/` — modules, data flow, coordinates, performance strategy
- `03_SIMULATION/` — astronomical data, time, orbits, gravity
- `04_BLENDER/` — modeling, procedural assets, export pipeline
- `05_VISUAL_DESIGN/` — art direction, concept board, asset briefs
- `06_UX/` — navigation and interface specifications
- `07_DATA/` — sample data and data dictionary
- `08_QUALITY/` — test plan, acceptance criteria, risk register
- `09_CLAUDE_CODE/` — working agreement and reusable prompts
- `12_ROADMAP/` — phased delivery and status tracking

## Recommended first action

Run Claude Code from the root of the actual project repository, with this package copied into that repository (or open the package directory as a planning workspace). Give it the prompt in `09_CLAUDE_CODE/PROMPT_00_REPOSITORY_AUDIT.md`. Ask it to audit first and wait for approval before major changes.
