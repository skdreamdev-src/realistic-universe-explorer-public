# Implementation Roadmap

Durations are intentionally not promised: actual effort depends on hardware, engine version, experience, asset quality, and scope. Complete gates in order.

## M0 — Audit and project setup
Deliver: environment audit, repository map, toolchain validation, version decision, source control baseline.
Gate: user approves project configuration.

## M1 — Core foundation
Deliver: IDs, data schema, validation, clock, coordinate frames, unit conversion, tests.
Gate: clean compile and P0 foundation tests pass.

## M2 — Solar-system slice
Deliver: Sun, eight planets, orbit propagation, rotation, camera, selection, inspector, time controls.
Gate: deterministic scenario passes and runtime review approved.

## M3 — Visual production pipeline
Deliver: Blender scripts, planet sphere, rings, spacecraft blockout, asteroid, verified UE import.
Gate: scale/axis/material/LOD validation passes.

## M4 — Planet presentation
Deliver: globe materials, atmosphere, clouds/rings, close approach, LOD transition.
Gate: visual review and performance profile.

## M5 — Exploration gameplay
Deliver: spacecraft movement, navigation, bookmarks, search, save/load, optional landing prototype.
Gate: end-to-end exploration scenarios pass.

## M6 — Procedural star systems
Deliver: deterministic generator, system profiles, stable IDs, metadata, tests.
Gate: reproducibility and scientific-labeling review.

## M7 — Galaxy-scale representation
Deliver: galaxy/cluster data model, procedural visual layout, star instancing/cluster LOD.
Gate: performance benchmark and scale-transition review.

## M8 — Advanced simulation
Deliver: selective gravity enhancements, events, richer data import, improved time models.
Gate: numerical stability and provenance review.

## M9 — Polish and release
Deliver: accessibility, UX polish, quality presets, profiling, packaging, release audit.
Gate: all P0 requirements pass; no unresolved critical defects; user approves release.

## Dependency rule

Do not jump to M6/M7 before M1/M2 architecture is proven. Galaxy visuals can be prototyped as a standalone concept, but production integration depends on the coordinate, identity, LOD, and data architecture.
