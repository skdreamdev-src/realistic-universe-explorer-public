"""
Superseded by make_spacecraft_explorer_v003.py (M14, ADR-033), which writes the same SM_Spacecraft_Explorer
outputs: this version is kept for the record only, and running it replaces the production ship.

A03 exploration vessel v002 (ASSET_BACKLOG.md; design boards, ADR-023): the v001 original design
resized to the boards' specification, 28.5 m long (X) x 18.2 m span (Y) x 6.7 m high (Z).
Parts are moved and resized, not stretched, so spheres stay round. 120 t and 0.35 c are design
figures for the UI and the flight cap; the mesh carries no mass.

Layout along +X (forward): crew sphere at the nose, truss spine, twin propellant tanks, radiator
wings, comms dish on top, engine block with three nozzles at the rear, four landing legs with pads.
Pivot: volume centroid. Up: +Z. Outputs SM_Spacecraft_Explorer_LOD0 (replacing v001; 5 material
slots) and SM_Spacecraft_Explorer_Collision. LOD1 is generated at 50 % in Unreal on import.
"""
import math
import os
import sys

import bmesh
from mathutils import Matrix, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rue_assets_common as rue  # noqa: E402

SCRIPT = "make_spacecraft_explorer_v002.py"
VERSION = "2.0.0"
TARGET_DIMENSIONS_M = (28.5, 18.2, 6.7)

HULL, RADIATOR, ENGINE, FOIL, LIGHTS = range(5)


def add_part(bm, geometry_op, material_index, matrix):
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
    along_x = Matrix.Rotation(math.radians(90.0), 4, "Y")
    # Crew module and spine: nose at x = +15.95 (sphere radius 2.15).
    add_part(bm, sphere(2.15, 32, 16), HULL, at(13.8, 0.0, 0.0))
    add_part(bm, box((20.6, 0.9, 0.9)), HULL, at(1.9, 0.0, 0.0))
    # Twin propellant tanks in gold foil.
    for side in (-1.0, 1.0):
        add_part(bm, cylinder(1.3, 1.3, 6.6), FOIL, at(1.8, 1.75 * side, 0.0, along_x))
        add_part(bm, sphere(1.3), FOIL, at(5.1, 1.75 * side, 0.0))
        add_part(bm, sphere(1.3), FOIL, at(-1.5, 1.75 * side, 0.0))
    # Radiator wings: span to +-8.98 m, the navigation lights reach +-9.1 m.
    for side in (-1.0, 1.0):
        add_part(bm, box((7.6, 5.4, 0.1)), RADIATOR, at(-0.6, 6.2 * side, 0.5))
        add_part(bm, box((0.5, 1.6, 0.36)), HULL, at(-0.6, 3.25 * side, 0.5))
    # Comms dish on a mast; the dish rim is the top of the ship.
    add_part(bm, cylinder(0.15, 0.15, 1.7), HULL, at(8.4, 0.0, 1.3))
    add_part(bm, cylinder(0.18, 1.9, 0.55), HULL, at(8.4, 0.0, 2.295))
    # Engine block and three nozzles (rear, -X): the nozzle exits are the stern at x = -13.05.
    add_part(bm, cylinder(1.9, 1.9, 3.0), ENGINE, at(-8.75, 0.0, 0.0, along_x))
    for k in range(3):
        angle = 2.0 * math.pi * k / 3.0 + math.pi / 2.0
        add_part(bm, cylinder(0.95, 0.38, 2.3), ENGINE, at(-11.4, 0.95 * math.cos(angle), 0.95 * math.sin(angle),
                                                           Matrix.Rotation(math.radians(-90.0), 4, "Y")))
    # Landing legs and pads; the pad soles are the bottom of the ship.
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            foot = Vector((-5.0 + 3.3 * sx, 3.1 * sy, -3.95))
            hip = Vector((-5.0 + 1.3 * sx, 1.3 * sy, -0.95))
            leg = foot - hip
            rotation = leg.to_track_quat("Z", "X").to_matrix().to_4x4()
            mid = (foot + hip) / 2.0
            add_part(bm, cylinder(0.18, 0.18, leg.length), HULL, at(mid.x, mid.y, mid.z, rotation))
            add_part(bm, cylinder(0.7, 0.7, 0.18), ENGINE, at(foot.x, foot.y, foot.z - 0.09))
    # Navigation lights: port red, starboard green, top white.
    add_part(bm, sphere(0.12, 12, 6), LIGHTS, at(-0.6, -8.98, 0.5))
    add_part(bm, sphere(0.12, 12, 6), LIGHTS, at(-0.6, 8.98, 0.5))
    add_part(bm, sphere(0.12, 12, 6), LIGHTS, at(13.8, 0.0, 2.2))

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
    results = {"SM_Spacecraft_Explorer_LOD0": rue.validate(visual, closed=True, expected_material_slots=5,
                                                           expected_dimensions_m=TARGET_DIMENSIONS_M, tolerance=0.02)}
    rue.finish(results)
    paths = rue.output_paths(args.project_root, "SM_Spacecraft_Explorer_LOD0")
    rue.save_blend(paths["blend"])
    rue.export_glb([visual], paths["glb"])
    if not args.no_preview:
        rue.render_preview(paths["preview"], [visual])
    rue.write_manifest(paths, args.project_root, "SM_Spacecraft_Explorer_LOD0", SCRIPT, VERSION, results,
                       notes="v002: the design boards' 28.5 x 18.2 x 6.7 m. Forward +X (crew sphere), engines at -X, up +Z. Pivot = volume centroid.",
                       extra={"closed": True, "lodRole": "LOD0", "lodPlan": "LOD1 auto-generated in Unreal at 50% triangles",
                              "pivotShiftM": [round(c, 4) for c in centroid], "noseDirection": "+X",
                              "designSpec": {"lengthM": 28.5, "spanM": 18.2, "heightM": 6.7, "massT": 120, "maxSpeedC": 0.35,
                                             "source": "design boards (ADR-023)"}})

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
                       notes="Axis-aligned box proxy around the v002 LOD0 visual (same pivot). For contact and picking, not rendering.",
                       extra={"closed": True, "lodRole": "Collision"})


main()
