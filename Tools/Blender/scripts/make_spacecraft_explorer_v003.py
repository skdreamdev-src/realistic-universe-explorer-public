"""
A03 exploration vessel v003 (M14, ADR-033): a production-quality hull following the owner's design boards
(ADR-023): a long faceted wedge hull, framed cockpit canopy, swept wings with wingtip pods, twin engine
nacelles with nozzle bells and glow, a dorsal radiator fin, landing gear, at the boards' 28.5 m (X) x
18.2 m (Y) x 6.7 m (Z). Original design (no franchise resemblance).

Detail: recessed panel lines on every hull plate; two-tone paint (light upper hull, dark belly) with a
blue accent band; lit cabin windows; blue running lights; red/green/white navigation lights (port +Y,
starboard -Y); a segmented dorsal spine with deterministic greebles (seed 3); comms dish, antennas,
sensor dome, RCS thruster clusters. PBR textures (2048^2 atlas) are baked by rue_pbr.

Pivot: volume centroid. Up +Z, nose +X. Outputs SM_Spacecraft_Explorer_LOD0 (replacing v002; one
material slot sampling the baked atlas) and SM_Spacecraft_Explorer_Collision. LOD1 is generated at 50 %
in Unreal on import. The manifest records the pad soles' depth below the pivot (the flight model's
landing clearance).
"""
import math
import os
import random
import sys

import bmesh
from mathutils import Matrix, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rue_assets_common as rue  # noqa: E402
import rue_pbr as pbr  # noqa: E402

SCRIPT = "make_spacecraft_explorer_v003.py"
VERSION = "3.0.0"
TARGET_DIMENSIONS_M = (28.5, 18.2, 6.7)
TEXTURE_SIZE = 2048
SOLE_Z = -3.35  # pad soles (before recentring)
TOP_Z = 3.35    # strobe on the fin tip

# Fuselage keyframes: (x, half width, top z, bottom z); the nose tip is a point.
HULL_KEYS = [
    (-11.8, 2.05, 1.15, -0.95),
    (-10.0, 2.35, 1.35, -1.05),
    (-6.0, 2.55, 1.55, -1.15),
    (-1.0, 2.60, 1.60, -1.20),
    (4.0, 2.40, 1.50, -1.15),
    (8.5, 1.90, 1.20, -1.00),
    (11.5, 1.25, 0.80, -0.80),
    (13.6, 0.60, 0.30, -0.45),
]
NOSE_TIP = (14.88, 0.0, -0.15)


def hull_at(x):
    """Interpolated (half width, top, bottom) at x (linear between the densified stations)."""
    stations = pbr.catmull_rom(HULL_KEYS, 3)
    for a, b in zip(stations, stations[1:]):
        if a[0] <= x <= b[0]:
            t = (x - a[0]) / (b[0] - a[0])
            return tuple(a[k] + (b[k] - a[k]) * t for k in (1, 2, 3))
    edge = stations[0] if x < stations[0][0] else stations[-1]
    return edge[1], edge[2], edge[3]


def profile(hw, zt, zb):
    """Closed cross-section (y, z): bottom centre, right side up to the ridge, left side back down (14 points)."""
    h = zt - zb
    right = [(0.55 * hw, zb), (0.93 * hw, zb + 0.17 * h), (hw, zb + 0.40 * h), (0.92 * hw, zb + 0.66 * h),
             (0.60 * hw, zt - 0.06 * h), (0.22 * hw, zt)]
    return [(0.0, zb)] + right + [(0.0, zt + 0.035 * h)] + [(-y, z) for (y, z) in reversed(right)]


def top_z(x, y):
    """Height of the upper hull surface at (x, y) for |y| <= 0.6 hw."""
    hw, zt, zb = hull_at(x)
    h = zt - zb
    a = abs(y)
    if a <= 0.22 * hw:
        return zt + 0.035 * h * (1.0 - a / (0.22 * hw))
    return zt - 0.06 * h * min(1.0, (a - 0.22 * hw) / (0.38 * hw))


def build_hull(builder):
    part = builder.part()
    stations = pbr.catmull_rom(HULL_KEYS, 3)
    sections = [[Vector((x, y, z)) for (y, z) in profile(hw, zt, zb)] for (x, hw, zt, zb) in stations]
    rows, caps = part.loft(sections, "paint", start_point=None, end_point=Vector(NOSE_TIP))
    dark, accent, window, frame = (builder.surface(s) for s in ("paint_dark", "accent", "emit_window", "metal_dark"))
    windows = []
    for s, ((x, _, _, _), next_station, row) in enumerate(zip(stations, stations[1:], rows)):
        xm = 0.5 * (x + next_station[0])
        for i, face in enumerate(row):
            if i in (0, 1, 12, 13):
                face.material_index = dark
            elif i in (2, 11) and -8.0 <= xm <= 6.0:
                face.material_index = accent
            elif i in (3, 10) and 4.6 <= xm <= 10.4 and s % 2 == 0:  # cabin windows on every other plate
                windows.append(face)
    seam = builder.surface("seam")
    hull_faces = [f for row in rows for f in row if f not in windows]
    pbr.panelize(part.bm, hull_faces, seam, width=0.028, depth=0.006, min_edge=0.3)
    pbr.window_inset(part.bm, windows, window, frame, thickness=0.2, depth=0.04)
    # Stern: a recessed engine plate (the stern cap is the first cap).
    metal_dark = builder.surface("metal_dark")
    pbr.inset_faces(part.bm, [caps[0]], 0.22, 0.35, metal_dark, inner_index=metal_dark)
    part.finish()
    # Auxiliary stern nozzle.
    aux = builder.part()
    aux.lathe([(-12.0, 0.42), (-12.55, 0.58), (-12.58, 0.53), (-12.05, 0.36)], "metal_dark", segments=32, closed_loop=True,
              origin=(0.0, 0.0, 0.1))
    aux.cylinder(0.34, 0.08, "emit_engine", segments=32, axis=(-1.0, 0.0, 0.0), origin=(-12.15, 0.0, 0.1))
    aux.finish()


def build_canopy(builder):
    keys = [(7.5, 0.70, 0.18), (8.7, 0.95, 0.55), (10.2, 0.82, 0.50), (11.35, 0.45, 0.12)]
    sections = []
    for x, cw_scale, ch in pbr.catmull_rom(keys, 2):
        hw, zt, zb = hull_at(x)
        cw = min(cw_scale, 0.55 * hw)
        z0 = zt - 0.02
        pts = [(cw, z0 - 0.3), (cw, z0), (0.78 * cw, z0 + 0.55 * ch), (0.32 * cw, z0 + ch), (-0.32 * cw, z0 + ch),
               (-0.78 * cw, z0 + 0.55 * ch), (-cw, z0), (-cw, z0 - 0.3)]
        sections.append([Vector((x, y, z)) for (y, z) in pts])
    part = builder.part()
    rows, caps = part.loft(sections, "paint")
    glass, frame = builder.surface("glass"), builder.surface("metal_dark")
    panes = [f for row in rows for i, f in enumerate(row) if i in (1, 2, 3, 4, 5)]
    pbr.window_inset(part.bm, panes, glass, frame, thickness=0.06, depth=0.015)
    part.finish()


def wing_profile(x_le, x_te, z, t):
    c = x_le - x_te
    upper = [(x_le - 0.12 * c, z + 0.48 * t), (x_le - 0.45 * c, z + 0.42 * t), (x_te + 0.10 * c, z + 0.25 * t)]
    lower = [(x_te + 0.10 * c, z - 0.22 * t), (x_le - 0.45 * c, z - 0.40 * t), (x_le - 0.12 * c, z - 0.48 * t)]
    return [(x_le, z)] + upper + [(x_te, z)] + lower


def build_wings(builder):
    keys = [(2.0, 1.0, -9.0, -0.45, 0.60), (5.5, -3.6, -9.6, -0.60, 0.38), (8.45, -7.0, -10.2, -0.72, 0.20)]
    span = pbr.catmull_rom(keys, 3)
    for side in (1.0, -1.0):
        part = builder.part()
        sections = [[Vector((x, side * y, z)) for (x, z) in wing_profile(x_le, x_te, zc, t)] for (y, x_le, x_te, zc, t) in span]
        rows, caps = part.loft(sections, "paint")
        dark, metal, radiator, seam = (builder.surface(s) for s in ("paint_dark", "metal", "radiator", "seam"))
        radiators = []
        for k, row in enumerate(rows):
            for i, face in enumerate(row):
                if i in (4, 5, 6):
                    face.material_index = dark          # underside
                elif i in (0, 7):
                    face.material_index = metal         # leading edge
                elif i == 2 and 2 <= k <= len(rows) - 2:
                    radiators.append(face)
        panel_faces = [f for row in rows for f in row if f not in radiators]
        pbr.panelize(part.bm, panel_faces, seam, width=0.025, depth=0.005, min_edge=0.3)
        pbr.window_inset(part.bm, radiators, radiator, seam, thickness=0.05, depth=0.01)
        part.finish()
        # Wingtip pod with the navigation light (port red on +Y, starboard green on -Y).
        pod = builder.part()
        pod_keys = [(-10.8, 0.20), (-10.4, 0.33), (-7.3, 0.34), (-6.6, 0.14)]
        pod_sections = []
        for x, r in pod_keys:
            pod_sections.append([Vector((x, side * 8.72 + r * math.cos(2 * math.pi * k / 12), -0.72 + r * math.sin(2 * math.pi * k / 12)))
                                 for k in range(12)])
        pod_rows, _ = pod.loft(pod_sections, "paint_dark", end_point=Vector((-6.25, side * 8.72, -0.72)))
        pod.finish()
        light = builder.part()
        light.lathe([(-0.12, 0.0), (-0.085, 0.085), (0.0, 0.12), (0.085, 0.085), (0.12, 0.0)], "emit_red" if side > 0 else "emit_green",
                    segments=16, axis=(0.0, side, 0.0), origin=(-8.2, side * 8.98, -0.72))
        light.finish()


def build_nacelles(builder):
    for side in (1.0, -1.0):
        origin = (0.0, side * 3.35, -0.15)
        body = builder.part()
        faces = body.lathe([(-11.3, 0.0), (-11.3, 0.95), (-10.8, 1.18), (-8.6, 1.24), (-6.2, 1.25), (-3.9, 1.21), (-3.0, 1.08), (-2.75, 0.92), (-2.75, 0.0)],
                           "paint", segments=32, origin=origin)
        body.finish()
        # Joint bands instead of per-facet seams (a smooth nacelle reads better than a striped one).
        for x0 in (-9.6, -7.0, -4.4):
            joint = builder.part()
            joint.lathe([(x0, 0.0), (x0, 1.262), (x0 + 0.06, 1.262), (x0 + 0.06, 0.0)], "seam", segments=32, origin=origin)
            joint.finish()
        intake = builder.part()
        intake.lathe([(-2.5, 0.0), (-2.5, 0.62), (-2.85, 0.93), (-3.05, 0.93), (-3.05, 0.0)], "metal_dark", segments=32, origin=origin)
        intake.finish()
        band = builder.part()
        band.lathe([(-11.5, 0.0), (-11.5, 1.02), (-10.95, 1.02), (-10.95, 0.0)], "metal", segments=32, origin=origin)
        band.finish()
        nozzle = builder.part()
        nozzle.lathe([(-11.2, 0.80), (-13.62, 1.12), (-13.62, 1.05), (-11.45, 0.66)], "metal_dark", segments=40, closed_loop=True, origin=origin)
        nozzle.finish()
        glow = builder.part()
        glow.lathe([(-11.98, 0.0), (-11.98, 0.70), (-11.86, 0.70), (-11.86, 0.0)], "emit_engine", segments=32, origin=origin)
        glow.finish()
        pylon = builder.part()
        pylon.box((6.2, 1.1, 0.55), "paint_dark", chamfer=0.06, matrix=Matrix.Translation((-6.6, side * 2.45, -0.2)))
        pylon.finish()


def build_fin(builder):
    keys = [(1.25, -4.8, -11.4, 0.30), (2.4, -8.3, -11.6, 0.22), (3.27, -10.3, -11.7, 0.14)]
    sections = []
    for z, x_le, x_te, t in pbr.catmull_rom(keys, 3):
        c = x_le - x_te
        pts = [(x_le, 0.0), (x_le - 0.2 * c, 0.5 * t), (x_te + 0.1 * c, 0.4 * t), (x_te, 0.0), (x_te + 0.1 * c, -0.4 * t), (x_le - 0.2 * c, -0.5 * t)]
        sections.append([Vector((x, y, z)) for (x, y) in pts])
    part = builder.part()
    rows, _ = part.loft(sections, "paint")
    metal, radiator, seam = (builder.surface(s) for s in ("metal", "radiator", "seam"))
    radiators = []
    for k, row in enumerate(rows):
        for i, face in enumerate(row):
            if i in (0, 5):
                face.material_index = metal
            elif i in (1, 4) and k < len(rows) - 1:
                radiators.append(face)
    pbr.window_inset(part.bm, radiators, radiator, seam, thickness=0.04, depth=0.008)
    part.finish()
    strobe = builder.part()
    strobe.lathe([(-0.08, 0.0), (-0.055, 0.055), (0.0, 0.08), (0.055, 0.055), (0.08, 0.0)], "emit_white", segments=16,
                 axis=(0.0, 0.0, 1.0), origin=(-11.0, 0.0, TOP_Z - 0.08))
    strobe.finish()


def build_details(builder):
    rng = random.Random(3)
    # Segmented dorsal spine.
    spine = builder.part()
    x = -4.5
    while x < 6.0:
        z = top_z(x + 0.65, 0.0)
        spine.box((1.38, 0.8, 0.24), "paint", chamfer=0.06, matrix=Matrix.Translation((x + 0.65, 0.0, z + 0.04)))
        x += 1.5
    spine.finish()
    # Greebles: vents, boxes and conduits on the upper hull either side of the spine.
    greebles = builder.part()
    count = 0
    while count < 30:
        gx = rng.uniform(-9.5, 6.5)
        hw, _, _ = hull_at(gx)
        gy = rng.choice((-1.0, 1.0)) * rng.uniform(0.32, 0.52) * hw
        sx, sy, sz = rng.uniform(0.3, 0.8), rng.uniform(0.15, 0.4), rng.uniform(0.04, 0.10)
        surface = rng.choice(("paint_dark", "metal", "paint_dark", "metal_dark"))
        greebles.box((sx, sy, sz), surface, chamfer=min(0.02, sz * 0.3), matrix=Matrix.Translation((gx, gy, top_z(gx, gy) + sz * 0.5 - 0.04)))
        count += 1
    greebles.finish()
    # Comms dish on a mast, tilted up and to port.
    dish = builder.part()
    base_z = top_z(-3.0, 0.0) + 0.2
    dish.cylinder(0.07, 0.4, "metal", segments=12, axis=(0.0, 0.0, 1.0), origin=(-3.0, 0.0, base_z))
    tilt = Matrix.Translation((-3.0, 0.0, base_z + 0.45)) @ Matrix.Rotation(math.radians(35.0), 4, "X")
    bowl = [(0.0, 0.08), (0.12, 0.35), (0.28, 0.62), (0.42, 0.82), (0.40, 0.86), (0.26, 0.66), (0.10, 0.38), (-0.02, 0.10)]
    dish_part = builder.part()
    dish_part.lathe(bowl, "paint", segments=32, closed_loop=True, axis=(0.0, 0.0, 1.0))
    dish_part.cylinder(0.025, 0.5, "metal", segments=8, axis=(0.0, 0.0, 1.0), origin=(0.0, 0.0, 0.05))
    dish_part.finish(matrix=tilt)
    dish.finish()
    # Whip antennas.
    antennas = builder.part()
    for side in (1.0, -1.0):
        z = top_z(-7.6, 0.45) - 0.02
        antennas.cylinder(0.03, 0.95, "metal", segments=8, axis=(0.0, 0.0, 1.0), origin=(-7.6, side * 0.45, z), radius2=0.012)
    antennas.finish()
    # Sensor dome under the nose.
    _, _, zb = hull_at(10.6)
    dome = builder.part()
    dome.lathe([(0.0, 0.42), (-0.16, 0.38), (-0.3, 0.26), (-0.38, 0.12), (-0.40, 0.0)], "glass", segments=24, axis=(0.0, 0.0, 1.0),
               origin=(10.6, 0.0, zb + 0.05))
    dome.finish()
    # RCS thruster clusters: a block with three nozzles (up, down, outboard).
    for x, up_offset in ((10.2, 0.15), (-10.4, 0.45)):
        hw, zt, zb = hull_at(x)
        z = zb + 0.42 * (zt - zb) + up_offset
        for side in (1.0, -1.0):
            y = side * (0.97 * hw)
            rcs = builder.part()
            rcs.box((0.46, 0.32, 0.46), "metal_dark", chamfer=0.03, matrix=Matrix.Translation((x, y, z)))
            for direction in ((0.0, 0.0, 1.0), (0.0, 0.0, -1.0), (0.0, side, 0.0)):
                d = Vector(direction)
                rcs.cylinder(0.05, 0.16, "metal", segments=12, axis=tuple(d), origin=tuple(Vector((x, y, z)) + d * 0.2), radius2=0.085)
            rcs.finish()
    # Blue running lights along the lower chine.
    lights = builder.part()
    x = -8.6
    while x <= 7.8:
        hw, zt, zb = hull_at(x)
        for side in (1.0, -1.0):
            lights.box((0.55, 0.06, 0.05), "emit_blue", matrix=Matrix.Translation((x, side * (0.93 * hw + 0.01), zb + 0.17 * (zt - zb))))
        x += 1.65
    lights.finish()


def build_gear(builder):
    legs = [((8.0, 1.15), (8.6, 1.95)), ((-6.8, 2.55), (-7.4, 3.95))]
    for (hx, hy), (fx, fy) in legs:
        for side in (1.0, -1.0):
            _, _, zb = hull_at(hx)
            hip = Vector((hx, side * hy, zb + 0.05))
            foot = Vector((fx, side * fy, SOLE_Z + 0.32))
            leg = foot - hip
            knee = hip + leg * 0.55
            part = builder.part()
            part.box((1.1, 0.7, 0.18), "metal_dark", chamfer=0.03, matrix=Matrix.Translation(tuple(hip + Vector((0.0, 0.0, 0.02)))))
            part.cylinder(0.17, (knee - hip).length + 0.1, "metal", segments=16, axis=tuple(leg.normalized()), origin=tuple(hip))
            part.cylinder(0.12, (foot - knee).length, "metal_dark", segments=16, axis=tuple(leg.normalized()), origin=tuple(knee))
            piston_offset = Vector((0.0, 0.0, 0.0)).cross(leg) + Vector((0.22 if hx > 0 else -0.22, 0.0, 0.0))
            part.cylinder(0.05, leg.length * 0.8, "metal", segments=10, axis=tuple(leg.normalized()), origin=tuple(hip + piston_offset))
            part.lathe([(-0.16, 0.0), (-0.11, 0.11), (0.0, 0.16), (0.11, 0.11), (0.16, 0.0)], "metal", segments=16, axis=(0.0, 0.0, 1.0),
                       origin=tuple(foot))
            part.lathe([(SOLE_Z, 0.0), (SOLE_Z, 0.55), (SOLE_Z + 0.09, 0.58), (SOLE_Z + 0.2, 0.42), (SOLE_Z + 0.2, 0.0)], "metal_dark",
                       segments=24, axis=(0.0, 0.0, 1.0), origin=(foot.x, foot.y, 0.0))
            part.finish()


def build_visual(name):
    builder = pbr.Builder()
    for build in (build_hull, build_canopy, build_wings, build_nacelles, build_fin, build_details, build_gear):
        build(builder)
    obj, centroid = pbr.build_object(name, builder, smooth_angle_deg=22.0, tone_seed=11)
    return obj, centroid, builder.surfaces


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
    asset = "SM_Spacecraft_Explorer_LOD0"
    visual, centroid, surfaces = build_visual(asset)
    clearance = -(SOLE_Z - centroid.z)
    pbr.unwrap(visual, margin=0.002)
    paths = rue.output_paths(args.project_root, asset)
    texture_dir = os.path.join(args.project_root, "Art", "Textures", asset)
    # Baked into the staging folder; the maps reach texture_dir only once validation has passed (fail fast).
    staged, stats = pbr.bake_textures(visual, TEXTURE_SIZE, pbr.staging_dir(args.project_root, asset), "T_Spacecraft_Explorer", ao_distance=1.2)
    pbr.plain_material(visual, "M_Spacecraft_Explorer")
    results = {asset: rue.validate(visual, closed=True, expected_material_slots=1, expected_dimensions_m=TARGET_DIMENSIONS_M, tolerance=0.02)}
    rue.finish(results)
    textures = pbr.commit_textures(staged, texture_dir)
    rue.export_glb([visual], paths["glb"])
    pbr.apply_baked_material(visual, "M_Spacecraft_Explorer_Baked", textures, emissive_strength=8.0)
    rue.save_blend(paths["blend"])
    if not args.no_preview:
        pbr.render_beauty(paths["preview"], [visual])
        pbr.render_beauty(paths["preview"].replace(".png", "_rear.png"), [visual], view_direction=(-1.0, 0.9, 0.35), sun_direction=(0.6, -0.7, -0.4))
        pbr.render_beauty(paths["preview"].replace(".png", "_close.png"), [visual], view_direction=(0.55, -1.0, 0.45), distance_factor=1.05,
                          sun_direction=(-0.3, 0.9, -0.5))
    relative = lambda p: os.path.relpath(p, args.project_root).replace("\\", "/")
    rue.write_manifest(paths, args.project_root, asset, SCRIPT, VERSION, results,
                       notes="v003: production hull after the design boards (28.5 x 18.2 x 6.7 m). Forward +X, up +Z, port +Y. Pivot = volume centroid. One material slot; PBR atlas baked by rue_pbr.",
                       extra={"closed": True, "lodRole": "LOD0", "lodPlan": "LOD1 auto-generated in Unreal at 50% triangles",
                              "pivotShiftM": [round(c, 4) for c in centroid], "noseDirection": "+X",
                              "landingClearanceM": round(clearance, 4),
                              "surfaces": surfaces, "pbrVersion": pbr.PBR_VERSION,
                              "textures": {key: {"path": relative(path), "sha256": rue.file_sha256(path)} for key, path in textures.items()},
                              "textureSize": TEXTURE_SIZE, "textureStats": stats, "emissiveStrength": 2.2,
                              "designSpec": {"lengthM": 28.5, "spanM": 18.2, "heightM": 6.7, "massT": 120, "maxSpeedC": 0.35,
                                             "source": "design boards (ADR-023)"}})
    rue.log(f"landing clearance (pivot to pad soles): {clearance:.4f} m")

    rue.reset_scene()
    reference, _, _ = build_visual("SM_Spacecraft_Explorer_Ref")
    collision = build_collision("SM_Spacecraft_Explorer_Collision", reference)
    rue.bpy.data.objects.remove(reference)
    collision_results = {"SM_Spacecraft_Explorer_Collision": rue.validate(collision, closed=True, expected_material_slots=1)}
    rue.finish(collision_results)
    cpaths = rue.output_paths(args.project_root, "SM_Spacecraft_Explorer_Collision")
    rue.save_blend(cpaths["blend"])
    rue.export_glb([collision], cpaths["glb"])
    rue.write_manifest(cpaths, args.project_root, "SM_Spacecraft_Explorer_Collision", SCRIPT, VERSION, collision_results,
                       notes="Axis-aligned box proxy around the v003 LOD0 visual (same pivot). For contact and picking, not rendering.",
                       extra={"closed": True, "lodRole": "Collision"})


main()
