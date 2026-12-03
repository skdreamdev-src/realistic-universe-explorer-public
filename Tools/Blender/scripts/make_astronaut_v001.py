"""
Astronaut in an EVA suit v001 (M14, ADR-033; design boards: "3D models & assets: astronaut"). Original
design: a generic extravehicular suit with no agency insignia, flags or names.

Proportions (metres): 1.90 m tall in the suit (helmet top), shoulders 0.66 m across, standing relaxed
with the arms slightly away from the body. Parts: boots, lower and upper legs with knee convolutes and
ankle/thigh bearings, a soft brief with a waist bearing, a hard upper torso with a chest display and
control module, shoulder bearings, arms with elbow convolutes, wrist disconnects and gloves (palm, four
fingers, thumb), a portable life-support backpack with vents and an antenna, and a helmet: clear bubble,
white visor assembly, gold sun visor, two helmet lights. Red identification stripes on the thighs.

Pivot: between the boot soles (z = 0 on the ground), facing +X, up +Z: placed on the ground beside the
landed ship by the spacecraft view. PBR textures (1024^2 atlas) baked by rue_pbr. One material slot.
"""
import math
import os
import sys

from mathutils import Matrix, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rue_assets_common as rue  # noqa: E402
import rue_pbr as pbr  # noqa: E402

SCRIPT = "make_astronaut_v001.py"
VERSION = "1.0.0"
TEXTURE_SIZE = 1024
HEIGHT = 1.90


def limb(builder, start, end, radii, surface, segments=20):
    """A tapered limb from start to end: radii are sampled evenly along it (lathe about the limb axis)."""
    start, end = Vector(start), Vector(end)
    axis = end - start
    length = axis.length
    profile = [(0.0, 0.0)] + [(length * i / (len(radii) - 1), r) for i, r in enumerate(radii)] + [(length, 0.0)]
    part = builder.part()
    part.lathe(profile, surface, segments=segments, axis=tuple(axis.normalized()), origin=tuple(start))
    part.finish()


def ring(builder, centre, axis, radius, width, thickness, surface, segments=24):
    """A bearing or convolute ring: a short thick annulus around an axis."""
    axis = Vector(axis).normalized()
    centre = Vector(centre)
    part = builder.part()
    part.lathe([(-width / 2, radius), (width / 2, radius), (width / 2, radius + thickness), (-width / 2, radius + thickness)], surface,
               segments=segments, closed_loop=True, axis=tuple(axis), origin=tuple(centre))
    part.finish()


def tube(builder, points, radius, surface, segments=10):
    """A hose along a polyline: circular sections oriented along the local tangent, capped at both ends."""
    points = [Vector(p) for p in points]
    sections = []
    for i, p in enumerate(points):
        tangent = (points[min(i + 1, len(points) - 1)] - points[max(i - 1, 0)]).normalized()
        helper = Vector((0.0, 0.0, 1.0)) if abs(tangent.z) < 0.9 else Vector((1.0, 0.0, 0.0))
        u = tangent.cross(helper).normalized()
        v = tangent.cross(u)
        sections.append([p + (u * math.cos(2 * math.pi * k / segments) + v * math.sin(2 * math.pi * k / segments)) * radius for k in range(segments)])
    part = builder.part()
    part.loft(sections, surface)
    part.finish()


def blob(builder, centre, radii, surface, segments=20, rings=12, matrix=None):
    """An ellipsoid (radii along x, y, z) as a lathe about Z, then scaled."""
    profile = [(-1.0, 0.0)] + [(-math.cos(math.pi * k / rings), math.sin(math.pi * k / rings)) for k in range(1, rings)] + [(1.0, 0.0)]
    part = builder.part()
    part.lathe(profile, surface, segments=segments, axis=(0.0, 0.0, 1.0))
    transform = Matrix.Translation(centre) @ Matrix.Diagonal((radii[0], radii[1], radii[2], 1.0))
    if matrix is not None:
        transform = matrix @ transform
    part.finish(matrix=transform)


def build_legs(builder):
    for side in (1.0, -1.0):
        y = side * 0.115
        # Boot: sole, upper and toe cap.
        boot = builder.part()
        boot.box((0.31, 0.13, 0.05), "paint_dark", chamfer=0.015, matrix=Matrix.Translation((0.03, y, 0.025)))
        boot.box((0.24, 0.125, 0.10), "suit_grey", chamfer=0.03, matrix=Matrix.Translation((0.0, y, 0.095)))
        boot.finish()
        blob(builder, (0.115, y, 0.07), (0.07, 0.062, 0.05), "suit_grey")
        ring(builder, (0.0, y, 0.15), (0, 0, 1), 0.07, 0.05, 0.012, "metal")        # ankle bearing
        limb(builder, (0.0, y, 0.15), (0.01, y, 0.49), (0.074, 0.08, 0.088, 0.09), "suit")
        for k in range(4):                                                         # knee convolutes
            ring(builder, (0.012, y, 0.49 + 0.022 * k), (0, 0, 1), 0.088, 0.016, 0.012, "suit")
        limb(builder, (0.012, y, 0.56), (0.0, y * 0.95, 0.90), (0.092, 0.1, 0.11, 0.118), "suit")
        ring(builder, (0.0, y * 0.95, 0.80), (0, 0, 1), 0.112, 0.07, 0.006, "accent_red")  # identification stripe
        ring(builder, (0.0, y * 0.95, 0.885), (0, 0, 1), 0.118, 0.035, 0.012, "metal")  # thigh bearing


def build_torso(builder):
    blob(builder, (0.0, 0.0, 0.95), (0.15, 0.21, 0.11), "suit")                  # brief
    ring(builder, (0.0, 0.0, 1.035), (0, 0, 1), 0.165, 0.05, 0.015, "metal")      # waist bearing
    sections = []
    for z, half_y, half_x in ((1.03, 0.175, 0.14), (1.12, 0.19, 0.15), (1.28, 0.225, 0.16), (1.40, 0.245, 0.155), (1.47, 0.20, 0.13), (1.51, 0.10, 0.09)):
        sections.append([Vector((half_x * math.cos(2 * math.pi * k / 20), half_y * math.sin(2 * math.pi * k / 20), z)) for k in range(20)])
    torso = builder.part()
    torso.loft(sections, "suit")
    torso.finish()
    # Chest display and control module, with knobs.
    dcm = builder.part()
    dcm.box((0.08, 0.22, 0.13), "suit_grey", chamfer=0.012, matrix=Matrix.Translation((0.175, 0.0, 1.30)))
    for y, z in ((-0.06, 1.33), (0.0, 1.33), (0.06, 1.33), (-0.05, 1.27), (0.05, 1.27)):
        dcm.cylinder(0.012, 0.025, "metal_dark", segments=10, axis=(1.0, 0.0, 0.0), origin=(0.214, y, z))
    dcm.box((0.004, 0.08, 0.035), "emit_white", matrix=Matrix.Translation((0.216, 0.0, 1.30)))
    dcm.finish()
    for side in (1.0, -1.0):
        tube(builder, [(0.19, side * 0.10, 1.25), (0.22, side * 0.17, 1.18), (0.17, side * 0.24, 1.12), (0.02, side * 0.255, 1.12),
                       (-0.14, side * 0.24, 1.17), (-0.18, side * 0.20, 1.22)], 0.014, "suit_grey", segments=10)
    ring(builder, (0.0, 0.0, 1.0), (0, 0, 1), 0.18, 0.02, 0.008, "suit_grey")  # waist tether strap
    # Portable life-support backpack.
    pack = builder.part()
    pack.box((0.21, 0.44, 0.52), "suit", chamfer=0.03, matrix=Matrix.Translation((-0.26, 0.0, 1.33)))
    pack.box((0.05, 0.30, 0.08), "suit_grey", chamfer=0.01, matrix=Matrix.Translation((-0.37, 0.0, 1.50)))
    for z in (1.18, 1.22, 1.26):
        pack.box((0.012, 0.26, 0.012), "paint_dark", matrix=Matrix.Translation((-0.371, 0.0, z)))
    pack.cylinder(0.006, 0.32, "metal", segments=6, axis=(0.0, 0.0, 1.0), origin=(-0.30, 0.17, 1.58))
    pack.finish()


def build_arms(builder):
    for side in (1.0, -1.0):
        shoulder = Vector((0.0, side * 0.255, 1.41))
        elbow = Vector((0.03, side * 0.31, 1.13))
        wrist = Vector((0.07, side * 0.33, 0.86))
        blob(builder, tuple(shoulder + Vector((0.0, side * 0.02, 0.0))), (0.095, 0.085, 0.095), "suit")
        upper = (elbow - shoulder).normalized()
        ring(builder, tuple(shoulder + upper * 0.09 + Vector((0.0, side * 0.01, 0.0))), tuple(upper), 0.08, 0.035, 0.013, "metal")  # shoulder bearing
        limb(builder, tuple(shoulder + Vector((0.0, side * 0.03, -0.04))), tuple(elbow), (0.086, 0.09, 0.084, 0.078), "suit")
        axis = (wrist - elbow).normalized()
        for k in range(3):                                                         # elbow convolutes
            ring(builder, tuple(elbow + axis * (0.015 * k)), tuple(axis), 0.074, 0.014, 0.01, "suit")
        limb(builder, tuple(elbow + axis * 0.03), tuple(wrist), (0.076, 0.07, 0.062), "suit")
        ring(builder, tuple(wrist), tuple(axis), 0.062, 0.035, 0.012, "metal")    # wrist disconnect
        # Glove: palm, four fingers and a thumb (slightly curled).
        hand = wrist + axis * 0.075
        blob(builder, tuple(hand), (0.045, 0.034, 0.055), "suit_grey", matrix=None)
        for k in range(4):
            knuckle = hand + Vector((0.035 - 0.022 * k, side * 0.012, -0.045))
            middle = knuckle + Vector((0.012, 0.0, -0.035))
            tip = middle + Vector((0.022, -side * 0.004, -0.018))
            tube(builder, [tuple(knuckle + Vector((0.0, 0.0, 0.01))), tuple(knuckle), tuple(middle), tuple(tip)], 0.0105, "suit_grey", segments=8)
        thumb_base = hand + Vector((0.03, -side * 0.025, -0.005))
        tube(builder, [tuple(thumb_base), tuple(thumb_base + Vector((0.03, -side * 0.012, -0.02))), tuple(thumb_base + Vector((0.045, -side * 0.006, -0.045)))],
             0.012, "suit_grey", segments=8)
        blob(builder, tuple(wrist + axis * 0.035), (0.068, 0.068, 0.04), "suit_grey")  # glove gauntlet


def build_helmet(builder):
    centre = Vector((0.02, 0.0, 1.70))
    ring(builder, (0.0, 0.0, 1.535), (0, 0, 1), 0.125, 0.05, 0.02, "metal")      # neck ring
    bubble = [(-0.16, 0.0)] + [(-0.16 * math.cos(math.pi * k / 12), 0.16 * math.sin(math.pi * k / 12)) for k in range(1, 12)] + [(0.16, 0.0)]
    part = builder.part()
    part.lathe(bubble, "glass", segments=24, axis=(0.0, 0.0, 1.0), origin=tuple(centre))
    part.finish()
    # Visor assembly shell over the back and top (a cap about -X), and the gold sun visor (a cap about +X).
    shell = [(0.20 * math.cos(math.radians(a)), 0.20 * math.sin(math.radians(a))) for a in range(0, 115, 10)]
    inner = [(0.185 * math.cos(math.radians(a)), 0.185 * math.sin(math.radians(a))) for a in range(110, -5, -10)]
    cap = builder.part()
    cap.lathe(shell + inner, "suit", segments=24, closed_loop=True, axis=(-1.0, 0.0, 0.15), origin=tuple(centre))
    cap.finish()
    visor_outer = [(0.192 * math.cos(math.radians(a)), 0.192 * math.sin(math.radians(a))) for a in range(0, 66, 6)]
    visor_inner = [(0.184 * math.cos(math.radians(a)), 0.184 * math.sin(math.radians(a))) for a in range(60, -6, -6)]
    visor = builder.part()
    visor.lathe(visor_outer + visor_inner, "visor_gold", segments=24, closed_loop=True, axis=(1.0, 0.0, -0.08), origin=tuple(centre))
    visor.finish()
    for side in (1.0, -1.0):                                                       # helmet lights
        light = builder.part()
        light.box((0.09, 0.035, 0.035), "suit_grey", chamfer=0.006, matrix=Matrix.Translation((0.03, side * 0.19, 1.75)))
        light.box((0.004, 0.025, 0.025), "emit_white", matrix=Matrix.Translation((0.077, side * 0.19, 1.75)))
        light.finish()


def build_visual(name):
    builder = pbr.Builder()
    for build in (build_legs, build_torso, build_arms, build_helmet):
        build(builder)
    obj, _ = pbr.build_object(name, builder, smooth_angle_deg=50.0, tone_seed=5)
    # Pivot between the soles: the ground.
    floor = min(v.co.z for v in obj.data.vertices)
    rue.recentre(obj.data, Vector((0.0, 0.0, floor)))
    return obj, builder.surfaces


def main():
    args = rue.parse_args()
    rue.reset_scene()
    asset = "SM_Astronaut_LOD0"
    visual, surfaces = build_visual(asset)
    pbr.unwrap(visual, margin=0.004)
    paths = rue.output_paths(args.project_root, asset)
    texture_dir = os.path.join(args.project_root, "Art", "Textures", asset)
    # Baked into the staging folder; the maps reach texture_dir only once validation has passed (fail fast).
    staged, stats = pbr.bake_textures(visual, TEXTURE_SIZE, pbr.staging_dir(args.project_root, asset), "T_Astronaut", ao_distance=0.08, ao_strength=0.7)
    pbr.plain_material(visual, "M_Astronaut")
    results = {asset: rue.validate(visual, closed=True, expected_material_slots=1)}
    height = results[asset]["dimensionsM"][2]
    results[asset]["checks"]["height190"] = abs(height - HEIGHT) < 0.04
    results[asset]["passed"] = all(results[asset]["checks"].values())
    rue.log(f"astronaut height {height:.3f} m")
    rue.finish(results)
    textures = pbr.commit_textures(staged, texture_dir)
    rue.export_glb([visual], paths["glb"])
    pbr.apply_baked_material(visual, "M_Astronaut_Baked", textures, emissive_strength=4.0)
    rue.save_blend(paths["blend"])
    if not args.no_preview:
        pbr.render_beauty(paths["preview"], [visual], view_direction=(1.0, -0.75, 0.2), distance_factor=3.6, resolution=(720, 960),
                          sun_direction=(-0.7, 0.6, -0.4), lens_mm=60.0)
        pbr.render_beauty(paths["preview"].replace(".png", "_helmet.png"), [visual], view_direction=(1.0, 0.35, 0.15), distance_factor=3.2,
                          resolution=(720, 720), sun_direction=(-0.6, -0.5, -0.5), lens_mm=85.0, target=(0.02, 0.0, 1.62), target_radius=0.3)
    relative = lambda p: os.path.relpath(p, args.project_root).replace("\\", "/")
    rue.write_manifest(paths, args.project_root, asset, SCRIPT, VERSION, results,
                       notes="Generic EVA-suited astronaut (no insignia), 1.90 m. Facing +X, up +Z, pivot between the soles (ground). One material slot; PBR atlas baked by rue_pbr.",
                       extra={"closed": True, "lodRole": "LOD0", "pivot": "soles (ground)", "heightM": HEIGHT, "surfaces": surfaces,
                              "pbrVersion": pbr.PBR_VERSION,
                              "textures": {key: {"path": relative(path), "sha256": rue.file_sha256(path)} for key, path in textures.items()},
                              "textureSize": TEXTURE_SIZE, "textureStats": stats, "emissiveStrength": 2.0})


main()
