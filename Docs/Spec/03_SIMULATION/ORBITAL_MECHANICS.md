# Orbital Mechanics Specification

## Initial model: Keplerian two-body propagation

Use an elliptic Keplerian orbit for the first stable implementation. Inputs should include:
- gravitational parameter `mu` (m^3/s^2) or parent mass with a documented gravitational constant
- semi-major axis `a` (m)
- eccentricity `e` (dimensionless, 0 <= e < 1 for ellipse)
- inclination `i` (rad)
- longitude of ascending node `Omega` (rad)
- argument of periapsis `omega` (rad)
- epoch / reference time
- mean anomaly at epoch `M0` (rad)

Solve Kepler's equation `M = E - e sin(E)` for eccentric anomaly `E`. Convert to orbital-plane position and velocity, then rotate into the selected inertial frame.

## Numerical requirements

- Use double precision.
- Normalize angles consistently.
- Use a bounded iterative solver (Newton-Raphson with safeguards or a robust alternative).
- Define convergence tolerance and maximum iterations.
- Handle circular and near-circular orbits safely.
- Reject invalid inputs; do not silently invent missing elements.
- Test periapsis, apoapsis, circular, inclined, and high-eccentricity cases.
- Validate units and reference epoch.

## Beyond the initial model

- Perturbations and multi-body effects are not part of the first orbit milestone.
- Add N-body integration only for selected bodies and bounded simulation regions.
- Consider adaptive timestep or symplectic integrators for long-term orbital stability.
- Do not use Unreal rigid-body physics as the authoritative solver for astronomical orbits.

## Presentation

- Orbit paths are visualization geometry derived from the same orbital elements.
- Time acceleration changes the simulation clock, not the physical units.
- If orbit paths are visually scaled or simplified, disclose that in debug/scientific UI.
