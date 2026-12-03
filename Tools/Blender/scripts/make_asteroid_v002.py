"""
A04 asteroid v002 (M14, ADR-033): a production rebuild of the v001 asteroid. Deterministic (seed 7341,
the v001 seed): an elongated body with six octaves of gradient-noise relief and 34 craters whose sizes
follow a power law, each with a bowl and a raised rim; LOD0 (icosphere subdivision 6, 20,480 triangles)
and LOD1 (subdivision 4, 1,280 triangles) share the same radius function, so their silhouettes match.
PBR textures are baked per LOD by rue_pbr (rock colour variation, crevice occlusion, fine rocky normal
detail): 2048^2 for LOD0, 1024^2 for LOD1. Nominal radius 0.5 m (scaled per instance). Pivot: volume
centroid. The noise is implemented here (seeded gradient noise) so output does not depend on the
Blender version.
"""
import math
import os
import random
import sys

import bmesh
from mathutils import Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rue_assets_common as rue  # noqa: E402
import rue_pbr as pbr  # noqa: E402

SCRIPT = "make_asteroid_v002.py"
VERSION = "2.0.0"
SEED = 7341


class GradientNoise:
    """Classic 3D gradient (Perlin-style) noise with a seeded permutation table (as v001)."""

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


def make_craters():
    rng = random.Random(SEED + 1)
    craters = []
    for _ in range(34):
        direction = Vector((rng.gauss(0, 1), rng.gauss(0, 1), rng.gauss(0, 1))).normalized()
        # Power-law sizes: many small craters, a few large ones (angular radius in direction-space units).
        size = 0.07 * (1.0 - rng.random()) ** -0.55
        craters.append((direction, min(size, 0.55), rng.uniform(0.6, 1.0)))
    return craters


CRATERS = make_craters()


def radius_at(direction):
    elongated = Vector((direction.x * 1.25, direction.y * 0.95, direction.z * 0.8))
    radius = 0.5 * elongated.length
    amplitude, frequency = 0.085, 1.6
    for octave in range(6):
        n = NOISE(direction * frequency + Vector((11.3, 4.7, 2.9)))
        if octave >= 3:
            n = 0.5 - abs(n) * 1.4  # ridged detail at the finer scales
        radius += amplitude * n
        amplitude *= 0.5
        frequency *= 2.15
    for centre, size, strength in CRATERS:
        t = (direction - centre).length / size
        depth = 0.42 * size * strength
        if t < 1.0:
            radius -= depth * (1.0 - t * t)
        radius += 0.35 * depth * math.exp(-((t - 1.0) / 0.22) ** 2)
    return radius


def build(name, subdivisions):
    builder = pbr.Builder()
    part = builder.part()
    index = builder.surface("rock")
    bmesh.ops.create_icosphere(part.bm, subdivisions=subdivisions, radius=1.0)
    for vertex in part.bm.verts:
        direction = vertex.co.normalized()
        vertex.co = direction * radius_at(direction)
    for face in part.bm.faces:
        face.material_index = index
    part.finish()
    obj, centroid = pbr.build_object(name, builder, smooth_angle_deg=180.0, tone_seed=SEED)
    return obj, centroid


def main():
    args = rue.parse_args()
    for asset, subdivisions, size in (("SM_Asteroid_A_LOD0", 6, 2048), ("SM_Asteroid_A_LOD1", 4, 1024)):
        rue.reset_scene()
        obj, centroid = build(asset, subdivisions)
        pbr.unwrap(obj, margin=0.004)
        paths = rue.output_paths(args.project_root, asset)
        texture_dir = os.path.join(args.project_root, "Art", "Textures", asset)
        # Baked into the staging folder; the maps reach texture_dir only once validation has passed (fail fast).
        staged, stats = pbr.bake_textures(obj, size, pbr.staging_dir(args.project_root, asset), "T_" + asset.replace("SM_", ""), ao_distance=0.12,
                                          ao_strength=0.7)
        pbr.plain_material(obj, "M_Asteroid_Rock")
        results = {asset: rue.validate(obj, closed=True, expected_material_slots=1)}
        rue.finish(results)
        textures = pbr.commit_textures(staged, texture_dir)
        rue.export_glb([obj], paths["glb"])
        pbr.apply_baked_material(obj, "M_Asteroid_Rock_Baked", textures, emissive_strength=0.0)
        rue.save_blend(paths["blend"])
        if not args.no_preview:
            pbr.render_beauty(paths["preview"], [obj], view_direction=(1.0, -1.2, 0.5), distance_factor=2.6, resolution=(960, 720),
                              sun_direction=(-0.8, 0.5, -0.3))
        relative = lambda p: os.path.relpath(p, args.project_root).replace("\\", "/")
        rue.write_manifest(paths, args.project_root, asset, SCRIPT, VERSION, results,
                           notes=f"v002: seed {SEED}; icosphere subdivision {subdivisions}; 34 rimmed craters, ridged fine relief. Nominal radius 0.5 m; scaled per instance at runtime. One material slot; PBR atlas baked by rue_pbr.",
                           extra={"closed": True, "lodRole": asset.rsplit("_", 1)[1], "seed": SEED, "pivotShiftM": [round(c, 4) for c in centroid],
                                  "surfaces": ["rock"], "pbrVersion": pbr.PBR_VERSION,
                                  "textures": {key: {"path": relative(path), "sha256": rue.file_sha256(path)} for key, path in textures.items()},
                                  "textureSize": size, "textureStats": stats, "emissiveStrength": 0.0})


main()
