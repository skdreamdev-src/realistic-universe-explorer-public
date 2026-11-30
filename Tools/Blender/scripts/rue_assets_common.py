"""
Shared helpers for the Realistic Universe Explorer Blender asset scripts (BLENDER_PIPELINE.md).

Conventions (locked; recorded in every manifest):
- Units: metric, 1 Blender unit = 1 m (scale_length 1.0).
- Axes: Blender +X forward, +Z up. Exported as glTF 2.0 (+Y up, metres), which Unreal's glTF
  importer maps to Unreal +X forward, +Z up, centimetres. Verified by Tools/Unreal/import_assets.py.
- Naming: SM_<Category>_<Name>_<LOD>, M_<Category>_<Name>, COL_<Category>_<Name>, make_<asset>_v###.py.
- Outputs: Art/Source/*.blend, Art/Exports/*.glb, Art/Previews/*.png, Art/Manifests/*.json.
  Generated content only: scripts overwrite their own outputs and nothing else.
"""
import argparse
import hashlib
import json
import math
import os
import sys

import bmesh
import bpy
from mathutils import Vector

COMMON_VERSION = "1.0.0"
GLTF_SETTINGS = {"export_format": "GLB", "use_selection": True, "export_apply": True, "export_yup": True}


def log(message):
    print("RUE " + message, flush=True)


def parse_args():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--project-root", required=True)
    parser.add_argument("--no-preview", action="store_true")
    return parser.parse_args(argv)


def output_paths(project_root, asset_name):
    art = os.path.join(project_root, "Art")
    paths = {
        "blend": os.path.join(art, "Source", asset_name + ".blend"),
        "glb": os.path.join(art, "Exports", asset_name + ".glb"),
        "preview": os.path.join(art, "Previews", asset_name + ".png"),
        "manifest": os.path.join(art, "Manifests", asset_name + ".json"),
    }
    for path in paths.values():
        os.makedirs(os.path.dirname(path), exist_ok=True)
    return paths


def reset_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.scale_length = 1.0
    scene.unit_settings.length_unit = "METERS"
    return scene


def make_material(name, base_rgb, metallic=0.0, roughness=0.5, emission_rgb=None, emission_strength=0.0):
    material = bpy.data.materials.new(name)
    if hasattr(material, "use_nodes"):
        try:
            material.use_nodes = True
        except AttributeError:
            pass  # always node-based in newer Blender versions
    bsdf = next(node for node in material.node_tree.nodes if node.type == "BSDF_PRINCIPLED")
    bsdf.inputs["Base Color"].default_value = (*base_rgb, 1.0)
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Roughness"].default_value = roughness
    if emission_rgb is not None:
        bsdf.inputs["Emission Color"].default_value = (*emission_rgb, 1.0)
        bsdf.inputs["Emission Strength"].default_value = emission_strength
    material.diffuse_color = (*base_rgb, 1.0)
    return material


def link_object(name, mesh):
    obj = bpy.data.objects.new(name, mesh)
    collection = bpy.data.collections.get("COL_" + name.replace("SM_", "").rsplit("_LOD", 1)[0])
    if collection is None:
        collection = bpy.data.collections.new("COL_" + name.replace("SM_", "").rsplit("_LOD", 1)[0])
        bpy.context.scene.collection.children.link(collection)
    collection.objects.link(obj)
    return obj


def mesh_from_bmesh(name, bm):
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    return mesh


def set_smooth(mesh, smooth=True):
    for polygon in mesh.polygons:
        polygon.use_smooth = smooth


def volume_centroid(mesh):
    """Centroid of a closed mesh (uniform density) from signed tetrahedra; centre-of-mass approximation."""
    total_volume = 0.0
    weighted = Vector((0.0, 0.0, 0.0))
    for polygon in mesh.polygons:
        verts = [mesh.vertices[i].co for i in polygon.vertices]
        for i in range(1, len(verts) - 1):
            a, b, c = verts[0], verts[i], verts[i + 1]
            volume = a.dot(b.cross(c)) / 6.0
            total_volume += volume
            weighted += (a + b + c) * (volume / 4.0)
    return weighted / total_volume if abs(total_volume) > 1e-12 else Vector((0.0, 0.0, 0.0))


def recentre(mesh, centre):
    for vertex in mesh.vertices:
        vertex.co -= centre


def validate(obj, closed, expected_material_slots, expected_dimensions_m=None, tolerance=0.02):
    """Mesh checks from ASSET_BACKLOG.md 'General acceptance'. Returns a result dict with 'passed'."""
    mesh = obj.data
    bm = bmesh.new()
    bm.from_mesh(mesh)
    non_manifold = sum(1 for e in bm.edges if not e.is_manifold and not e.is_boundary)
    boundary = sum(1 for e in bm.edges if e.is_boundary)
    loose_vertices = sum(1 for v in bm.verts if not v.link_edges)
    degenerate_faces = sum(1 for f in bm.faces if f.calc_area() < 1e-10)
    signed_volume = bm.calc_volume(signed=True) if closed else None
    bm.free()

    uv_ok = len(mesh.uv_layers) > 0
    uv_in_range = True
    if uv_ok:
        for loop_uv in mesh.uv_layers.active.data:
            u, v = loop_uv.uv
            if not (-1e-6 <= u <= 1 + 1e-6 and -1e-6 <= v <= 1 + 1e-6):
                uv_in_range = False
                break
    material_indices = {polygon.material_index for polygon in mesh.polygons}
    slots = len(obj.material_slots)
    coords = [v.co for v in mesh.vertices]
    minimum = Vector((min(c.x for c in coords), min(c.y for c in coords), min(c.z for c in coords)))
    maximum = Vector((max(c.x for c in coords), max(c.y for c in coords), max(c.z for c in coords)))
    dimensions = maximum - minimum
    triangles = sum(len(polygon.vertices) - 2 for polygon in mesh.polygons)

    checks = {
        "nonManifoldEdges": non_manifold == 0 if closed else True,
        "noBoundaryEdges": boundary == 0 if closed else True,
        "noLooseVertices": loose_vertices == 0,
        "noDegenerateFaces": degenerate_faces == 0,
        "outwardNormals": (signed_volume > 0.0) if closed else True,
        "hasUVs": uv_ok,
        "uvInUnitSquare": uv_in_range,
        "materialSlots": slots == expected_material_slots and max(material_indices) < slots,
        "transformsApplied": tuple(obj.location) == (0.0, 0.0, 0.0) and tuple(obj.scale) == (1.0, 1.0, 1.0)
                             and tuple(obj.rotation_euler) == (0.0, 0.0, 0.0),
    }
    if expected_dimensions_m is not None:
        checks["dimensions"] = all(abs(d - e) <= tolerance * max(e, 1e-3) for d, e in zip(dimensions, expected_dimensions_m))
    result = {
        "passed": all(checks.values()),
        "checks": checks,
        "nonManifoldEdges": non_manifold,
        "boundaryEdges": boundary,
        "looseVertices": loose_vertices,
        "degenerateFaces": degenerate_faces,
        "signedVolumeM3": signed_volume,
        "triangles": triangles,
        "materialSlots": slots,
        "dimensionsM": [round(d, 6) for d in dimensions],
        "boundsMinM": [round(c, 6) for c in minimum],
        "boundsMaxM": [round(c, 6) for c in maximum],
    }
    log(f"validate {obj.name}: {'PASS' if result['passed'] else 'FAIL'} "
        f"{ {k: v for k, v in checks.items() if not v} or 'all checks ok'} tris={triangles} dims={result['dimensionsM']}")
    return result


def export_glb(objects, path):
    bpy.ops.object.select_all(action="DESELECT")
    for obj in objects:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = objects[0]
    bpy.ops.export_scene.gltf(filepath=path, **GLTF_SETTINGS)
    log(f"exported {path}")


def save_blend(path):
    bpy.ops.wm.save_as_mainfile(filepath=path)
    log(f"saved {path}")


def render_preview(path, objects, resolution=(640, 480)):
    """Cycles on CPU (headless-safe). Dark navy background (ART_DIRECTION.md 'Deep Space')."""
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = 24
    scene.cycles.use_denoising = False
    scene.render.resolution_x, scene.render.resolution_y = resolution
    scene.render.image_settings.file_format = "PNG"

    world = bpy.data.worlds.new("RUE_PreviewWorld")
    scene.world = world
    try:
        world.use_nodes = True
    except AttributeError:
        pass
    background = next((n for n in world.node_tree.nodes if n.type == "BACKGROUND"), None) if world.node_tree else None
    if background:
        background.inputs[0].default_value = (0.0018, 0.003, 0.008, 1.0)
        background.inputs[1].default_value = 1.0

    points = [obj.matrix_world @ v.co for obj in objects for v in obj.data.vertices]
    centre = sum(points, Vector((0.0, 0.0, 0.0))) / len(points)
    radius = max((p - centre).length for p in points)

    camera = bpy.data.objects.new("RUE_PreviewCamera", bpy.data.cameras.new("RUE_PreviewCamera"))
    scene.collection.objects.link(camera)
    direction = Vector((1.0, -1.3, 0.75)).normalized()
    camera.location = centre + direction * radius * 3.0
    camera.rotation_euler = (centre - camera.location).to_track_quat("-Z", "Y").to_euler()
    camera.data.clip_end = radius * 20.0
    scene.camera = camera

    sun = bpy.data.objects.new("RUE_PreviewSun", bpy.data.lights.new("RUE_PreviewSun", "SUN"))
    sun.data.energy = 4.0
    # A sun light shines along its local -Z: aim it from the upper camera side towards the subject.
    sun.rotation_euler = Vector((-0.6, 0.9, -1.0)).to_track_quat("-Z", "Y").to_euler()
    scene.collection.objects.link(sun)

    scene.render.filepath = path
    bpy.ops.render.render(write_still=True)
    log(f"preview {path}")


def file_sha256(path):
    with open(path, "rb") as handle:
        return hashlib.sha256(handle.read()).hexdigest()


def write_manifest(paths, project_root, asset, script_name, script_version, results, notes, extra=None):
    relative = lambda p: os.path.relpath(p, project_root).replace("\\", "/")
    manifest = {
        "asset": asset,
        "script": "Tools/Blender/scripts/" + script_name,
        "scriptVersion": script_version,
        "commonVersion": COMMON_VERSION,
        "blenderVersion": bpy.app.version_string,
        "units": "metric; 1 Blender unit = 1 m",
        "axes": "Blender +X forward, +Z up -> glTF +Y up (metres) -> Unreal +X forward, +Z up (centimetres)",
        "exportFormat": "glTF 2.0 binary (.glb)",
        "exportSettings": GLTF_SETTINGS,
        "source": relative(paths["blend"]),
        "export": relative(paths["glb"]),
        "exportSha256": file_sha256(paths["glb"]),
        "preview": relative(paths["preview"]) if os.path.exists(paths["preview"]) else None,
        "license": "Original work generated by this project's script; no third-party assets.",
        "validation": results,
        "notes": notes,
    }
    if extra:
        manifest.update(extra)
    with open(paths["manifest"], "w", encoding="utf-8") as handle:
        json.dump(manifest, handle, indent=2)
    log(f"manifest {paths['manifest']} validation={'PASS' if all(r['passed'] for r in results.values()) else 'FAIL'}")
    return manifest


def finish(results):
    """Exit non-zero (via --python-exit-code) if any validation failed."""
    if not all(r["passed"] for r in results.values()):
        raise SystemExit("RUE validation failed")
