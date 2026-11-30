# Coordinate Systems and Multi-Scale Rendering

## Problem

Astronomical distances span many orders of magnitude. A single float-based world coordinate cannot preserve precision from galaxy scale to meter-scale surface detail. Unreal Large World Coordinates help with large world positions, but they do not replace a domain-level astronomical coordinate model or solve every scale transition.

## Required model

Use hierarchical coordinate frames and explicit units.

Suggested frame hierarchy:
- Universe / catalog frame
- Galaxy frame
- Star-system barycentric frame
- Body-centered inertial frame
- Body-fixed frame
- Local surface / player frame
- Camera-relative render frame

Each object has a parent frame, stable ID, and transform/state relative to that frame. Use double-precision numeric types for domain positions and calculations. Use Unreal-native transforms only after conversion into a bounded local rendering region.

## Rendering strategy

- Keep authoritative astronomical state in double precision.
- Select a focus frame (camera target, spacecraft, or selected object).
- Convert nearby objects into focus-relative coordinates.
- Maintain a local render origin and rebase when thresholds are crossed.
- Smooth camera transitions between scale bands.
- Use impostors/points/cluster representations at long range.
- Transition to full globe mesh, then terrain tiles, only near a body.
- Preserve object identity through every representation transition.

## Scale bands (tunable, not hardcoded physics)

1. Cosmic overview: galaxy/cluster symbols and volumetric effects.
2. Galactic neighborhood: star clusters and selected star points.
3. Stellar system: star and orbital paths; planets may be visually enlarged.
4. Planet approach: globe, atmosphere, rings, moons.
5. Near orbit: detailed globe, local lighting, spacecraft.
6. Surface: terrain tiles, local physics, landing and traversal.

Visual size and distance may be exaggerated for readability, but the UI must disclose when scale is not to scale. Keep a `displayScalePolicy` separate from physical values.

## Precision and testing

- Define units in type names or metadata (`Meters`, `Kilometers`, `Seconds`, `Radians`).
- Avoid mixing degrees and radians.
- Avoid converting huge absolute coordinates to float.
- Use compensated/stable algorithms where appropriate.
- Test round-trip frame transforms at near, planetary, and interstellar scales.
- Test origin rebasing while camera and spacecraft move.
- Test that an object's stable ID and selection survive representation changes.

## Open design decision

Choose a concrete astronomical reference frame and time standard when importing real catalogs. Document epoch, coordinate frame, and time scale for each dataset. Do not assume every catalog uses the same frame or epoch.
