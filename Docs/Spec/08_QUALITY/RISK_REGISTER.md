# Risk Register

| Risk | Impact | Mitigation |
|---|---|---|
| Scope too large for one autonomous run | Very high | Milestone gates, vertical slices, status tracking |
| Coordinate precision loss | Very high | hierarchical double-precision domain model, camera-relative rendering, tests |
| Unreal API/version mismatch | High | inspect installed engine, verify headers/docs, compile often |
| Blender export mismatch | High | test asset and locked export preset before batch generation |
| Unreal Actor count explosion | Very high | instancing, clusters, data-only distant objects |
| Simulation tick cost | High | central scheduler, analytic propagation, update cadence |
| Scientific data inaccuracies | High | provenance, uncertainty, source validation |
| Dataset license violation | High | license review before import/redistribution |
| Procedural output non-determinism | Medium | seeds, generator versions, validation |
| Visual fidelity/performance conflict | High | LOD tiers, profiling, quality presets |
| AI agent overwrites user assets | High | generated folders, version control, approval gates |
| False completion claims | High | logs, test evidence, acceptance criteria |

## Decision log

Record significant decisions in `DECISIONS.md` using:
- date
- decision
- context
- alternatives
- consequences
- approval status
