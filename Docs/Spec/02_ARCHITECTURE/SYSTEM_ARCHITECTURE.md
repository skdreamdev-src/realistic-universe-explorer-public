# System Architecture

## Architectural principle

Keep five concerns separate:

1. **Catalog/domain data** — what an object is and its sourced properties.
2. **Simulation state** — where it is and how it moves at a given simulation time.
3. **Coordinate services** — conversions between hierarchical astronomical frames and local render frames.
4. **Presentation** — Unreal components, materials, meshes, instancing, LOD, camera.
5. **Interaction** — selection, navigation, search, UI, bookmarks.

Do not let a mesh or Actor become the source of astronomical truth.

## Suggested Unreal module layout

Use one game module initially; split into Unreal modules/plugins only when dependency boundaries and build time justify it.

```text
Source/UniverseExplorer/
  Core/
    UniverseSubsystem
    UniverseClockSubsystem
    UniverseSettings
    StableObjectId
  Astronomy/
    CelestialBodyData
    StarData
    PlanetData
    CoordinateFrame
    UnitConversions
  Catalog/
    CatalogProvider
    JsonCatalogProvider
    CatalogValidator
  Simulation/
    OrbitPropagator
    RotationModel
    GravityModel
    SimulationScheduler
  Rendering/
    CelestialRepresentation
    RenderOriginManager
    StarFieldRenderer
    PlanetRenderer
    LodPolicy
  Exploration/
    ExplorationPawn
    SpacecraftPawn
    NavigationController
    SelectionSubsystem
  UI/
    UniverseHud
    ObjectInspector
    SearchPanel
    TimeControls
  Procedural/
    GenerationProfile
    StarSystemGenerator
    GalaxyGenerator
  Save/
    ExplorationSaveGame
  Developer/
    DebugOverlay
```

Names are proposed. Validate Unreal naming, reflection macros, subsystem lifetimes, and module dependencies against the installed engine version.

## Ownership

- `UniverseSubsystem`: catalog access, active universe context, stable object lookup.
- `UniverseClockSubsystem`: authoritative simulation time and rate; emits update notifications.
- `CoordinateService`: frame definitions, transforms, unit conversion, camera-relative conversion.
- `CatalogProvider`: loading, schema versioning, provenance, validation.
- `SimulationScheduler`: updates only active/high-priority systems at controlled frequencies.
- `OrbitPropagator`: pure numerical orbital state calculation, independent of Actors.
- `RenderOriginManager`: maps current focus to local render coordinates; never mutates catalog truth.
- `RepresentationManager`: decides whether an object is a point, billboard, instanced mesh, full mesh, or surface scene.
- `ExplorationPawn`: player input and camera motion, not astronomical calculations.
- `SelectionSubsystem`: selected object identity and inspector state.

## Data flow

Catalog → validation → domain objects → simulation state at time T → coordinate conversion → representation/LOD → rendering.

Input → navigation/selection → object ID → catalog lookup → UI inspector.

Simulation time change → clock event → scheduler recalculates active states → render representations update.

## Unreal implementation guidance

- Prefer `UWorldSubsystem` / `UGameInstanceSubsystem` only where their lifecycle fits; do not create global mutable singletons without need.
- Use `USTRUCT` for reflected data that must be exposed to Unreal systems; pure C++ structs are suitable for numerical internals.
- Use Data Assets, Data Tables, JSON, or custom catalog files based on scale and update needs. Do not force millions of rows into one Data Table.
- Keep numerical algorithms in testable C++ units.
- Use Actors for active nearby representations, not every distant catalog entry.
- Use ISM/HISM or a GPU-driven strategy for dense star populations after profiling.
- Use asynchronous loading for large catalog/asset operations.
- Keep editor-only tools out of runtime modules.
