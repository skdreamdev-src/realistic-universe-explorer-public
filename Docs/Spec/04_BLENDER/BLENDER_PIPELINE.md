# Blender Modeling and Asset Pipeline

## Role of Blender

Blender authors bespoke meshes, UVs, procedural geometry, texture bakes, preview renders, and optional geometry-node systems. Runtime procedural generation that depends on player settings belongs in Unreal unless Blender-generated assets are deliberately baked and imported.

Claude Code may create and run Blender Python scripts in background mode if Blender is installed and the script is validated. It must not assume Blender Python is identical to system Python.

## Asset workflow

1. Read asset brief and naming convention.
2. Generate or edit a `.blend` file in a dedicated source-assets directory.
3. Apply transforms intentionally; preserve meaningful scale metadata.
4. Create UVs and material slots.
5. Check normals, topology, non-manifold geometry, and object origins.
6. Create a low/medium/high detail strategy where needed.
7. Export a test asset (FBX or glTF chosen per asset and verified in target UE version).
8. Import into a test Unreal content folder.
9. Verify scale, orientation, normals, materials, collision, and performance.
10. Record source `.blend`, export settings, script version, and asset license.

## Naming

- Mesh: `SM_<Category>_<Name>_<LOD>`
- Material: `M_<Category>_<Name>`
- Texture: `T_<Category>_<Name>_<Map>`
- Blender collection: `COL_<Category>_<Name>`
- Script: `make_<asset>_v001.py`

Examples:
- `SM_Planet_Saturn_LOD0`
- `SM_Spacecraft_Explorer_LOD1`
- `M_Planet_Rocky_Base`
- `T_Planet_Rocky_Normal`

## Scale and orientation

- Define a project-wide unit convention and document it.
- Unreal commonly uses centimeters; Blender scene units and export scale must be configured and verified.
- Establish forward/up axis conventions with a test cube and test spacecraft.
- Never rely on default exporter settings without a repeatable preset.
- Apply transforms where appropriate, but preserve object scale when it carries semantic meaning.
- Set origins intentionally (planet center, spacecraft pivot, landing gear contact, etc.).

## Materials and textures

- Use PBR maps where appropriate: Base Color, Normal, Roughness, Metallic, AO, Emissive.
- Avoid metallic values for non-metal surfaces.
- Use consistent color space settings: color maps as sRGB; data maps as linear/non-color.
- Planet maps may require equirectangular UVs; validate seam and pole behavior.
- Do not bake lighting into albedo unless the asset brief calls for it.
- Prefer procedural shaders for variation, but provide a runtime-compatible texture/material fallback.
- Production assets (M14, ADR-033; `Tools/Blender/scripts/rue_pbr.py`) bake their procedural surfaces into one atlas per asset: BaseColor, ORM (occlusion, roughness, metallic), Normal (OpenGL, flipped on import) and Emissive. Ambient occlusion is also multiplied into the base colour at 70–80 % strength: the space renderer has no sky light that would use an AO map. No direct lighting is baked.

## Automation

- Keep scripts deterministic.
- Write outputs to generated folders; never overwrite source art silently.
- Log Blender version, script version, output paths, and validation results.
- Run background Blender checks when possible.
- Keep a preview render and a simple asset manifest for each generated asset.
