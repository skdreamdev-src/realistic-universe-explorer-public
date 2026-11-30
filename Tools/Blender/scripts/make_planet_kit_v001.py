"""
A01 planet sphere + A02 ring annulus (ASSET_BACKLOG.md).

SM_Planet_Sphere_LOD0/LOD1: UV sphere, radius 0.5 m (= 50 uu, the size convention ARueSystemView
scales from), centred origin, +Z = body pole, equirectangular UVs, smooth shading.
SM_Planet_Ring_LOD0: flat annulus, outer radius 0.5 m, inner radius 0.25 m, normal +Z, planar UVs
identical to a 1 m square (so M_RueRing's radial-from-UV-centre band function applies unchanged).
Each asset is built in a fresh scene so every .blend holds exactly one asset.
"""
import math
import os
import sys

import bmesh

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rue_assets_common as rue  # noqa: E402

SCRIPT = "make_planet_kit_v001.py"
VERSION = "1.1.0"


def build_sphere(name, segments, rings):
    bm = bmesh.new()
    bm.loops.layers.uv.new("UVMap")  # calc_uvs writes into the existing UV layer
    bmesh.ops.create_uvsphere(bm, u_segments=segments, v_segments=rings, radius=0.5, calc_uvs=True)
    mesh = rue.mesh_from_bmesh(name, bm)
    rue.set_smooth(mesh)
    obj = rue.link_object(name, mesh)
    obj.data.materials.append(rue.make_material("M_Planet_Base", (0.5, 0.5, 0.5), roughness=0.8))
    return obj


def build_ring(name, inner=0.25, outer=0.5, segments=256):
    bm = bmesh.new()
    uv_layer = bm.loops.layers.uv.new("UVMap")
    inner_verts, outer_verts = [], []
    for index in range(segments):
        angle = 2.0 * math.pi * index / segments
        c, s = math.cos(angle), math.sin(angle)
        inner_verts.append(bm.verts.new((inner * c, inner * s, 0.0)))
        outer_verts.append(bm.verts.new((outer * c, outer * s, 0.0)))
    for index in range(segments):
        nxt = (index + 1) % segments
        face = bm.faces.new((inner_verts[index], outer_verts[index], outer_verts[nxt], inner_verts[nxt]))
        for loop in face.loops:
            x, y, _ = loop.vert.co
            loop[uv_layer].uv = (x + 0.5, y + 0.5)  # same mapping as a 1 m square plane
    bm.normal_update()
    for face in bm.faces:
        if face.normal.z < 0.0:
            face.normal_flip()
    mesh = rue.mesh_from_bmesh(name, bm)
    obj = rue.link_object(name, mesh)
    obj.data.materials.append(rue.make_material("M_Planet_Ring", (0.85, 0.78, 0.62), roughness=0.9))
    return obj


ASSETS = [
    ("SM_Planet_Sphere_LOD0", lambda: build_sphere("SM_Planet_Sphere_LOD0", 128, 64), True, (1.0, 1.0, 1.0),
     "Radius 0.5 m = 50 uu. +Z is the pole. Equirectangular UVs. LOD0: 128 x 64 segments."),
    ("SM_Planet_Sphere_LOD1", lambda: build_sphere("SM_Planet_Sphere_LOD1", 48, 24), True, (1.0, 1.0, 1.0),
     "Radius 0.5 m = 50 uu. LOD1: 48 x 24 segments, used when the body covers few pixels."),
    ("SM_Planet_Ring_LOD0", lambda: build_ring("SM_Planet_Ring_LOD0"), False, (1.0, 1.0, 0.0),
     "Annulus 0.25-0.5 m in the XY plane, normal +Z, planar UVs over a 1 m square; scaled so 0.5 m = outer ring radius."),
]


def main():
    args = rue.parse_args()
    for asset_name, builder, closed, dims, notes in ASSETS:
        rue.reset_scene()
        obj = builder()
        results = {asset_name: rue.validate(obj, closed=closed, expected_material_slots=1, expected_dimensions_m=dims)}
        rue.finish(results)  # fail fast: never save or export an invalid asset
        paths = rue.output_paths(args.project_root, asset_name)
        rue.save_blend(paths["blend"])
        rue.export_glb([obj], paths["glb"])
        if not args.no_preview:
            rue.render_preview(paths["preview"], [obj])
        rue.write_manifest(paths, args.project_root, asset_name, SCRIPT, VERSION, results, notes,
                           extra={"closed": closed, "lodRole": asset_name.rsplit("_", 1)[1]})


main()
