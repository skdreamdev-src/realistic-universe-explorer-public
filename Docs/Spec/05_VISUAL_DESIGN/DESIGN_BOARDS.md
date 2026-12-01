# Design boards: traceability

Received 2026-11-30 from the project owner as "detailed design files to complete this project". The boards are kept unmodified in the repository root:

| File | Content |
|---|---|
| `Realistic Universe Explorer Design Package.png` | Complete design package: galaxies, nebulae, solar system, planets, environments, spacecraft, assets, materials, effects, UI/UX, HUD, data panels, simulation settings, technical design, architecture, roadmap |
| `Explorateur d'univers réaliste _ dossier de conception futuriste.png` | Specification overview: feature pillars, key features, technical highlights, package contents, vision, 6-step timeline |
| `Realistic Universe Explorer Showcase.png` | Showcase: galaxies and nebulae, solar-system simulation, planets and moons with data cards, environments, spacecraft (free flight, landing, navigation), assets, materials, UI, data panels, galaxy types, landscapes, advanced simulation, roadmap |

## How the boards are read (ADR-023)

- **Concept art, not data.** The boards set the target experience, composition and feature scope. Scientific values shown in the app always come from sourced data or documented generators. Example: the Jupiter card's "Avg Temp −110 °C" becomes a sourced field, never a value copied from the image.
- **The spec still decides when they conflict.** The boards show spectacle effects and fantasy landscapes. The "Realistic" product pillar (PROJECT_VISION.md) and the scientific data policy take precedence: anything not grounded in data is labelled `procedural` or `fictional` in the UI.
- **Trademarks:** the boards carry the Unreal Engine logo. The application does not reproduce third-party logos in its UI.

## Traceability

Status: **Done** (implemented and tested), **Planned** (milestone), **Stretch** (beyond the first release, see the PROJECT_VISION.md tiers), **Out** (conflicts with the realism pillar or the scope).

| Board element | Status | Where / plan |
|---|---|---|
| Solar-system simulation (Sun, 8 planets, Moon, orbits, rotation) | Done | M2 (JPL/NAIF data, Horizons-validated) |
| Planet detail: atmospheres, clouds, rings, shadows | Done | M4 (illustrative materials, disclosed) |
| Planets & moons data cards (radius, mass, gravity, orbital and rotation periods) | Done | Inspector (M2) |
| Data card "Avg Temp" | Done (M8) | Inspector row "Mean temperature" from the sourced `temperature` block (NSSDC fact sheet; Jupiter −110 °C at the 1-bar level, the Sun 5772 K effective), with classification and source (ADR-026) |
| Spacecraft: free flight, planetary landing, real-time navigation | Done | M5 (assisted flight, landing autopilot, map, bookmarks) |
| Spacecraft technical design (28.5 × 18.2 × 6.7 m, 120 t, crew 4–6, max 0.35 c) | Done (M9, M14) | Ship v003 (M14: production hull with panel seams, canopy, wings, nacelles, landing gear and baked PBR textures, ADR-033) at exactly these dimensions (Blender-validated); assisted-flight cap 0.35 c; a ship panel shows size, mass and crew (design figures) and the speed in c (ADR-028) |
| Procedural planets and star systems ("Planets & Moons: procedural generation") | Done | M6 (deterministic generator, profile, labels) |
| Galaxies & nebulae (Milky Way, Andromeda, Triangulum, Whirlpool, Sombrero; Orion, Carina, Ring, Crab) | Done (M7) | All nine board objects plus the Magellanic Clouds, NGC 6822, M87, the Pleiades and Omega Centauri, at SIMBAD positions and published distances (ADR-025). The Milky Way is a procedural star population from published structure; the others are illustrative particle imagery inside their sourced size and orientation |
| Galaxy types (spiral, elliptical, irregular, star cluster) | Done (M7) | Morphology models: barred spiral, spiral, lenticular, elliptical, irregular, emission / planetary nebula, supernova remnant, open and globular cluster (labelled illustrative) |
| Universe map / control panel / object info / planet view UI | Done | M2/M5 UI. M7 adds the galaxy map (N), a deep-sky list, galaxy inspectors and scale bands |
| Simulation settings: time scale | Done | Time controls (M1/M2) |
| Simulation settings: gravity mode | Done (M8) | "Gravity mode" button and `rue.Gravity`: Kepler ("Normal") or N-body; the rate line says which model is shown (ADR-026) |
| Simulation settings: display mode, quality level | Done (M9) | Settings panel (F10): Brightness = enhanced visibility or realistic; Quality Low / Medium / High (galaxy budgets; measured FPS in ADR-028); window mode; text size, high contrast, sensitivity, speed, gravity mode |
| Orbital mechanics, time control | Done | M2 |
| Gravity simulation | Done (M8) | Sun, planets and the Moon integrated (Yoshida 4th order, post-Newtonian Sun); ≤ 1.5″ from JPL Horizons over ±50 years; energy, momentum, reversibility and determinism tests (RUE-018, ADR-026) |
| Atmospheric effects | Done (illustrative) | M4 shells. Scattering model is Stretch |
| 3D assets: planet models, asteroids, spaceship | Done | M3 Blender pipeline; M14 production rebuilds of the spaceship (v003) and the asteroid (v002) with baked PBR textures (ADR-033) |
| 3D assets: space station | Done (M8, M14) | `make_space_station_v002.py` (M14 production rebuild of the original design: lattice truss, cell-grid solar wings, lit habitat ring), "Tessera Station (fictional)" on an invented 600 km orbit, lit mesh in the system view (ADR-027) |
| 3D assets: astronaut, rover | Done (M14, models) | `make_astronaut_v001.py` (generic EVA suit, no insignia) and `make_rover_v001.py` (six-wheel pressurised rover), shown beside the landed ship (ADR-033). No on-foot or rover gameplay (static props) |
| Materials: rock, metal, ice, sand, water, clouds | Partly done | Procedural styles (M4). Real imagery (e.g. NASA public-domain maps) needs an asset download with licence implications: proposed for the owner's approval, not fetched (ADR-028) |
| Planetary environments / realistic landscapes / terrain | Stretch | Tier 3 surface terrain. M5 has a smooth near-surface patch; procedural relief is a candidate for M9 polish |
| Dynamic weather | Stretch | Clouds rotate with the body; no weather simulation |
| HUD & gameplay UI (cockpit view) | Stretch | Chase camera exists. A cockpit interior needs a new Blender asset |
| Visual effects (explosions, wormholes) | Out | No physical counterpart in scope. Real phenomena (e.g. a black-hole lensing impostor) only if data-backed |
| Spacecraft customization | Out (first release) | Not in PRODUCT_REQUIREMENTS |
| System architecture (Galaxy / Star / Planetary systems, Exploration, Physics, Rendering, UI, Database) | Done | Matches SYSTEM_ARCHITECTURE.md modules; the galaxy layer (frames, model, view) is M7 |
| Development roadmap (7 phases / 6 steps) | Mapped | Phases 1–7 → M1, M2, M3–M4, M5, M6–M7, M8, M9 |
| Technical highlights: UE5 C++, double precision, modular, scalable world, high-performance rendering | Done | Double-precision frames and scaled space (M1–M2). Scalable world: galactic frames, GPU-placed instanced sprites and brightness LOD (M7). Quality presets (M9) |
| Cross-platform support | Done (Windows) | Win64 Development package built and verified with all runtime scenarios in the packaged game; Shipping compiles. Other platforms are future targets (PROJECT_VISION.md) |
