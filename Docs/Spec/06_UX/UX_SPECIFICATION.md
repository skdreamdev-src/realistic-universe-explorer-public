# UX and Interaction Specification

## Primary layout

- Main viewport: 3D universe view.
- Top bar: search, current location/object, simulation date.
- Left panel: hierarchy / bookmarks / discovery list (collapsible).
- Right panel: selected object inspector (collapsible).
- Bottom controls: time pause, step, rate, scale indicator.
- Context hints: navigation controls and selected-object actions.
- Developer overlay: optional diagnostics, coordinates, frame, LOD, FPS.

## Navigation

- Mouse wheel: zoom / travel speed adjustment based on context.
- Right mouse + drag: orbit camera around focus.
- WASD / configurable keys: local movement.
- Shift: temporary speed boost.
- F: focus selected object.
- Escape: close modal / clear context according to input priority.
- Input mapping must be configurable and gamepad-ready.

Do not finalize controls until a playable prototype is tested. Prevent accidental movement while interacting with UI.

## Object inspector

Show:
- object name and class
- stable ID
- parent system
- classification: observed / derived / approximate / procedural / fictional
- key properties with units
- source/provenance when available
- current simulation position and date where meaningful
- actions: focus, bookmark, show orbit, open system

## Search

Support exact name, aliases, and stable ID. Future fuzzy search may be added. Search results must distinguish duplicate names by parent system or ID.

## Time controls

Pause, resume, step, slower, faster, reset. Display current simulation date and rate multiplier. Clearly distinguish simulation time from local wall-clock time.

## Accessibility

- scalable text
- high-contrast mode
- color is never the only status indicator
- adjustable mouse sensitivity and movement speed
- remappable input where feasible
