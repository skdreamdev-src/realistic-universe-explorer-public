"""
Superseded by make_space_station_v002.py (M14, ADR-033), which writes the same SM_Space_Station_LOD0
outputs: this M8 blockout is kept for the record only, and running it replaces the production station.

A04 orbital station (design board "3D assets: space station"; ASSET_BACKLOG.md): original design, a
fictional object. Not modelled on any real station.

Layout: a central hub along +X (docking nodes fore and aft), a habitat ring of radius 18 m around the
hub joined by four spokes, and a solar truss along +-Y at the aft end carrying four array wings and two
radiator panels. Overall about 34 m (X) x 76 m (Y) x 40 m (Z). Pivot: volume centroid. Up: +Z.
Outputs SM_Space_Station_LOD0 (visual, 6 material slots). LOD plan: LOD1 auto-generated in Unreal on import.
"""
import math
import os
import sys

import bmesh
from mathutils import Matrix, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rue_assets_common as rue  # noqa: E402

SCRIPT = "make_space_station_v001.py"
VERSION = "1.0.0"

HULL, PANEL, RADIATOR, TRUSS, FOIL, LIGHTS = range(6)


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


def torus(major_radius, minor_radius, major_segments=64, minor_segments=12):
    """Closed torus in the XY plane (axis +Z) with UVs in the unit square."""
    def build(b):
        uv = b.loops.layers.uv.active
        grid = []
        for i in range(major_segments):
            u = 2.0 * math.pi * i / major_segments
            ring = []
            for j in range(minor_segments):
                v = 2.0 * math.pi * j / minor_segments
                r = major_radius + minor_radius * math.cos(v)
                ring.append(b.verts.new((r * math.cos(u), r * math.sin(u), minor_radius * math.sin(v))))
            grid.append(ring)
        for i in range(major_segments):
            for j in range(minor_segments):
                a, c = grid[i][j], grid[(i + 1) % major_segments][j]
                d, e = grid[(i + 1) % major_segments][(j + 1) % minor_segments], grid[i][(j + 1) % minor_segments]
                face = b.faces.new((a, c, d, e))
                corners = ((i, j), (i + 1, j), (i + 1, j + 1), (i, j + 1))
                for loop, (ci, cj) in zip(face.loops, corners):
                    loop[uv].uv = (ci / major_segments, cj / minor_segments)
        bmesh.ops.recalc_face_normals(b, faces=b.faces)
    return build


def at(x, y, z, rotation=None):
    matrix = Matrix.Translation((x, y, z))
    return matrix @ rotation if rotation is not None else matrix


def build_visual(name):
    bm = bmesh.new()
    along_x = Matrix.Rotation(math.radians(90.0), 4, "Y")   # cylinder axis Z -> X
    along_y = Matrix.Rotation(math.radians(90.0), 4, "X")   # cylinder axis Z -> Y
    ring_plane = Matrix.Rotation(math.radians(90.0), 4, "Y")  # torus axis Z -> X (ring in the YZ plane)

    # Central hub with docking nodes and ports.
    add_part(bm, cylinder(2.6, 2.6, 22.0, 32), HULL, at(0.0, 0.0, 0.0, along_x))
    for x in (-12.0, 12.0):
        add_part(bm, sphere(3.0, 24, 12), HULL, at(x, 0.0, 0.0))
    add_part(bm, cylinder(1.1, 1.1, 2.5), HULL, at(16.0, 0.0, 0.0, along_x))   # forward docking port
    add_part(bm, cylinder(1.4, 1.1, 0.6), FOIL, at(17.4, 0.0, 0.0, along_x))
    for z in (-1.0, 1.0):                                                      # radial docking ports
        add_part(bm, cylinder(1.0, 1.0, 2.2), HULL, at(12.0, 0.0, 3.8 * z))

    # Habitat ring (radius 18 m) and four spokes, around the hub's middle.
    add_part(bm, torus(18.0, 2.2, 72, 14), HULL, at(2.0, 0.0, 0.0, ring_plane))
    for k in range(4):
        angle = math.pi / 4.0 + k * math.pi / 2.0
        direction = Vector((0.0, math.cos(angle), math.sin(angle)))
        rotation = direction.to_track_quat("Z", "X").to_matrix().to_4x4()
        middle = direction * 9.5
        add_part(bm, cylinder(0.75, 0.75, 13.8, 16), TRUSS, at(2.0, middle.y, middle.z, rotation))
    # Window band lights on the ring (small emissive blocks).
    for k in range(12):
        angle = k * math.pi / 6.0
        add_part(bm, box((0.6, 0.25, 0.9)), LIGHTS, at(2.0, 20.3 * math.cos(angle), 20.3 * math.sin(angle),
                                                        Matrix.Rotation(angle, 4, "X")))

    # Solar truss (aft), four array wings and two radiators.
    add_part(bm, box((1.6, 76.0, 1.6)), TRUSS, at(-14.0, 0.0, 0.0))
    for side in (-1.0, 1.0):
        add_part(bm, cylinder(1.0, 1.0, 2.4), FOIL, at(-14.0, 21.0 * side, 0.0, along_x))   # rotary joints
        for offset in (27.0, 34.5):
            add_part(bm, box((5.6, 6.8, 0.12)), PANEL, at(-14.0 - 3.6, offset * side, 0.0))
            add_part(bm, box((5.6, 6.8, 0.12)), PANEL, at(-14.0 + 3.6, offset * side, 0.0))
        add_part(bm, box((0.12, 9.0, 4.2)), RADIATOR, at(-14.0, 12.0 * side, -3.2))
    # Navigation lights at the truss ends and the bow.
    for y in (-38.2, 38.2):
        add_part(bm, sphere(0.25, 12, 6), LIGHTS, at(-14.0, y, 0.0))
    add_part(bm, sphere(0.25, 12, 6), LIGHTS, at(15.0, 0.0, 3.0))

    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    mesh = rue.mesh_from_bmesh(name, bm)
    rue.set_smooth(mesh, False)
    centroid = rue.volume_centroid(mesh)
    rue.recentre(mesh, centroid)
    obj = rue.link_object(name, mesh)
    for material in (
        rue.make_material("M_Station_Hull", (0.78, 0.79, 0.80), metallic=0.1, roughness=0.5),
        rue.make_material("M_Station_SolarPanel", (0.05, 0.08, 0.20), metallic=0.4, roughness=0.25),
        rue.make_material("M_Station_Radiator", (0.92, 0.92, 0.90), metallic=0.0, roughness=0.7),
        rue.make_material("M_Station_Truss", (0.40, 0.41, 0.43), metallic=0.8, roughness=0.4),
        rue.make_material("M_Station_Foil", (0.83, 0.62, 0.26), metallic=1.0, roughness=0.3),
        rue.make_material("M_Station_Lights", (1.0, 1.0, 1.0), emission_rgb=(1.0, 0.92, 0.75), emission_strength=6.0),
    ):
        obj.data.materials.append(material)
    return obj, centroid


def main():
    args = rue.parse_args()
    rue.reset_scene()
    visual, centroid = build_visual("SM_Space_Station_LOD0")
    results = {"SM_Space_Station_LOD0": rue.validate(visual, closed=True, expected_material_slots=6)}
    rue.finish(results)
    dims = results["SM_Space_Station_LOD0"]["dimensionsM"]
    if not (60.0 <= dims[1] <= 90.0 and dims[1] > dims[0] and dims[1] > dims[2]):
        raise SystemExit(f"RUE station must span 60-90 m along Y (the solar truss), its largest extent: {dims}")
    paths = rue.output_paths(args.project_root, "SM_Space_Station_LOD0")
    rue.save_blend(paths["blend"])
    rue.export_glb([visual], paths["glb"])
    if not args.no_preview:
        rue.render_preview(paths["preview"], [visual])
    rue.write_manifest(paths, args.project_root, "SM_Space_Station_LOD0", SCRIPT, VERSION, results,
                       notes="Original fictional station: hub along +X, habitat ring (R 18 m) on four spokes, solar truss along Y. Up +Z. Pivot = volume centroid.",
                       extra={"closed": True, "lodRole": "LOD0", "lodPlan": "LOD1 auto-generated in Unreal at 50% triangles",
                              "pivotShiftM": [round(c, 4) for c in centroid], "fictional": True})


main()
