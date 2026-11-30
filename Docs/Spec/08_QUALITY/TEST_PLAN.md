# Test and Quality Plan

## Test layers

1. Pure C++ unit tests: units, coordinate transforms, orbital solver, time conversions, IDs, schema validation.
2. Unreal automation tests: subsystem lifecycle, object selection, save/load, input state.
3. Content validation: asset import, naming, missing textures, scale, collision, LOD.
4. Blender tests: background script execution, deterministic outputs, object/mesh validation.
5. Runtime scenarios: solar-system view, focus transition, time acceleration, selection, search, save/load.
6. Performance profiles: frame time, memory, draw calls, actor counts, streaming stalls.

## Required numerical test cases

- Unit conversions: m ↔ km ↔ AU with known test constants.
- Coordinate transforms: origin, axis-aligned values, large offsets, round-trip tolerance.
- Kepler solver: circular orbit, moderate eccentricity, high eccentricity, invalid eccentricity.
- Time: paused clock, positive/negative rate if supported, large elapsed values, deterministic stepping.
- Rotation: prograde, retrograde, tidally locked.
- Serialization: preserve IDs, units, provenance, and schema version.
- Galaxy scale (M7, `RUE.Galaxy`): Hipparcos ICRS → Galactic rotation (pole, centre, published l/b of catalog objects), galactocentric frame (Sgr A* at the origin, the Sun at (−R0 cos θ, 0, z☉)), system ↔ galactocentric round trips from 1 km to 10 Mpc, deep-sky catalog validation and rejection, galaxy profile parsing, density normalisation and scale lengths, band coverage, cell determinism and ID round trips, Poisson statistics and the star budget, galaxy-star systems, integrated light, deep-sky imagery and orientation.
- Galaxy runtime (M7, `RUE.Runtime.GalaxyScenario`): galaxy map and back, a monotonic flight from Earth to Andromeda, save/load anchored to a deep-sky object, visiting a galaxy star without a camera jump, and seamless re-entry into the solar system.

## Runtime acceptance scenarios

- Launch into initial scene.
- Select Earth, inspect data, focus Earth.
- Zoom out to solar-system overview.
- Pause and accelerate time; verify orbit movement.
- Search for Mars and focus it.
- Save and reload exploration state.
- Switch between map and 3D view without losing selected object identity.
- Move between scale bands without visible coordinate jumps or catastrophic precision loss.

## Release gate

No release candidate until all P0 requirements pass, no known critical/high defects remain, target hardware and quality settings are documented, and a packaged build is tested.
