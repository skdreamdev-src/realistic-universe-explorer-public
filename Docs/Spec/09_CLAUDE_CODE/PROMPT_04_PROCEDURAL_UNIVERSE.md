# Prompt 04 — Procedural Universe Expansion

Proceed only after the solar-system slice and rendering/coordinate architecture are stable.

Implement procedural generation as deterministic data generation first, rendering second.

Scope:
- Versioned generation profiles.
- Explicit seed and generator version.
- Plausible star population parameters with clearly documented assumptions.
- Star-system generation with bounded, validated ranges.
- Planet classification and generation parameters.
- Hierarchical galaxy representation using clusters/regions rather than an Actor per star.
- Searchable stable IDs and parent relationships.
- Deterministic test fixtures.
- LOD/instancing prototype and performance benchmark.

Do not present generated systems as observed astronomical discoveries. Keep procedural and observed data visibly distinct. Do not attempt to generate the entire observable universe as individual runtime entities.
