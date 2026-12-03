"""
Superseded by make_spacecraft_explorer_v003.py (M14, ADR-033), which writes the same SM_Spacecraft_Explorer
outputs: this blockout is kept for the record only, and running it replaces the production ship.

A03 exploration vessel blockout (ASSET_BACKLOG.md): original design, no franchise resemblance.

Layout along +X (forward): crew sphere at the nose, truss spine, twin propellant tanks, radiator
wings, comms dish on top, engine block with three nozzles at the rear, four landing legs with pads.
Pivot: volume centroid (centre-of-mass approximation, uniform density). Up: +Z.
Outputs SM_Spacecraft_Explorer_LOD0 (visual, 5 material slots) and SM_Spacecraft_Explorer_Collision
(single convex-ish box proxy). LOD plan: LOD1 generated at 50 % triangles in Unreal on import.
"""
import math
import os
import sys

import bmesh
from mathutils import Matrix, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rue_assets_common as rue  # noqa: E402

SCRIPT = "make_spacecraft_explorer_v001.py"
VERSION = "1.0.0"

HULL, RADIATOR, ENGINE, FOIL, LIGHTS = range(5)


def add_part(bm, geometry_op, material_index, matrix):
    """Creates a closed primitive in a temporary bmesh, transforms it and merges it into bm."""
    part = bmesh.new()
    part.loops.layers.uv.new("UVMap")
    geometry_op(part)
    bmesh.ops.transform(part, matrix=matrix, verts=part.verts)
    for face in part.faces:
        face.material_index = material_index
    mesh = rue.bpy.data.meshes.new("tmp_part")
    part.to_mesh(mesh)
    part.free()
    bm.from_mesh(mesh)
    rue.bpy.data.meshes.remove(mesh)


def box(size):
    return lambda b: bmesh.ops.create_cube(b, size=1.0, matrix=Matrix.Diagonal((*size, 1.0)), calc_uvs=True)


def cylinder(radius1, radius2, depth, segments=24):
    return lambda b: bmesh.ops.create_cone(b, cap_ends=True, cap_tris=False, segments=segments, radius1=radius1,
                                           radius2=radius2, depth=depth, calc_uvs=True)


def sphere(radius, segments=24, rings=12):
    return lambda b: bmesh.ops.create_uvsphere(b, u_segments=segments, v_segments=rings, radius=radius, calc_uvs=True)


def at(x, y, z, rotation=None):
    matrix = Matrix.Translation((x, y, z))
    return matrix @ rotation if rotation is not None else matrix


def build_visual(name):
    bm = bmesh.new()
    along_x = Matrix.Rotation(math.radians(90.0), 4, "Y")  # cylinder axis Z -> X
    # Crew module and spine.
    add_part(bm, sphere(1.7), HULL, at(10.5, 0.0, 0.0))
    add_part(bm, box((15.0, 0.7, 0.7)), HULL, at(2.0, 0.0, 0.0))
    # Twin propellant tanks wrapped in gold foil insulation.
    for side in (-1.0, 1.0):
        add_part(bm, cylinder(1.0, 1.0, 5.0), FOIL, at(1.5, 1.35 * side, 0.0, along_x))
        add_part(bm, sphere(1.0), FOIL, at(4.0, 1.35 * side, 0.0))
        add_part(bm, sphere(1.0), FOIL, at(-1.0, 1.35 * side, 0.0))
    # Radiator wings.
    for side in (-1.0, 1.0):
        add_part(bm, box((6.0, 3.4, 0.08)), RADIATOR, at(-0.5, 3.75 * side, 0.4))
        add_part(bm, box((0.4, 1.2, 0.3)), HULL, at(-0.5, 2.4 * side, 0.4))
    # Comms dish on a mast.
    add_part(bm, cylinder(0.12, 0.12, 1.6), HULL, at(6.5, 0.0, 1.1))
    add_part(bm, cylinder(0.15, 1.5, 0.5), HULL, at(6.5, 0.0, 2.1))
    # Engine block and three nozzles (rear, -X).
    add_part(bm, cylinder(1.5, 1.5, 2.4), ENGINE, at(-6.4, 0.0, 0.0, along_x))
    for k in range(3):
        angle = 2.0 * math.pi * k / 3.0 + math.pi / 2.0
        add_part(bm, cylinder(0.75, 0.3, 1.8), ENGINE, at(-8.5, 0.75 * math.cos(angle), 0.75 * math.sin(angle),
                                                           Matrix.Rotation(math.radians(-90.0), 4, "Y")))
    # Landing legs and pads.
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            foot = Vector((-4.0 + 2.6 * sx, 2.4 * sy, -3.4))
            hip = Vector((-4.0 + 1.0 * sx, 1.0 * sy, -0.8))
            leg = foot - hip
            rotation = leg.to_track_quat("Z", "X").to_matrix().to_4x4()
            mid = (foot + hip) / 2.0
            add_part(bm, cylinder(0.14, 0.14, leg.length), HULL, at(mid.x, mid.y, mid.z, rotation))
            add_part(bm, cylinder(0.55, 0.55, 0.14), ENGINE, at(foot.x, foot.y, foot.z - 0.07))
    # Navigation lights: port red, starboard green, top white.
    add_part(bm, sphere(0.14, 12, 6), LIGHTS, at(-0.5, -5.5, 0.45))
    add_part(bm, sphere(0.14, 12, 6), LIGHTS, at(-0.5, 5.5, 0.45))
    add_part(bm, sphere(0.14, 12, 6), LIGHTS, at(10.5, 0.0, 1.85))

    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    mesh = rue.mesh_from_bmesh(name, bm)
    rue.set_smooth(mesh, False)
    centroid = rue.volume_centroid(mesh)
    rue.recentre(mesh, centroid)
    obj = rue.link_object(name, mesh)
    for material in (
        rue.make_material("M_Spacecraft_Hull", (0.72, 0.73, 0.75), metallic=0.1, roughness=0.45),
        rue.make_material("M_Spacecraft_Radiator", (0.06, 0.07, 0.08), metallic=0.2, roughness=0.6),
        rue.make_material("M_Spacecraft_Engine", (0.32, 0.31, 0.30), metallic=1.0, roughness=0.35),
        rue.make_material("M_Spacecraft_Foil", (0.83, 0.62, 0.26), metallic=1.0, roughness=0.3),
        rue.make_material("M_Spacecraft_Lights", (1.0, 1.0, 1.0), emission_rgb=(1.0, 0.95, 0.85), emission_strength=8.0),
    ):
        obj.data.materials.append(material)
    return obj, centroid


def build_collision(name, visual):
    coords = [v.co for v in visual.data.vertices]
    minimum = Vector((min(c.x for c in coords), min(c.y for c in coords), min(c.z for c in coords)))
    maximum = Vector((max(c.x for c in coords), max(c.y for c in coords), max(c.z for c in coords)))
    bm = bmesh.new()
    bm.loops.layers.uv.new("UVMap")
    size = maximum - minimum
    bmesh.ops.create_cube(bm, size=1.0, matrix=Matrix.Translation((minimum + maximum) / 2.0) @ Matrix.Diagonal((*size, 1.0)), calc_uvs=True)
    mesh = rue.mesh_from_bmesh(name, bm)
    obj = rue.link_object(name, mesh)
    obj.data.materials.append(rue.make_material("M_Spacecraft_Collision", (1.0, 0.0, 1.0)))
    return obj


def main():
    args = rue.parse_args()
    rue.reset_scene()
    visual, centroid = build_visual("SM_Spacecraft_Explorer_LOD0")
    results = {"SM_Spacecraft_Explorer_LOD0": rue.validate(visual, closed=True, expected_material_slots=5)}
    rue.finish(results)
    dims = results["SM_Spacecraft_Explorer_LOD0"]["dimensionsM"]
    if not (20.0 <= dims[0] <= 30.0 and dims[0] > dims[1]):
        raise SystemExit(f"RUE spacecraft must be 20-30 m long along +X and longer than its span: {dims}")
    paths = rue.output_paths(args.project_root, "SM_Spacecraft_Explorer_LOD0")
    rue.save_blend(paths["blend"])
    rue.export_glb([visual], paths["glb"])
    if not args.no_preview:
        rue.render_preview(paths["preview"], [visual])
    rue.write_manifest(paths, args.project_root, "SM_Spacecraft_Explorer_LOD0", SCRIPT, VERSION, results,
                       notes="Original blockout. Forward +X (crew sphere), engines at -X, up +Z. Pivot = volume centroid.",
                       extra={"closed": True, "lodRole": "LOD0", "lodPlan": "LOD1 auto-generated in Unreal at 50% triangles",
                              "pivotShiftM": [round(c, 4) for c in centroid], "noseDirection": "+X"})

    rue.reset_scene()
    visual, _ = build_visual("SM_Spacecraft_Explorer_Ref")
    collision = build_collision("SM_Spacecraft_Explorer_Collision", visual)
    rue.bpy.data.objects.remove(visual)
    collision_results = {"SM_Spacecraft_Explorer_Collision": rue.validate(collision, closed=True, expected_material_slots=1)}
    rue.finish(collision_results)
    paths = rue.output_paths(args.project_root, "SM_Spacecraft_Explorer_Collision")
    rue.save_blend(paths["blend"])
    rue.export_glb([collision], paths["glb"])
    rue.write_manifest(paths, args.project_root, "SM_Spacecraft_Explorer_Collision", SCRIPT, VERSION, collision_results,
                       notes="Axis-aligned box proxy around the LOD0 visual (same pivot). For contact and picking, not rendering.",
                       extra={"closed": True, "lodRole": "Collision"})


main()
