"""
A07 orbital station v002 (M14, ADR-033): the fictional Tessera Station rebuilt at production detail.
Original design, not modelled on any real station.

Layout (X = hub axis, up +Z): a plated hub with a gold insulation-blanket midsection and docking ports
fore and aft (approach lights); a segmented habitat ring of 18 m radius around the hub (tube radius 2 m,
rows of lit windows, joint bands), joined by four spokes with conduits; an open lattice truss along +-Y at
x = -9 m (longerons, frames, diagonal braces) carrying four solar array wings of framed cells and two
radiators; a high-gain antenna; navigation lights (port red at +Y, starboard green at -Y) and white
strobes. The truss span is 76.9 m (as v001: the catalog's meanRadiusM is half of it). PBR textures are
baked by rue_pbr (2048^2 atlas). Pivot: volume centroid. Output SM_Space_Station_LOD0 (one material
slot); LOD1 is generated in Unreal on import.
"""
import math
import os
import sys

import bmesh
from mathutils import Matrix, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rue_assets_common as rue  # noqa: E402
import rue_pbr as pbr  # noqa: E402

SCRIPT = "make_space_station_v002.py"
VERSION = "2.0.0"
TEXTURE_SIZE = 2048
SPAN_Y = 76.9
TRUSS_X = -9.0
RING_R, TUBE_R = 18.0, 2.0


def build_hub(builder):
    stations = [(-14.2, 0.0), (-14.2, 0.95), (-13.9, 1.0), (-13.9, 1.25), (-12.0, 1.25), (-11.6, 1.9), (-11.4, 2.3)]
    x = -11.4
    while x < 11.4 - 1e-6:
        x = min(x + 1.425, 11.4)
        stations.append((x, 2.3))
    stations += [(11.6, 1.9), (12.0, 1.25), (13.9, 1.25), (13.9, 1.0), (14.2, 0.95), (14.2, 0.0)]
    part = builder.part()
    faces = part.lathe(stations, "paint", segments=24)
    gold, metal, seam = (builder.surface(s) for s in ("foil_gold", "metal", "seam"))
    panels = []
    for face in faces:
        c = face.calc_center_median()
        r = math.hypot(c.y, c.z)
        if abs(c.x) < 5.0 and r > 2.0:
            face.material_index = gold
        elif abs(c.x) > 11.5:
            face.material_index = metal
        elif r > 2.0 and len(face.verts) == 4:
            panels.append(face)
    pbr.panelize(part.bm, panels, seam, width=0.03, depth=0.006, min_edge=0.3)
    part.finish()
    # Docking rings and approach lights at both ends.
    for sign in (-1.0, 1.0):
        ring = builder.part()
        ring.lathe([(sign * 13.95, 1.25), (sign * 13.95, 1.42), (sign * 13.55, 1.42), (sign * 13.55, 1.25)], "metal_dark", segments=32, closed_loop=True)
        ring.finish()
        for k in range(4):
            angle = 2 * math.pi * k / 4 + math.pi / 4
            light = builder.part()
            light.lathe([(-0.07, 0.0), (0.0, 0.07), (0.07, 0.0)], "emit_white", segments=10, axis=(1.0, 0.0, 0.0),
                        origin=(sign * 14.18, 1.1 * math.cos(angle), 1.1 * math.sin(angle)))
            light.finish()


def build_ring(builder):
    profile = [(TUBE_R * math.cos(2 * math.pi * k / 16), RING_R + TUBE_R * math.sin(2 * math.pi * k / 16)) for k in range(16)]
    part = builder.part()
    segments = 96
    faces = part.lathe(profile, "paint", segments=segments, closed_loop=True)
    # lathe orders faces profile-pair-major: face index = pair * segments + k.
    band, window, frame, seam, dark = (builder.surface(s) for s in ("seam", "emit_window", "metal_dark", "seam", "paint_dark"))
    windows, panels = [], []
    for index, face in enumerate(faces):
        pair, k = divmod(index, segments)
        if k % 8 == 0:
            face.material_index = band     # module joints every 8 segments (about 9.4 m)
        elif pair in (15, 0, 7, 8) and k % 2 == 1:
            windows.append(face)          # fore (+X, pairs 15 and 0) and aft (pairs 7 and 8) faces carry the windows
        elif pair in (11, 12):
            face.material_index = dark    # inner (hub-facing) side
        else:
            panels.append(face)
    pbr.panelize(part.bm, panels, seam, width=0.03, depth=0.006, min_edge=0.3)
    pbr.window_inset(part.bm, windows, window, frame, thickness=0.18, depth=0.03)
    part.finish()


def build_spokes(builder):
    for k in range(4):
        angle = math.pi / 4 + k * math.pi / 2
        direction = Vector((0.0, math.cos(angle), math.sin(angle)))
        spoke = builder.part()
        spoke.cylinder(0.7, RING_R - TUBE_R + 0.3 - 2.0, "paint", segments=20, axis=tuple(direction), origin=tuple(direction * 2.0))
        for offset in (-0.95, 0.95):
            spoke.cylinder(0.14, RING_R - TUBE_R + 0.3 - 2.0, "metal", segments=10, axis=tuple(direction),
                           origin=tuple(direction * 2.0 + Vector((offset, 0.0, 0.0))))
        for t in (0.3, 0.65):
            spoke.cylinder(0.82, 0.35, "metal_dark", segments=20, axis=tuple(direction),
                           origin=tuple(direction * (2.0 + t * (RING_R - TUBE_R - 2.0))))
        spoke.finish()


def build_truss(builder):
    half = 0.7
    tip = SPAN_Y / 2.0 - 0.6
    for side in (1.0, -1.0):
        truss = builder.part()
        y0, y1 = 2.0, tip
        length = y1 - y0
        mid = side * (y0 + y1) / 2.0
        for dx in (-half, half):
            for dz in (-half, half):
                truss.box((0.14, length, 0.14), "metal", matrix=Matrix.Translation((TRUSS_X + dx, mid, dz)))
        bays = int(length / 2.0)
        for b in range(bays + 1):
            y = side * (y0 + b * length / bays)
            for (dx, dz, sx, sz) in ((0.0, half, 2 * half, 0.1), (0.0, -half, 2 * half, 0.1), (half, 0.0, 0.1, 2 * half), (-half, 0.0, 0.1, 2 * half)):
                truss.box((sx, 0.1, sz), "metal_dark", matrix=Matrix.Translation((TRUSS_X + dx, y, dz)))
            if b < bays:
                y_next = side * (y0 + (b + 1) * length / bays)
                for (ax, az, bx, bz) in ((-half, half, half, half), (-half, -half, half, -half), (half, -half, half, half), (-half, -half, -half, half)):
                    start = Vector((TRUSS_X + ax, y, az))
                    end = Vector((TRUSS_X + bx, y_next, bz))
                    d = end - start
                    truss.cylinder(0.045, d.length, "metal", segments=6, axis=tuple(d.normalized()), origin=tuple(start))
        truss.finish()
        # Navigation light at the truss tip (port red +Y, starboard green -Y).
        light = builder.part()
        light.lathe([(-0.15, 0.0), (-0.1, 0.1), (0.0, 0.15), (0.1, 0.1), (0.15, 0.0)], "emit_red" if side > 0 else "emit_green", segments=12,
                    axis=(0.0, side, 0.0), origin=(TRUSS_X, side * (tip + 0.45), 0.0))
        light.finish()


def build_arrays(builder):
    length_y, height_z = 15.2, 11.5
    y_centre = SPAN_Y / 2.0 - 0.6 - length_y / 2.0 - 0.3
    for side in (1.0, -1.0):
        for up in (1.0, -1.0):
            z_centre = up * (1.2 + height_z / 2.0)
            part = builder.part()
            pbr.grid_box(part, (0.05, length_y, height_z), (0, 15, 11), "foil_silver",
                     Matrix.Translation((TRUSS_X + 0.35, side * y_centre, z_centre)))
            solar, frame = builder.surface("solar"), builder.surface("foil_silver")
            front = [f for f in part.bm.faces if f.normal.x > 0.9 or (f.calc_center_median().x > TRUSS_X + 0.37)]
            front = [f for f in front if abs(f.calc_center_median().x - (TRUSS_X + 0.375)) < 0.01]
            pbr.window_inset(part.bm, front, solar, frame, thickness=0.035, depth=0.004)
            part.finish()
            mast = builder.part()
            mast.cylinder(0.09, height_z + 1.2, "metal", segments=10, axis=(0.0, 0.0, up), origin=(TRUSS_X + 0.35, side * y_centre, up * 0.6))
            mast.box((0.6, 1.4, 0.5), "foil_gold", chamfer=0.04, matrix=Matrix.Translation((TRUSS_X + 0.35, side * y_centre, up * 1.0)))
            mast.finish()


def build_radiators(builder):
    for side in (1.0, -1.0):
        part = builder.part()
        pbr.grid_box(part, (0.08, 8.0, 6.5), (0, 4, 3), "radiator", Matrix.Translation((TRUSS_X, side * 11.0, -4.6)))
        seam = builder.surface("seam")
        panels = [f for f in part.bm.faces if abs(abs(f.calc_center_median().x - TRUSS_X) - 0.04) < 0.005]
        pbr.window_inset(part.bm, panels, builder.surface("radiator"), seam, thickness=0.05, depth=0.004)
        part.finish()
        strut = builder.part()
        strut.cylinder(0.08, 1.4, "metal", segments=8, axis=(0.0, 0.0, -1.0), origin=(TRUSS_X, side * 11.0, -0.0))
        strut.finish()


def build_antenna(builder):
    mast = builder.part()
    mast.cylinder(0.12, 3.2, "metal", segments=12, axis=(0.0, 0.0, 1.0), origin=(8.0, 0.0, 2.2))
    mast.box((0.8, 0.8, 0.6), "paint_dark", chamfer=0.05, matrix=Matrix.Translation((8.0, 0.0, 5.4)))
    mast.finish()
    dish = builder.part()
    bowl = [(0.0, 0.1), (0.15, 0.5), (0.35, 0.9), (0.55, 1.2), (0.52, 1.25), (0.33, 0.95), (0.13, 0.55), (-0.02, 0.12)]
    dish.lathe(bowl, "paint", segments=32, closed_loop=True, axis=(0.0, 0.0, 1.0))
    dish.cylinder(0.03, 0.8, "metal", segments=8, axis=(0.0, 0.0, 1.0), origin=(0.0, 0.0, 0.05))
    dish.finish(matrix=Matrix.Translation((8.0, 0.0, 5.7)) @ Matrix.Rotation(math.radians(-30.0), 4, "Y"))


def build_visual(name):
    builder = pbr.Builder()
    for build in (build_hub, build_ring, build_spokes, build_truss, build_arrays, build_radiators, build_antenna):
        build(builder)
    obj, centroid = pbr.build_object(name, builder, smooth_angle_deg=22.0, tone_seed=23)
    return obj, centroid, builder.surfaces


def main():
    args = rue.parse_args()
    rue.reset_scene()
    asset = "SM_Space_Station_LOD0"
    visual, centroid, surfaces = build_visual(asset)
    pbr.unwrap(visual, margin=0.0015)
    paths = rue.output_paths(args.project_root, asset)
    texture_dir = os.path.join(args.project_root, "Art", "Textures", asset)
    # Baked into the staging folder; the maps reach texture_dir only once validation has passed (fail fast).
    staged, stats = pbr.bake_textures(visual, TEXTURE_SIZE, pbr.staging_dir(args.project_root, asset), "T_Space_Station", ao_distance=2.5)
    pbr.plain_material(visual, "M_Space_Station")
    results = {asset: rue.validate(visual, closed=True, expected_material_slots=1)}
    span = results[asset]["dimensionsM"][1]
    results[asset]["checks"]["spanMatchesCatalog"] = abs(span - SPAN_Y) < 0.05
    results[asset]["passed"] = all(results[asset]["checks"].values())
    rue.log(f"station span {span:.3f} m (catalog meanRadiusM = half of {SPAN_Y} m)")
    rue.finish(results)
    textures = pbr.commit_textures(staged, texture_dir)
    rue.export_glb([visual], paths["glb"])
    pbr.apply_baked_material(visual, "M_Space_Station_Baked", textures, emissive_strength=8.0)
    rue.save_blend(paths["blend"])
    if not args.no_preview:
        pbr.render_beauty(paths["preview"], [visual], view_direction=(1.0, -1.1, 0.6), distance_factor=1.9)
        pbr.render_beauty(paths["preview"].replace(".png", "_close.png"), [visual], view_direction=(0.9, -0.35, 0.25), distance_factor=0.55,
                          sun_direction=(-0.4, 0.8, -0.45))
    relative = lambda p: os.path.relpath(p, args.project_root).replace("\\", "/")
    rue.write_manifest(paths, args.project_root, asset, SCRIPT, VERSION, results,
                       notes="v002: production rebuild of the fictional Tessera Station (hub, habitat ring, spokes, lattice truss, solar arrays, radiators). Up +Z, hub along X. Pivot = volume centroid. One material slot; PBR atlas baked by rue_pbr.",
                       extra={"closed": True, "lodRole": "LOD0", "lodPlan": "LOD1 auto-generated in Unreal at 50% triangles",
                              "pivotShiftM": [round(c, 4) for c in centroid], "surfaces": surfaces, "pbrVersion": pbr.PBR_VERSION,
                              "textures": {key: {"path": relative(path), "sha256": rue.file_sha256(path)} for key, path in textures.items()},
                              "textureSize": TEXTURE_SIZE, "textureStats": stats, "emissiveStrength": 2.5, "spanM": SPAN_Y})


main()
