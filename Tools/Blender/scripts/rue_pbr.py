"""
Production-asset helpers (M14, ADR-033): hard-surface modelling primitives, physically based surface
materials, a UV atlas and a Cycles bake of PBR textures. Used by the v003 ship, the v002 station and
the v002 asteroid; the M3 scripts keep using rue_assets_common alone.

Modelling: every part is a closed shell built in its own bmesh and merged into the asset's bmesh, so
the asset passes the closed-mesh checks of rue_assets_common.validate (overlapping shells are fine).
Faces carry a surface index (material slot while modelling). Panel lines are real grooves: each panel
face is inset and pushed in a few millimetres, and the groove walls get the darker "seam" surface.

Texturing: the joined mesh is unwrapped into one atlas (smart project, then packed). Each surface
material computes base colour, roughness, metallic, a bump normal and an emission colour from
procedural nodes (per-panel tone from the face attribute "panel_tone", object-space grime noise).
Cycles bakes each property through an emission shader into 32-bit float images, plus ambient
occlusion and the tangent-space normal (OpenGL convention: Unreal flips green on import). NumPy
composites them: base colour x softened AO (space has no sky light, so occlusion is baked into the
colour), ORM = (AO, roughness, metallic), emissive colour. PNGs are written by a minimal encoder,
so no colour management can alter the data maps; colour maps are encoded to sRGB explicitly.

Fail fast (ADR-019): the bake runs before the final validation, so the maps are written to a staging folder
(staging_dir, under the git-ignored Saved/) and moved into Art/Textures/<asset>/ by commit_textures only after
rue.finish has passed. A run that fails validation leaves the previous maps beside the previous export and
manifest. A run that stops after the move (an exception or Ctrl+C during the export, the .blend or the preview
renders) can leave the new maps beside the previous manifest: Tools/Unreal/import_assets.py then refuses the
asset, because the files no longer match the manifest's SHA-256, until the script is run again.
"""
import errno
import math
import os
import random
import shutil
import struct
import zlib

import bmesh
import bpy
import numpy
from mathutils import Matrix, Vector

import rue_assets_common as rue

PBR_VERSION = "1.0.0"

# Surface definitions. color/emit are linear RGB. tone: per-panel brightness variation (+-);
# grime: object-space noise darkening (cell size about 1 / grime_scale m, default 0.9); bump: (kind, scale, strength); emit: emission colour (the
# Unreal material scales it); emissive surfaces keep their own base colour (dark for the engine glow, so
# sunlight does not wash it out).
SURFACES = {
    "paint": dict(color=(0.56, 0.57, 0.59), rough=0.46, rough_var=0.12, metal=0.0, tone=0.12, grime=0.28, bump=("noise", 55.0, 0.015)),
    "paint_dark": dict(color=(0.050, 0.054, 0.060), rough=0.55, rough_var=0.08, metal=0.0, tone=0.10, grime=0.10, bump=("noise", 55.0, 0.015)),
    "accent": dict(color=(0.020, 0.060, 0.150), rough=0.42, rough_var=0.06, metal=0.0, tone=0.06, grime=0.10, bump=("noise", 55.0, 0.012)),
    "seam": dict(color=(0.20, 0.205, 0.215), rough=0.62, rough_var=0.05, metal=0.0, tone=0.0, grime=0.0, bump=None),
    "metal": dict(color=(0.56, 0.57, 0.59), rough=0.30, rough_var=0.10, metal=1.0, tone=0.04, grime=0.10, bump=("brushed", 80.0, 0.01)),
    "metal_dark": dict(color=(0.16, 0.16, 0.17), rough=0.38, rough_var=0.10, metal=1.0, tone=0.04, grime=0.20, bump=("noise", 40.0, 0.02)),
    "glass": dict(color=(0.010, 0.016, 0.024), rough=0.05, rough_var=0.02, metal=0.0, tone=0.0, grime=0.0, bump=None),
    "radiator": dict(color=(0.035, 0.038, 0.042), rough=0.62, rough_var=0.05, metal=0.0, tone=0.04, grime=0.05, bump=("ribs", 18.0, 0.25)),
    "foil_gold": dict(color=(0.80, 0.55, 0.20), rough=0.26, rough_var=0.12, metal=1.0, tone=0.08, grime=0.0, bump=("crinkle", 16.0, 0.12)),
    "foil_silver": dict(color=(0.80, 0.80, 0.81), rough=0.24, rough_var=0.12, metal=1.0, tone=0.06, grime=0.0, bump=("crinkle", 16.0, 0.12)),
    "solar": dict(color=(0.010, 0.022, 0.060), rough=0.18, rough_var=0.04, metal=0.0, tone=0.05, grime=0.0, bump=("cells", 10.0, 0.05)),
    "rock": dict(color=(0.085, 0.078, 0.071), rough=0.88, rough_var=0.08, metal=0.0, tone=0.0, grime=0.35, grime_scale=5.0, bump=("rock", 6.0, 0.6)),
    "suit": dict(color=(0.80, 0.80, 0.78), rough=0.82, rough_var=0.05, metal=0.0, tone=0.02, grime=0.12, grime_scale=4.0, bump=("weave", 260.0, 0.06)),
    "suit_grey": dict(color=(0.30, 0.30, 0.31), rough=0.72, rough_var=0.05, metal=0.0, tone=0.02, grime=0.10, grime_scale=4.0, bump=("weave", 260.0, 0.06)),
    "accent_red": dict(color=(0.42, 0.025, 0.02), rough=0.65, rough_var=0.05, metal=0.0, tone=0.0, grime=0.05, grime_scale=4.0, bump=("weave", 260.0, 0.06)),
    "visor_gold": dict(color=(0.86, 0.63, 0.26), rough=0.06, rough_var=0.02, metal=1.0, tone=0.0, grime=0.0, bump=None),
    "emit_engine": dict(color=(0.04, 0.10, 0.26), rough=0.4, rough_var=0.0, metal=0.0, tone=0.0, grime=0.0, bump=None, emit=(0.22, 0.52, 1.0)),
    "emit_window": dict(color=(1.0, 0.78, 0.52), rough=0.2, rough_var=0.0, metal=0.0, tone=0.0, grime=0.0, bump=None, emit=(1.0, 0.72, 0.45)),
    "emit_red": dict(color=(1.0, 0.06, 0.03), rough=0.3, rough_var=0.0, metal=0.0, tone=0.0, grime=0.0, bump=None, emit=(1.0, 0.04, 0.02)),
    "emit_green": dict(color=(0.05, 1.0, 0.25), rough=0.3, rough_var=0.0, metal=0.0, tone=0.0, grime=0.0, bump=None, emit=(0.03, 1.0, 0.2)),
    "emit_white": dict(color=(1.0, 1.0, 1.0), rough=0.3, rough_var=0.0, metal=0.0, tone=0.0, grime=0.0, bump=None, emit=(1.0, 1.0, 1.0)),
    "emit_blue": dict(color=(0.25, 0.55, 1.0), rough=0.3, rough_var=0.0, metal=0.0, tone=0.0, grime=0.0, bump=None, emit=(0.2, 0.5, 1.0)),
}


class Builder:
    """Collects closed parts into one bmesh; surfaces are named, slot indices follow first use."""

    def __init__(self):
        self.bm = bmesh.new()
        self.surfaces = []

    def surface(self, name):
        if name not in SURFACES:
            raise KeyError(name)
        if name not in self.surfaces:
            self.surfaces.append(name)
        return self.surfaces.index(name)

    def part(self):
        return Part(self)


class Part:
    """One closed shell under construction. finish() fixes normals and merges it into the builder."""

    def __init__(self, builder):
        self.builder = builder
        self.bm = bmesh.new()

    def finish(self, matrix=None):
        bm = self.bm
        bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-5)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        if matrix is not None:
            bmesh.ops.transform(bm, matrix=matrix, verts=bm.verts)
        mesh = bpy.data.meshes.new("tmp_part")
        bm.to_mesh(mesh)
        bm.free()
        self.builder.bm.from_mesh(mesh)
        bpy.data.meshes.remove(mesh)

    # --- primitives ------------------------------------------------------------------------------

    def loft(self, sections, surface, start_point=None, end_point=None):
        """Quads between consecutive closed sections (lists of Vector, equal length). Ends: a fan to a point,
        or an n-gon cap. Returns (side faces as rows [section][i], caps)."""
        index = self.builder.surface(surface)
        rings = [[self.bm.verts.new(p) for p in section] for section in sections]
        n = len(sections[0])
        rows = []
        for a, b in zip(rings, rings[1:]):
            row = []
            for i in range(n):
                j = (i + 1) % n
                face = self.bm.faces.new((a[i], a[j], b[j], b[i]))
                face.material_index = index
                row.append(face)
            rows.append(row)
        caps = []
        for ring, point in ((rings[0], start_point), (rings[-1], end_point)):
            if point is not None:
                tip = self.bm.verts.new(point)
                for i in range(n):
                    face = self.bm.faces.new((ring[i], ring[(i + 1) % n], tip))
                    face.material_index = index
                    caps.append(face)
            else:
                face = self.bm.faces.new(ring)
                face.material_index = index
                caps.append(face)
        return rows, caps

    def lathe(self, profile, surface, segments=32, closed_loop=False, axis=(1.0, 0.0, 0.0), origin=(0.0, 0.0, 0.0)):
        """Solid of revolution of a profile [(axial, radius)] about an axis through origin. Open profiles end on
        the axis (radius 0) or get n-gon caps; closed_loop profiles (an annulus outline) make a torus-like shell."""
        axis = Vector(axis).normalized()
        helper = Vector((0.0, 0.0, 1.0)) if abs(axis.z) < 0.9 else Vector((1.0, 0.0, 0.0))
        u = axis.cross(helper).normalized()
        v = axis.cross(u)
        origin = Vector(origin)
        index = self.builder.surface(surface)
        rings = []
        for axial, radius in profile:
            if radius <= 1e-9:
                rings.append(self.bm.verts.new(origin + axis * axial))
            else:
                rings.append([self.bm.verts.new(origin + axis * axial + (u * math.cos(2 * math.pi * k / segments) + v * math.sin(2 * math.pi * k / segments)) * radius)
                              for k in range(segments)])
        pairs = list(zip(rings, rings[1:]))
        if closed_loop:
            pairs.append((rings[-1], rings[0]))
        faces = []
        for a, b in pairs:
            for k in range(segments):
                k2 = (k + 1) % segments
                if isinstance(a, list) and isinstance(b, list):
                    face = self.bm.faces.new((a[k], a[k2], b[k2], b[k]))
                elif isinstance(a, list):
                    face = self.bm.faces.new((a[k], a[k2], b))
                elif isinstance(b, list):
                    face = self.bm.faces.new((a, b[k2], b[k]))
                else:
                    continue
                face.material_index = index
                faces.append(face)
        if not closed_loop:
            for ring in (rings[0], rings[-1]):
                if isinstance(ring, list):
                    face = self.bm.faces.new(ring)
                    face.material_index = index
                    faces.append(face)
        return faces

    def box(self, size, surface, chamfer=0.0, matrix=None):
        """A box of size (x, y, z) centred at the origin, optionally chamfered, then transformed by matrix."""
        index = self.builder.surface(surface)
        tmp = bmesh.new()
        bmesh.ops.create_cube(tmp, size=1.0, matrix=Matrix.Diagonal((*size, 1.0)))
        for face in tmp.faces:
            face.material_index = index
        if chamfer > 0.0:
            bmesh.ops.bevel(tmp, geom=list(tmp.edges), offset=chamfer, segments=1, affect="EDGES", profile=0.5, clamp_overlap=True)
        if matrix is not None:
            bmesh.ops.transform(tmp, matrix=matrix, verts=tmp.verts)
        self.merge(tmp)

    def merge(self, other):
        """Appends another bmesh (consumed) to this part."""
        mesh = bpy.data.meshes.new("tmp_merge")
        other.to_mesh(mesh)
        other.free()
        self.bm.from_mesh(mesh)
        bpy.data.meshes.remove(mesh)

    def cylinder(self, radius, length, surface, segments=24, axis=(0.0, 0.0, 1.0), origin=(0.0, 0.0, 0.0), radius2=None):
        """Capped cylinder (or cone frustum) from origin along axis for length."""
        r2 = radius if radius2 is None else radius2
        return self.lathe([(0.0, radius), (length, r2)], surface, segments=segments, axis=axis, origin=origin)


def inset_faces(bm, faces, width, depth, rim_index, inner_index=None):
    """Explicit per-face inset: each corner moves inward along its corner bisector so that the rim is `width`
    wide, and the inner face sinks by `depth` along the outward normal. Normals are recalculated first (the
    part must be a closed shell). The original face is replaced by the inner face plus one rim quad per
    edge (rim_index). Returns the inner faces. (bmesh.ops.inset_individual returned zero offsets for runs
    of adjacent faces in Blender 5.2, so it is not used.)"""
    bmesh.ops.recalc_face_normals(bm, faces=list(bm.faces))
    inner_faces = []
    for face in [f for f in faces if f.is_valid]:
        verts = list(face.verts)
        n = len(verts)
        normal = face.normal.copy()
        centre = face.calc_center_median()
        inner = []
        for i, vert in enumerate(verts):
            p = vert.co
            e1 = (verts[i - 1].co - p).normalized()
            e2 = (verts[(i + 1) % n].co - p).normalized()
            bisector = e1 + e2
            if bisector.length < 1e-9:
                bisector = centre - p
            bisector.normalize()
            if bisector.dot(centre - p) < 0.0:
                bisector = -bisector
            half_angle = 0.5 * e1.angle(e2, math.pi)
            distance = min(width / max(math.sin(half_angle), 0.25), 0.45 * (centre - p).length)
            inner.append(bm.verts.new(p + bisector * distance - normal * depth))
        material = face.material_index
        new_face = bm.faces.new(inner)
        new_face.material_index = material if inner_index is None else inner_index
        new_face.smooth = face.smooth
        for i in range(n):
            j = (i + 1) % n
            rim = bm.faces.new((verts[i], verts[j], inner[j], inner[i]))
            rim.material_index = rim_index
            rim.smooth = face.smooth
        bm.faces.remove(face)
        inner_faces.append(new_face)
    return inner_faces


def grid_box(part, size, cuts, surface, matrix):
    """A closed box (size x, y, z centred at the origin) whose edges along each axis are cut cuts[axis] times
    with grid fill, so its large faces become cell grids (solar arrays, radiators); then transformed."""
    index = part.builder.surface(surface)
    tmp = bmesh.new()
    bmesh.ops.create_cube(tmp, size=1.0, matrix=Matrix.Diagonal((*size, 1.0)))
    for axis, count in enumerate(cuts):
        if count <= 0:
            continue
        edges = [e for e in tmp.edges if abs((e.verts[0].co - e.verts[1].co).normalized()[axis]) > 0.9]
        bmesh.ops.subdivide_edges(tmp, edges=edges, cuts=count, use_grid_fill=True)
    for face in tmp.faces:
        face.material_index = index
    bmesh.ops.transform(tmp, matrix=matrix, verts=tmp.verts)
    part.merge(tmp)


def panelize(bm, faces, groove_surface_index, width=0.05, depth=0.008, min_edge=0.12):
    """Panel lines: insets each face (rim = width) and sinks the panel by depth, so the rim slopes gently and
    its dark seam surface faces the viewer like a painted line. Faces with an edge shorter than min_edge are
    left whole. Returns the panel (inner) faces."""
    faces = [f for f in faces if f.is_valid and min(e.calc_length() for e in f.edges) >= min_edge]
    return inset_faces(bm, faces, width, depth, groove_surface_index)


def window_inset(bm, faces, surface_index, frame_index, thickness, depth=0.01):
    """Turns each face into a framed window: a frame rim around a recessed pane of the given surface."""
    return inset_faces(bm, faces, thickness, depth, frame_index, inner_index=surface_index)


def catmull_rom(points, samples_per_segment):
    """Densifies [(x, *values)] keyframes with a Catmull-Rom spline (x must increase)."""
    out = []
    pts = [points[0]] + list(points) + [points[-1]]
    for i in range(1, len(pts) - 2):
        p0, p1, p2, p3 = (numpy.array(pts[k], dtype=float) for k in (i - 1, i, i + 1, i + 2))
        for s in range(samples_per_segment):
            t = s / samples_per_segment
            t2, t3 = t * t, t * t * t
            out.append(0.5 * (2 * p1 + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2 + (-p0 + 3 * p1 - 3 * p2 + p3) * t3))
    out.append(numpy.array(points[-1], dtype=float))
    return [tuple(float(v) for v in p) for p in out]


# --- Materials -----------------------------------------------------------------------------------------

def _node(tree, kind, **inputs):
    node = tree.nodes.new(kind)
    for key, value in inputs.items():
        node.inputs[key].default_value = value
    return node


def make_surface_material(name):
    """A Principled material whose property sockets are exposed as nodes named RUE_color, RUE_rough,
    RUE_metal and RUE_emit (the bake routes each one through an emission shader)."""
    spec = SURFACES[name]
    material = bpy.data.materials.new("S_" + name)
    try:
        material.use_nodes = True
    except AttributeError:
        pass
    tree = material.node_tree
    links = tree.links
    bsdf = next(n for n in tree.nodes if n.type == "BSDF_PRINCIPLED")
    coords = tree.nodes.new("ShaderNodeTexCoord")
    tone = tree.nodes.new("ShaderNodeAttribute")
    tone.attribute_type = "GEOMETRY"
    tone.attribute_name = "panel_tone"

    grime_noise = _node(tree, "ShaderNodeTexNoise", Scale=spec.get("grime_scale", 0.9), Detail=6.0, Roughness=0.6)
    links.new(coords.outputs["Object"], grime_noise.inputs["Vector"])
    rough_noise = _node(tree, "ShaderNodeTexNoise", Scale=4.0, Detail=4.0)
    links.new(coords.outputs["Object"], rough_noise.inputs["Vector"])

    # factor = (1 + tone * tone_var) * (1 - grime * max(noise - 0.45, 0) * 2)
    tone_scaled = _node(tree, "ShaderNodeMath")
    tone_scaled.operation = "MULTIPLY_ADD"
    links.new(tone.outputs["Fac"], tone_scaled.inputs[0])
    tone_scaled.inputs[1].default_value = spec["tone"]
    tone_scaled.inputs[2].default_value = 1.0
    grime_pos = _node(tree, "ShaderNodeMath")
    grime_pos.operation = "SUBTRACT"
    links.new(grime_noise.outputs["Fac"], grime_pos.inputs[0])
    grime_pos.inputs[1].default_value = 0.45
    grime_clamp = _node(tree, "ShaderNodeMath")
    grime_clamp.operation = "MAXIMUM"
    links.new(grime_pos.outputs[0], grime_clamp.inputs[0])
    grime_clamp.inputs[1].default_value = 0.0
    grime_amount = _node(tree, "ShaderNodeMath")
    grime_amount.operation = "MULTIPLY_ADD"
    links.new(grime_clamp.outputs[0], grime_amount.inputs[0])
    grime_amount.inputs[1].default_value = -2.0 * spec["grime"]
    grime_amount.inputs[2].default_value = 1.0
    factor = _node(tree, "ShaderNodeMath")
    factor.operation = "MULTIPLY"
    links.new(tone_scaled.outputs[0], factor.inputs[0])
    links.new(grime_amount.outputs[0], factor.inputs[1])

    base = tree.nodes.new("ShaderNodeRGB")
    base.outputs[0].default_value = (*spec["color"], 1.0)
    color = tree.nodes.new("ShaderNodeVectorMath")
    color.operation = "SCALE"
    color.name = "RUE_color"
    links.new(base.outputs[0], color.inputs[0])
    links.new(factor.outputs[0], color.inputs["Scale"])

    rough = _node(tree, "ShaderNodeMath")
    rough.operation = "MULTIPLY_ADD"
    rough.name = "RUE_rough"
    centred = _node(tree, "ShaderNodeMath")
    centred.operation = "SUBTRACT"
    links.new(rough_noise.outputs["Fac"], centred.inputs[0])
    centred.inputs[1].default_value = 0.5
    links.new(centred.outputs[0], rough.inputs[0])
    rough.inputs[1].default_value = 2.0 * spec["rough_var"]
    rough.inputs[2].default_value = spec["rough"]
    metal = tree.nodes.new("ShaderNodeValue")
    metal.name = "RUE_metal"
    metal.outputs[0].default_value = spec["metal"]
    emit = tree.nodes.new("ShaderNodeRGB")
    emit.name = "RUE_emit"
    emit.outputs[0].default_value = (*spec.get("emit", (0.0, 0.0, 0.0)), 1.0)

    links.new(color.outputs["Vector"], bsdf.inputs["Base Color"])
    links.new(rough.outputs[0], bsdf.inputs["Roughness"])
    links.new(metal.outputs[0], bsdf.inputs["Metallic"])
    if "emit" in spec:
        links.new(emit.outputs[0], bsdf.inputs["Emission Color"])
        bsdf.inputs["Emission Strength"].default_value = 6.0
    # Emissive surfaces keep their own (dark, saturated where set) base colour, so sunlight does not wash the glow out.

    if spec["bump"]:
        kind, scale, strength = spec["bump"]
        if kind == "noise":
            height = _node(tree, "ShaderNodeTexNoise", Scale=scale, Detail=3.0)
            out = height.outputs["Fac"]
        elif kind == "brushed":
            height = _node(tree, "ShaderNodeTexNoise", Scale=scale, Detail=2.0)
            stretch = tree.nodes.new("ShaderNodeMapping")
            stretch.inputs["Scale"].default_value = (0.05, 1.0, 1.0)
            links.new(coords.outputs["Object"], stretch.inputs["Vector"])
            links.new(stretch.outputs[0], height.inputs["Vector"])
            out = height.outputs["Fac"]
        elif kind == "weave":
            # Fabric: fine weave grain plus broad, soft folds (scale / 14).
            height = _node(tree, "ShaderNodeTexNoise", Scale=scale, Detail=1.0, Roughness=0.3)
            folds = _node(tree, "ShaderNodeTexNoise", Scale=scale / 14.0, Detail=3.0, Roughness=0.5)
            links.new(coords.outputs["Object"], folds.inputs["Vector"])
            mix = _node(tree, "ShaderNodeMath")
            mix.operation = "MULTIPLY_ADD"
            links.new(folds.outputs["Fac"], mix.inputs[0])
            mix.inputs[1].default_value = 3.0
            links.new(height.outputs["Fac"], mix.inputs[2])
            out = mix.outputs[0]
        elif kind == "ribs":
            height = _node(tree, "ShaderNodeTexWave", Scale=scale)
            height.wave_type = "BANDS"
            out = height.outputs["Fac"]
        elif kind == "crinkle":
            height = _node(tree, "ShaderNodeTexVoronoi", Scale=scale)
            out = height.outputs["Distance"]
        elif kind == "cells":
            height = _node(tree, "ShaderNodeTexWave", Scale=scale)
            height.wave_type = "BANDS"
            out = height.outputs["Fac"]
        else:  # rock: multi-scale noise
            height = _node(tree, "ShaderNodeTexNoise", Scale=scale, Detail=12.0, Roughness=0.65)
            out = height.outputs["Fac"]
        if kind != "brushed":
            links.new(coords.outputs["Object"], height.inputs["Vector"])
        bump = _node(tree, "ShaderNodeBump", Strength=strength, Distance=0.02)
        links.new(out, bump.inputs["Height"])
        links.new(bump.outputs["Normal"], bsdf.inputs["Normal"])
    return material


# --- Mesh finishing -------------------------------------------------------------------------------------

def build_object(name, builder, smooth_angle_deg=32.0, tone_seed=7):
    """Turns the builder into an object with one material slot per surface, the panel_tone face attribute,
    smooth-by-angle shading and its pivot at the volume centroid. Returns (object, centroid)."""
    bm = builder.bm
    # No asset-wide remove_doubles: parts are welded individually (Part.finish); welding across parts would join
    # shells that merely touch (e.g. two coaxial rings) and leave non-manifold edges.
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    centroid = rue.volume_centroid(mesh)
    rue.recentre(mesh, centroid)
    rng = random.Random(tone_seed)
    tone = mesh.attributes.new("panel_tone", "FLOAT", "FACE")
    for item in tone.data:
        item.value = rng.uniform(-1.0, 1.0)
    obj = rue.link_object(name, mesh)
    for surface in builder.surfaces:
        obj.data.materials.append(make_surface_material(surface))
    select_only(obj)
    rue.set_smooth(mesh, True)
    bpy.ops.object.shade_smooth_by_angle(angle=math.radians(smooth_angle_deg))
    return obj, centroid


def select_only(obj):
    for other in bpy.context.view_layer.objects:
        other.select_set(False)
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj


def unwrap(obj, margin=0.003):
    select_only(obj)
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.smart_project(angle_limit=math.radians(60.0), island_margin=margin, area_weight=0.0, scale_to_bounds=False)
    bpy.ops.uv.pack_islands(margin=margin, rotate=True)
    bpy.ops.object.mode_set(mode="OBJECT")


# --- Bake -----------------------------------------------------------------------------------------------

def _float_image(name, size):
    image = bpy.data.images.new(name, size, size, alpha=True, float_buffer=True)
    image.colorspace_settings.name = "Non-Color"
    return image


def _pixels(image, size):
    data = numpy.empty(size * size * 4, dtype=numpy.float32)
    image.pixels.foreach_get(data)
    return data.reshape(size, size, 4)[::-1]  # Blender stores the bottom row first


def _bake(obj, image, kind, samples):
    scene = bpy.context.scene
    scene.cycles.samples = samples
    for slot in obj.material_slots:
        tree = slot.material.node_tree
        node = tree.nodes.get("RUE_bake_target") or tree.nodes.new("ShaderNodeTexImage")
        node.name = "RUE_bake_target"
        node.image = image
        tree.nodes.active = node
    select_only(obj)
    bpy.ops.object.bake(type=kind, margin=16, margin_type="EXTEND")


def _route(obj, socket_name):
    """Connects RUE_<socket_name> to an emission shader feeding the output (bake pass); returns a restore list."""
    restore = []
    for slot in obj.material_slots:
        tree = slot.material.node_tree
        output = next(n for n in tree.nodes if n.type == "OUTPUT_MATERIAL")
        previous = output.inputs["Surface"].links[0].from_socket if output.inputs["Surface"].links else None
        emission = tree.nodes.get("RUE_bake_emit") or tree.nodes.new("ShaderNodeEmission")
        emission.name = "RUE_bake_emit"
        emission.inputs["Strength"].default_value = 1.0
        source = tree.nodes[socket_name]
        out = source.outputs["Vector"] if socket_name == "RUE_color" else source.outputs[0]
        tree.links.new(out, emission.inputs["Color"])
        tree.links.new(emission.outputs[0], output.inputs["Surface"])
        restore.append((tree, output, previous))
    return restore


def _unroute(restore):
    for tree, output, previous in restore:
        if previous is not None:
            tree.links.new(previous, output.inputs["Surface"])


def linear_to_srgb(x):
    x = numpy.clip(x, 0.0, 1.0)
    return numpy.where(x <= 0.0031308, 12.92 * x, 1.055 * numpy.power(x, 1.0 / 2.4) - 0.055)


def write_png(path, array):
    """Minimal PNG encoder: uint8 HxWxC (C = 1, 3 or 4), row 0 at the top. No metadata chunks."""
    array = numpy.ascontiguousarray(array, dtype=numpy.uint8)
    if array.ndim == 2:
        array = array[:, :, None]
    height, width, channels = array.shape
    color_type = {1: 0, 3: 2, 4: 6}[channels]
    zero = bytes([0])
    raw = b"".join(zero + array[y].tobytes() for y in range(height))

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    signature = bytes([0x89]) + b"PNG" + bytes([13, 10, 26, 10])
    header = struct.pack(">IIBBBBB", width, height, 8, color_type, 0, 0, 0)
    with open(path, "wb") as handle:
        handle.write(signature + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def staging_dir(project_root, asset):
    """Folder that bake_textures writes an asset's maps to until its validation passes: under the project's Saved/
    (ignored by git, so a failed run's maps are never committed; normally on the same drive as Art/)."""
    return os.path.join(project_root, "Saved", "RueBakeStaging", asset)


def _move_file(source, target):
    """Replaces target with source: a rename, or a copy and delete when they are on different volumes (e.g. Saved/
    is a junction to another drive), which os.replace refuses (EXDEV; Windows error 17, ERROR_NOT_SAME_DEVICE)."""
    try:
        os.replace(source, target)
    except OSError as error:
        if error.errno != errno.EXDEV and getattr(error, "winerror", None) != 17:
            raise
        shutil.copy2(source, target)
        os.remove(source)


def commit_textures(staged, out_dir):
    """Moves the maps written by bake_textures from the staging folder into out_dir (Art/Textures/<asset>).
    Call it after rue.finish has passed, before the export, the .blend and the manifest refer to the maps.
    Returns {map: final path}."""
    os.makedirs(out_dir, exist_ok=True)
    final = {}
    for key, path in staged.items():
        final[key] = os.path.join(out_dir, os.path.basename(path))
        _move_file(path, final[key])
    rue.log(f"textures moved to {out_dir}")
    return final


def bake_textures(obj, size, out_dir, prefix, ao_distance, ao_strength=0.8, ao_samples=48):
    """Bakes and writes <prefix>_BaseColor/_ORM/_Normal/_Emissive.png (size x size) into out_dir, normally
    staging_dir(...): commit_textures moves them into Art/Textures once the asset is validated. Returns ({map: path}, stats)."""
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.use_denoising = False
    if scene.world is None:
        scene.world = bpy.data.worlds.new("RUE_BakeWorld")
    scene.world.light_settings.distance = ao_distance
    os.makedirs(out_dir, exist_ok=True)
    image = _float_image(prefix + "_bake", size)
    maps = {}
    for key, socket in (("color", "RUE_color"), ("rough", "RUE_rough"), ("metal", "RUE_metal"), ("emit", "RUE_emit")):
        restore = _route(obj, socket)
        _bake(obj, image, "EMIT", 1)
        _unroute(restore)
        maps[key] = _pixels(image, size)[:, :, :3].copy()
        rue.log(f"baked {prefix} {key}")
    _bake(obj, image, "AO", ao_samples)
    maps["ao"] = _pixels(image, size)[:, :, 0].copy()
    rue.log(f"baked {prefix} ao")
    _bake(obj, image, "NORMAL", 4)
    maps["normal"] = _pixels(image, size)[:, :, :3].copy()
    rue.log(f"baked {prefix} normal")
    bpy.data.images.remove(image)

    ao = numpy.clip(maps["ao"], 0.0, 1.0)
    soft = 1.0 - ao_strength * (1.0 - ao)
    base = maps["color"] * soft[:, :, None]
    paths = {
        "BaseColor": os.path.join(out_dir, prefix + "_BaseColor.png"),
        "ORM": os.path.join(out_dir, prefix + "_ORM.png"),
        "Normal": os.path.join(out_dir, prefix + "_Normal.png"),
        "Emissive": os.path.join(out_dir, prefix + "_Emissive.png"),
    }
    to8 = lambda x: numpy.round(numpy.clip(x, 0.0, 1.0) * 255.0).astype(numpy.uint8)
    write_png(paths["BaseColor"], to8(linear_to_srgb(base)))
    write_png(paths["ORM"], to8(numpy.dstack([ao, numpy.clip(maps["rough"][:, :, 0], 0.02, 1.0), maps["metal"][:, :, 0]])))
    write_png(paths["Normal"], to8(maps["normal"]))
    write_png(paths["Emissive"], to8(linear_to_srgb(maps["emit"])))
    stats = {
        "aoMean": round(float(ao.mean()), 4),
        "roughnessMean": round(float(maps["rough"][:, :, 0].mean()), 4),
        "metallicFraction": round(float((maps["metal"][:, :, 0] > 0.5).mean()), 4),
        "emissiveFraction": round(float((maps["emit"].max(axis=2) > 0.05).mean()), 4),
    }
    rue.log(f"textures {prefix}: {stats}")
    return paths, stats


def apply_baked_material(obj, name, paths, emissive_strength):
    """Replaces every slot with one material that samples the baked maps (for the .blend and the preview)."""
    material = bpy.data.materials.new(name)
    try:
        material.use_nodes = True
    except AttributeError:
        pass
    tree = material.node_tree
    bsdf = next(n for n in tree.nodes if n.type == "BSDF_PRINCIPLED")

    def tex(path, colour):
        node = tree.nodes.new("ShaderNodeTexImage")
        node.image = bpy.data.images.load(path)
        node.image.colorspace_settings.name = "sRGB" if colour else "Non-Color"
        return node

    base, orm, normal, emissive = tex(paths["BaseColor"], True), tex(paths["ORM"], False), tex(paths["Normal"], False), tex(paths["Emissive"], True)
    tree.links.new(base.outputs["Color"], bsdf.inputs["Base Color"])
    split = tree.nodes.new("ShaderNodeSeparateColor")
    tree.links.new(orm.outputs["Color"], split.inputs[0])
    tree.links.new(split.outputs[1], bsdf.inputs["Roughness"])
    tree.links.new(split.outputs[2], bsdf.inputs["Metallic"])
    normal_map = tree.nodes.new("ShaderNodeNormalMap")
    tree.links.new(normal.outputs["Color"], normal_map.inputs["Color"])
    tree.links.new(normal_map.outputs["Normal"], bsdf.inputs["Normal"])
    tree.links.new(emissive.outputs["Color"], bsdf.inputs["Emission Color"])
    bsdf.inputs["Emission Strength"].default_value = emissive_strength
    obj.data.materials.clear()
    obj.data.materials.append(material)
    for polygon in obj.data.polygons:
        polygon.material_index = 0
    return material


def plain_material(obj, name):
    """One untextured slot for the glTF export (the textures are imported into Unreal separately)."""
    material = rue.make_material(name, (0.7, 0.7, 0.72), metallic=0.0, roughness=0.5)
    obj.data.materials.clear()
    obj.data.materials.append(material)
    for polygon in obj.data.polygons:
        polygon.material_index = 0
    return material


def render_beauty(path, objects, view_direction=(1.0, -1.25, 0.55), resolution=(1280, 720), samples=96, distance_factor=2.3,
                  sun_direction=(-0.5, 0.8, -0.45), lens_mm=50.0, target=None, target_radius=None):
    """Studio-free space lighting: a hard key sun, a faint blue fill from the opposite side, black background."""
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = samples
    scene.cycles.use_denoising = True
    try:
        scene.view_settings.view_transform = "AgX"
    except TypeError:
        pass
    scene.render.resolution_x, scene.render.resolution_y = resolution
    scene.render.image_settings.file_format = "PNG"
    # No render metadata in the PNG (it would record the .blend path and the host name).
    for attribute in dir(scene.render):
        if attribute.startswith("use_stamp"):
            try:
                setattr(scene.render, attribute, False)
            except (AttributeError, TypeError):
                pass
    world = scene.world or bpy.data.worlds.new("RUE_PreviewWorld")
    scene.world = world
    try:
        world.use_nodes = True
    except AttributeError:
        pass
    background = next((n for n in world.node_tree.nodes if n.type == "BACKGROUND"), None)
    if background:
        background.inputs[0].default_value = (0.0006, 0.0008, 0.0014, 1.0)
        background.inputs[1].default_value = 1.0
    points = [obj.matrix_world @ v.co for obj in objects for v in obj.data.vertices]
    centre = sum(points, Vector((0.0, 0.0, 0.0))) / len(points)
    radius = max((p - centre).length for p in points)
    if target is not None:
        centre, radius = Vector(target), target_radius or radius
    camera = bpy.data.objects.new("RUE_BeautyCamera", bpy.data.cameras.new("RUE_BeautyCamera"))
    camera.data.lens = lens_mm
    scene.collection.objects.link(camera)
    camera.location = centre + Vector(view_direction).normalized() * radius * distance_factor
    camera.rotation_euler = (centre - camera.location).to_track_quat("-Z", "Y").to_euler()
    camera.data.clip_end = radius * 50.0
    scene.camera = camera
    key = bpy.data.objects.new("RUE_Key", bpy.data.lights.new("RUE_Key", "SUN"))
    key.data.energy = 5.0
    key.data.angle = math.radians(0.53)
    key.rotation_euler = Vector(sun_direction).to_track_quat("-Z", "Y").to_euler()
    scene.collection.objects.link(key)
    fill = bpy.data.objects.new("RUE_Fill", bpy.data.lights.new("RUE_Fill", "SUN"))
    fill.data.energy = 0.25
    fill.data.color = (0.55, 0.7, 1.0)
    fill.rotation_euler = (-Vector(sun_direction)).to_track_quat("-Z", "Y").to_euler()
    scene.collection.objects.link(fill)
    scene.render.filepath = path
    bpy.ops.render.render(write_still=True)
    for obj in (camera, key, fill):
        bpy.data.objects.remove(obj)
    rue.log(f"beauty {path}")
