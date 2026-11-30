# Prompt 01 — Core Foundation Vertical Slice

After the audit is reviewed and approved, implement only the foundation milestone.

Read:
- `01_PROJECT/PROJECT_VISION.md`
- `01_PROJECT/PRODUCT_REQUIREMENTS.md`
- `02_ARCHITECTURE/SYSTEM_ARCHITECTURE.md`
- `02_ARCHITECTURE/COORDINATES_AND_SCALE.md`
- `07_DATA/DATA_DICTIONARY.md`
- `08_QUALITY/TEST_PLAN.md`

Implement a minimal, compiling, testable foundation appropriate to the actual project and engine version:
1. Stable celestial object ID type.
2. Explicit-unit domain data structures.
3. Versioned catalog schema and validator.
4. Simulation clock with pause/rate/step behavior.
5. Coordinate frame abstraction and tested unit conversions.
6. Minimal Universe subsystem/service ownership.
7. Sample solar-system fixture loading (clearly labeled approximate).
8. Tests for IDs, validation, time, and coordinate conversions.
9. Minimal debug output showing current simulation time and selected object.

Do not yet build galaxy-scale rendering, full procedural planets, spacecraft physics, or advanced UI.

Requirements:
- Inspect before editing.
- Use actual installed Unreal APIs.
- Compile and run tests.
- Report exact commands and results.
- Update status and decision log.
- Stop if engine/toolchain blockers prevent a reliable build.
