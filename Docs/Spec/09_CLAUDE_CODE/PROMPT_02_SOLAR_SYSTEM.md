# Prompt 02 — Solar-System Playable Vertical Slice

Implement the first user-visible experience after the foundation passes.

Scope:
- Sun and eight planet representations from data.
- Keplerian orbit propagation using validated elements.
- Planet rotation using documented reference values where available.
- Orbit path visualization.
- Camera focus, zoom, selection, and object inspector.
- Simulation time controls.
- Clear scale indicator and visual-scale disclaimer.
- LOD strategy that avoids one heavyweight Actor per distant object.

Do not claim scientific accuracy beyond the input dataset. Add source/provenance labels and validation. Add numerical tests for orbit cases and a deterministic runtime scenario. Profile before optimizing. Do not create a full galaxy in this milestone.
