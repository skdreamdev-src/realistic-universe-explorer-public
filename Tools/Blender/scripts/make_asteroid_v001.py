"""
Superseded by make_asteroid_v002.py (M14, ADR-033), which writes the same SM_Asteroid_A_LOD0/LOD1 outputs:
this version is kept for the record only, and running it replaces the production asteroid.

A04 asteroid (ASSET_BACKLOG.md): deterministic, seeded, non-uniform silhouette; LOD0 (icosphere
subdivision 5, 5120 triangles) and LOD1 (subdivision 3, 320 triangles) share one displacement function so silhouettes match.
Nominal radius 0.5 m (scaled at runtime). Pivot: volume centroid. Noise is implemented here (seeded
gradient noise) instead of mathutils.noise so output does not depend on the Blender version.
"""
import math
import os
import random
import sys

import bmesh
from mathutils import Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rue_assets_common as rue  # noqa: E402

SCRIPT = "make_asteroid_v001.py"
VERSION = "1.0.0"
SEED = 7341


class GradientNoise:
    """Classic 3D gradient (Perlin-style) noise with a seeded permutation table."""

    def __init__(self, seed):
        rng = random.Random(seed)
        self.perm = list(range(256))
        rng.shuffle(self.perm)
        self.perm += self.perm
        self.gradients = [Vector((rng.uniform(-1, 1), rng.uniform(-1, 1), rng.uniform(-1, 1))).normalized() for _ in range(256)]

    def _grad(self, ix, iy, iz):
        return self.gradients[self.perm[(self.perm[(self.perm[ix & 255] + iy) & 255] + iz) & 255]]

    def __call__(self, p):
        x0, y0, z0 = math.floor(p.x), math.floor(p.y), math.floor(p.z)
        fx, fy, fz = p.x - x0, p.y - y0, p.z - z0
        fade = lambda t: t * t * t * (t * (t * 6 - 15) + 10)
        u, v, w = fade(fx), fade(fy), fade(fz)
        total = 0.0
        for dx in (0, 1):
            for dy in (0, 1):
                for dz in (0, 1):
                    grad = self._grad(x0 + dx, y0 + dy, z0 + dz)
                    dot = grad.dot(Vector((fx - dx, fy - dy, fz - dz)))
                    weight = (u if dx else 1 - u) * (v if dy else 1 - v) * (w if dz else 1 - w)
                    total += weight * dot
        return total


NOISE = GradientNoise(SEED)
CRATERS = [(Vector((random.Random(SEED + i).uniform(-1, 1), random.Random(SEED + 50 + i).uniform(-1, 1),
                    random.Random(SEED + 100 + i).uniform(-1, 1))).normalized(), random.Random(SEED + 150 + i).uniform(0.18, 0.4))
           for i in range(7)]


def radius_at(direction):
    """Radial profile: elongation + fractal noise + bowl-shaped craters. Deterministic in direction."""
    elongated = Vector((direction.x * 1.25, direction.y * 0.95, direction.z * 0.8))
    radius = 0.5 * elongated.length
    amplitude, frequency = 0.09, 1.6
    for _ in range(4):
        radius += amplitude * NOISE(direction * frequency + Vector((11.3, 4.7, 2.9)))
        amplitude *= 0.5
        frequency *= 2.1
    for centre, size in CRATERS:
        distance = (direction - centre).length
        if distance < size:
            t = distance / size
            radius -= 0.05 * (1.0 - t * t)
    return radius


def build(name, subdivisions):
    bm = bmesh.new()
    bm.loops.layers.uv.new("UVMap")
    bmesh.ops.create_icosphere(bm, subdivisions=subdivisions, radius=1.0, calc_uvs=True)
    for vertex in bm.verts:
        direction = vertex.co.normalized()
        vertex.co = direction * radius_at(direction)
    bm.normal_update()
    mesh = rue.mesh_from_bmesh(name, bm)
    rue.set_smooth(mesh)
    rue.recentre(mesh, rue.volume_centroid(mesh))
    obj = rue.link_object(name, mesh)
    obj.data.materials.append(rue.make_material("M_Asteroid_Rock", (0.30, 0.28, 0.26), roughness=0.92))
    return obj


def main():
    args = rue.parse_args()
    for asset_name, subdivisions in (("SM_Asteroid_A_LOD0", 5), ("SM_Asteroid_A_LOD1", 3)):
        rue.reset_scene()
        obj = build(asset_name, subdivisions)
        results = {asset_name: rue.validate(obj, closed=True, expected_material_slots=1)}
        rue.finish(results)
        paths = rue.output_paths(args.project_root, asset_name)
        rue.save_blend(paths["blend"])
        rue.export_glb([obj], paths["glb"])
        if not args.no_preview:
            rue.render_preview(paths["preview"], [obj])
        rue.write_manifest(paths, args.project_root, asset_name, SCRIPT, VERSION, results,
                           notes=f"Seed {SEED}; icosphere subdivision {subdivisions}. Nominal radius 0.5 m; scaled per instance at runtime.",
                           extra={"closed": True, "lodRole": asset_name.rsplit("_", 1)[1], "seed": SEED})


main()
