# Time, Gravity, Rotation, and Simulation Scheduling

## Simulation clock

One authoritative simulation clock stores:
- simulation epoch / date-time
- elapsed simulation seconds relative to epoch
- rate multiplier
- paused state
- supported minimum/maximum rate
- deterministic stepping mode for tests

Use double precision for elapsed simulation time. Distinguish wall-clock time from simulation time. UI controls: pause, resume, step, slower/faster, reset to scenario epoch.

## Scheduling

Do not tick every celestial object every frame. The scheduler should:
- update active nearby objects at an appropriate cadence
- update distant objects less frequently or analytically on demand
- recalculate object states when time changes or focus changes
- support deterministic fixed-step mode for tests
- avoid frame-rate-dependent physics

## Rotation

Store rotation period, axial tilt, prime meridian/reference orientation, and epoch. Implement a documented rotation model. Handle retrograde rotation and tidally locked bodies. Do not conflate sidereal and solar day.

## Gravity

Phase 1: calculate surface gravity and simple two-body effects from mass/radius where data exists.

Phase 2: approximate local spacecraft gravity using a selected dominant body.

Phase 3: optional N-body simulation for a limited set of bodies. Use a numerically appropriate integrator, bounded timestep, stability tests, and explicit limits.

Never imply a simplified model is a full general-relativistic or research-grade simulation.
