"""
Pressurised surface rover v001 (M14, ADR-033; design boards: "3D models & assets: rover"). Original
design: six wheels, no agency markings.

About 3.9 m long, 2.6 m wide over the wheels, 2.9 m tall to the mast top. Parts: six wheels (tyres with
20 chevron tread blocks, metal hubs) on struts and side rocker beams; a chamfered chassis; a cabin lofted
along X with a sloped windscreen and side windows (framed glass), panel seams and a rear hatch; a roof
solar array of framed cells on posts; a camera mast with stereo lenses and a beacon; a dish antenna;
headlights; an accent band along the cabin.

Pivot: on the ground under the chassis centre (z = 0 at the tyre contact), facing +X, up +Z: placed
beside the landed ship by the spacecraft view. PBR textures (2048^2 atlas) baked by rue_pbr.
"""
import math
import os
import sys

from mathutils import Matrix, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rue_assets_common as rue  # noqa: E402
import rue_pbr as pbr  # noqa: E402

SCRIPT = "make_rover_v001.py"
VERSION = "1.0.0"
TEXTURE_SIZE = 2048
WHEEL_R, WHEEL_W = 0.42, 0.30
WHEEL_X = (-1.35, 0.0, 1.35)
WHEEL_Y = 1.15


def build_wheels(builder):
    for x in WHEEL_X:
        for side in (1.0, -1.0):
            centre = Vector((x, side * WHEEL_Y, WHEEL_R))
            tyre = builder.part()
            half = WHEEL_W / 2.0
            tyre.lathe([(-half, 0.26), (-half, 0.355), (-half + 0.03, 0.39), (half - 0.03, 0.39), (half, 0.355), (half, 0.26)], "paint_dark",
                       segments=32, closed_loop=True, axis=(0.0, 1.0, 0.0), origin=tuple(centre))
            tyre.finish()
            hub = builder.part()
            hub.lathe([(-0.13, 0.0), (-0.13, 0.265), (0.13, 0.265), (0.13, 0.0)], "metal", segments=24, axis=(0.0, 1.0, 0.0), origin=tuple(centre))
            hub.lathe([(side * 0.13, 0.0), (side * 0.13, 0.09), (side * 0.17, 0.07), (side * 0.17, 0.0)], "metal_dark", segments=16,
                      axis=(0.0, 1.0, 0.0), origin=tuple(centre))
            hub.finish()
            treads = builder.part()
            for k in range(20):
                angle = 2 * math.pi * k / 20
                for half_side in (-1.0, 1.0):
                    offset = Vector((math.cos(angle), 0.0, math.sin(angle))) * 0.395
                    rotation = Matrix.Rotation(-angle, 4, "Y") @ Matrix.Rotation(math.radians(18.0 * half_side), 4, "X")
                    position = centre + offset + Vector((0.0, half_side * 0.065, 0.0))
                    treads.box((0.035, 0.13, 0.07), "paint_dark", chamfer=0.006,
                               matrix=Matrix.Translation(tuple(position)) @ rotation @ Matrix.Rotation(math.radians(90.0), 4, "Y"))
            treads.finish()
            strut = builder.part()
            strut.box((0.12, 0.12, 0.42), "metal_dark", chamfer=0.015, matrix=Matrix.Translation((x, side * (WHEEL_Y - 0.25), WHEEL_R + 0.22)))
            strut.cylinder(0.05, 0.25, "metal", segments=12, axis=(0.0, -side, 0.0), origin=(x, side * (WHEEL_Y - 0.13), WHEEL_R))
            strut.finish()
    for side in (1.0, -1.0):
        rocker = builder.part()
        rocker.box((3.0, 0.14, 0.14), "metal_dark", chamfer=0.02, matrix=Matrix.Translation((0.0, side * (WHEEL_Y - 0.25), WHEEL_R + 0.45)))
        rocker.finish()


def build_chassis(builder):
    part = builder.part()
    part.box((3.7, 1.75, 0.32), "paint_dark", chamfer=0.05, matrix=Matrix.Translation((0.0, 0.0, 0.86)))
    part.finish()
    lights = builder.part()
    for side in (1.0, -1.0):
        lights.box((0.06, 0.24, 0.1), "metal_dark", chamfer=0.01, matrix=Matrix.Translation((1.86, side * 0.6, 0.86)))
        lights.box((0.01, 0.2, 0.07), "emit_white", matrix=Matrix.Translation((1.895, side * 0.6, 0.86)))
    lights.finish()


def cabin_profile(half_w, z0, z1):
    c = 0.18
    pts = [(half_w - c, z0), (half_w, z0 + c), (half_w, z1 - 0.3), (half_w - 0.12, z1 - 0.08), (half_w - 0.3, z1),
           (-(half_w - 0.3), z1), (-(half_w - 0.12), z1 - 0.08), (-half_w, z1 - 0.3), (-half_w, z0 + c), (-(half_w - c), z0)]
    return pts


def build_cabin(builder):
    keys = [(-1.72, 0.84, 2.0), (-1.2, 0.9, 2.05), (0.0, 0.9, 2.06), (0.9, 0.9, 2.04), (1.3, 0.86, 1.86), (1.62, 0.76, 1.42)]
    sections = []
    for x, half_w, top in keys:
        sections.append([Vector((x, y, z)) for (y, z) in cabin_profile(half_w, 1.0, top)])
    part = builder.part()
    rows, caps = part.loft(sections, "paint")
    glass, frame, seam, accent = (builder.surface(s) for s in ("glass", "metal_dark", "seam", "accent"))
    windows, panels = [], []
    for k, row in enumerate(rows):
        for i, face in enumerate(row):
            if k == 4 and i in (3, 4, 5):
                windows.append(face)                       # windscreen
            elif k in (2, 3) and i in (2, 6):
                windows.append(face)                       # side windows
            elif i in (1, 7):
                face.material_index = accent               # accent band on the lower sides
            else:
                panels.append(face)
    pbr.panelize(part.bm, panels, seam, width=0.02, depth=0.004, min_edge=0.25)
    pbr.window_inset(part.bm, windows, glass, frame, thickness=0.05, depth=0.01)
    hatch = caps[0]
    pbr.inset_faces(part.bm, [hatch], 0.12, 0.02, seam)
    part.finish()


def build_roof(builder):
    posts = builder.part()
    for x in (-1.0, 0.6):
        for y in (-0.55, 0.55):
            posts.cylinder(0.03, 0.14, "metal", segments=8, axis=(0.0, 0.0, 1.0), origin=(x, y, 2.04))
    posts.finish()
    panel = builder.part()
    pbr.grid_box(panel, (2.0, 1.4, 0.04), (8, 6, 0), "foil_silver", Matrix.Translation((-0.2, 0.0, 2.2)))
    cells = [f for f in panel.bm.faces if abs(f.calc_center_median().z - 2.22) < 0.005]
    pbr.window_inset(panel.bm, cells, builder.surface("solar"), builder.surface("foil_silver"), thickness=0.012, depth=0.002)
    panel.finish()


def build_mast(builder):
    mast = builder.part()
    mast.cylinder(0.05, 0.75, "metal", segments=12, axis=(0.0, 0.0, 1.0), origin=(1.05, 0.62, 1.9))
    mast.box((0.16, 0.32, 0.13), "paint_dark", chamfer=0.015, matrix=Matrix.Translation((1.07, 0.62, 2.7)))
    for y in (0.52, 0.72):
        mast.cylinder(0.035, 0.05, "glass", segments=16, axis=(1.0, 0.0, 0.0), origin=(1.15, y, 2.7))
    mast.lathe([(-0.045, 0.0), (0.0, 0.045), (0.045, 0.0)], "emit_white", segments=10, axis=(0.0, 0.0, 1.0), origin=(1.07, 0.62, 2.81))
    mast.finish()
    dish = builder.part()
    bowl = [(0.0, 0.05), (0.06, 0.18), (0.13, 0.30), (0.12, 0.32), (0.05, 0.2), (-0.01, 0.06)]
    dish.lathe(bowl, "paint", segments=24, closed_loop=True, axis=(0.0, 0.0, 1.0))
    dish.cylinder(0.02, 0.35, "metal", segments=8, axis=(0.0, 0.0, -1.0), origin=(0.0, 0.0, 0.02))
    dish.finish(matrix=Matrix.Translation((-1.45, -0.5, 2.45)) @ Matrix.Rotation(math.radians(25.0), 4, "Y"))


def build_visual(name):
    builder = pbr.Builder()
    for build in (build_wheels, build_chassis, build_cabin, build_roof, build_mast):
        build(builder)
    obj, _ = pbr.build_object(name, builder, smooth_angle_deg=30.0, tone_seed=19)
    floor = min(v.co.z for v in obj.data.vertices)
    coords = [v.co for v in obj.data.vertices]
    cx = (min(c.x for c in coords) + max(c.x for c in coords)) / 2.0
    cy = (min(c.y for c in coords) + max(c.y for c in coords)) / 2.0
    rue.recentre(obj.data, Vector((cx, cy, floor)))
    return obj, builder.surfaces


def main():
    args = rue.parse_args()
    rue.reset_scene()
    asset = "SM_Rover_LOD0"
    visual, surfaces = build_visual(asset)
    pbr.unwrap(visual, margin=0.003)
    paths = rue.output_paths(args.project_root, asset)
    texture_dir = os.path.join(args.project_root, "Art", "Textures", asset)
    # Baked into the staging folder; the maps reach texture_dir only once validation has passed (fail fast).
    staged, stats = pbr.bake_textures(visual, TEXTURE_SIZE, pbr.staging_dir(args.project_root, asset), "T_Rover", ao_distance=0.3, ao_strength=0.75)
    pbr.plain_material(visual, "M_Rover")
    results = {asset: rue.validate(visual, closed=True, expected_material_slots=1)}
    rue.finish(results)
    textures = pbr.commit_textures(staged, texture_dir)
    rue.export_glb([visual], paths["glb"])
    pbr.apply_baked_material(visual, "M_Rover_Baked", textures, emissive_strength=6.0)
    rue.save_blend(paths["blend"])
    if not args.no_preview:
        pbr.render_beauty(paths["preview"], [visual], view_direction=(1.0, -0.9, 0.45), distance_factor=2.2, sun_direction=(-0.6, 0.7, -0.45))
    relative = lambda p: os.path.relpath(p, args.project_root).replace("\\", "/")
    rue.write_manifest(paths, args.project_root, asset, SCRIPT, VERSION, results,
                       notes="Six-wheel pressurised rover (original design, no markings). Facing +X, up +Z, pivot on the ground under the chassis centre. One material slot; PBR atlas baked by rue_pbr.",
                       extra={"closed": True, "lodRole": "LOD0", "lodPlan": "LOD1 auto-generated in Unreal at 50% triangles", "pivot": "ground (tyre contact)",
                              "surfaces": surfaces, "pbrVersion": pbr.PBR_VERSION,
                              "textures": {key: {"path": relative(path), "sha256": rue.file_sha256(path)} for key, path in textures.items()},
                              "textureSize": TEXTURE_SIZE, "textureStats": stats, "emissiveStrength": 2.5})


main()
