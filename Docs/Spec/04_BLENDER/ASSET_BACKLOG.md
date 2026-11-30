# Blender Asset Backlog and Art Briefs

Priority order is illustrative; do not create all assets before the first playable vertical slice.

## A01 — Planet sphere base
Purpose: reusable globe mesh for rocky, icy, and gas-giant materials.
Requirements: clean UV sphere or justified high-quality topology; centered origin; configurable subdivisions; UV layout suitable for equirectangular textures; no unnecessary hidden geometry.
Deliverables: `.blend`, exported mesh, preview render, manifest, validation log.

## A02 — Saturn-like ring system
Purpose: ring mesh / annulus with UVs for opacity and color variation.
Requirements: centered pivot, radial UV layout, thin double-sided material strategy, no z-fighting with planet; ring tilt controlled by parent transform.

## A03 — Spacecraft exploration vessel
Purpose: player-visible exploration ship.
Requirements: readable silhouette at distance, separate engine/nozzle elements, landing gear or docking points if later needed, clean pivots, collision proxy, LOD plan, material slots, no copyrighted franchise resemblance.

## A04 — Asteroid
Purpose: instanced rocky body.
Requirements: low-poly and medium variants; origin at center of mass approximation; non-uniform silhouette; tileable material variation; collision proxy.

## A05 — Nebula volume proxy
Purpose: art-directed nebula visualization.
Requirements: layered mesh/cards or volume-compatible proxy; avoid expensive transparency overdraw; provide low-quality fallback.

## A06 — Planet surface test kit
Purpose: validate landing scale and terrain transitions.
Requirements: small terrain tile, rock cluster, crater decal/mesh, landing pad marker; performance-conscious collision.

## A07 — Space station / orbital marker
Purpose: scale reference and navigation target.
Requirements: modular geometry, clear scale cues, emissive navigation lights, simple collision.

## General acceptance

- Asset opens in the target Blender version.
- No missing linked resources.
- Correct origin, axes, units, normals, UVs and material slots.
- Export imports into target Unreal version at expected scale.
- Preview render exists.
- Asset manifest includes source and export versions.
- No unlicensed third-party assets.
