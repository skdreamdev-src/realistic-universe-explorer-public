"""
Imports the Blender pipeline exports (Art/Manifests/*.json -> Art/Exports/*.glb) into
/Game/Generated/Meshes/<Asset>/ and verifies them in Unreal (BLENDER_PIPELINE.md steps 8-9).

Verification per asset: a StaticMesh was created; its bounding box equals the Blender bounds
(manifest boundsMin/MaxM) x 100 per axis within 1 % (+0.5 cm) - this checks unit scale and the
axis mapping (Blender +X forward / +Z up -> Unreal +X forward / +Z up; Blender +Y -> Unreal -Y);
material slot count matches the manifest. Triangle counts: RUE.Assets.GeneratedMeshes (fresh process).

M14 (ADR-033): manifests with a "textures" section (the rue_pbr production assets) also get their baked
maps imported with the classic texture factory (BaseColor and Emissive sRGB; ORM linear masks; Normal as
a normal map with green flipped, Blender bakes OpenGL normals) under /Game/Generated/Textures/Assets/<asset>,
and a lit material /Game/Generated/Materials/Assets/M_<name> sampling them is built and assigned to the
mesh's slot. Every created package is checked for absolute local paths (the public mirror's gate).

Before anything is deleted or imported, the export and every baked map must match the SHA-256 the Blender
script recorded with them (exportSha256, textures[*].sha256): files left by a failed or interrupted run
beside an older manifest fail the asset (exportMatchesManifest, texture<Key>MatchesManifest), and the
last good import stays in place.
RUE_IMPORT_ASSETS=<asset>[,<asset>...] imports only those manifests and keeps the report's other entries.
Writes Data/Reports/asset_import_report.json. Run: Tools/Unreal/run_python.ps1 Tools/Unreal/import_assets.py
"""
import glob
import hashlib
import json
import os

import unreal

SCRIPT_VERSION = "1.2.0"  # 1.1.0 (M14): baked PBR textures and materials; 1.2.0: files checked against the manifest hashes
PROJECT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
DESTINATION_ROOT = "/Game/Generated/Meshes"
ASSET_TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
TEXTURE_ROOT = "/Game/Generated/Textures/Assets"
MATERIAL_ROOT = "/Game/Generated/Materials/Assets"


def package_file(object_path):
    return os.path.join(PROJECT, "Content", object_path[len("/Game/"):].split(".")[0] + ".uasset")


def has_absolute_path(object_path):
    with open(package_file(object_path), "rb") as handle:
        data = handle.read()
    absolute = PROJECT.replace("\\", "/").rstrip("/")
    return absolute.encode("utf-8") in data or absolute.replace("/", "\\").encode("utf-8") in data


def file_sha256(relative_path):
    """SHA-256 (hex) of a file given relative to the project, or None when it does not exist."""
    path = os.path.join(PROJECT, relative_path)
    if not os.path.isfile(path):
        return None
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def manifest_file_checks(manifest):
    """{check: passed} for the export and every baked map: each file exists and has the SHA-256 recorded with it."""
    def matches(relative_path, recorded):
        digest = file_sha256(relative_path)
        return digest is not None and digest == recorded

    checks = {"exportMatchesManifest": matches(manifest["export"], manifest.get("exportSha256"))}
    for key, entry in manifest.get("textures", {}).items():
        checks[f"texture{key}MatchesManifest"] = matches(entry["path"], entry.get("sha256"))
    return checks


def import_texture(asset, key, relative_path):
    folder = f"{TEXTURE_ROOT}/{asset}"
    name = os.path.splitext(os.path.basename(relative_path))[0]
    path = f"{folder}/{name}"
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    task = unreal.AssetImportTask()
    task.filename = os.path.join(PROJECT, relative_path)
    task.destination_path = folder
    task.destination_name = name
    task.automated = True
    task.replace_existing = True
    task.save = False
    task.factory = unreal.TextureFactory()  # Interchange would store the absolute source path (M12)
    ASSET_TOOLS.import_asset_tasks([task])
    texture = unreal.load_asset(path)
    if not isinstance(texture, unreal.Texture2D):
        return None
    if key == "Normal":
        texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
        texture.set_editor_property("srgb", False)
        texture.set_editor_property("flip_green_channel", True)
        texture.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD_NORMAL_MAP)
    elif key == "ORM":
        texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
        texture.set_editor_property("srgb", False)
        texture.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD)
    else:
        texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
        texture.set_editor_property("srgb", True)
        texture.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD)
    EAL.save_asset(path, only_if_is_dirty=False)
    return texture


def build_material(asset, textures, emissive_strength):
    """Lit material: BaseColor, ORM (R occlusion, G roughness, B metallic), Normal, Emissive x EmissiveStrength."""
    name = "M_" + asset.replace("SM_", "")
    path = f"{MATERIAL_ROOT}/{name}"
    if EAL.does_asset_exist(path):
        EAL.delete_asset(path)
    material = ASSET_TOOLS.create_asset(name, MATERIAL_ROOT, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)

    def sample(key, sampler, y):
        node = MEL.create_material_expression(material, unreal.MaterialExpressionTextureSample, -600, y)
        node.set_editor_property("texture", textures[key])
        node.set_editor_property("sampler_type", sampler)
        return node

    base = sample("BaseColor", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, -300)
    orm = sample("ORM", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS, 0)
    normal = sample("Normal", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, 300)
    emissive = sample("Emissive", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR, 600)
    strength = MEL.create_material_expression(material, unreal.MaterialExpressionScalarParameter, -600, 900)
    strength.set_editor_property("parameter_name", "EmissiveStrength")
    strength.set_editor_property("default_value", float(emissive_strength))
    multiply = MEL.create_material_expression(material, unreal.MaterialExpressionMultiply, -250, 700)
    MEL.connect_material_expressions(emissive, "RGB", multiply, "A")
    MEL.connect_material_expressions(strength, "", multiply, "B")
    ok = all((
        MEL.connect_material_property(base, "RGB", unreal.MaterialProperty.MP_BASE_COLOR),
        MEL.connect_material_property(orm, "R", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION),
        MEL.connect_material_property(orm, "G", unreal.MaterialProperty.MP_ROUGHNESS),
        MEL.connect_material_property(orm, "B", unreal.MaterialProperty.MP_METALLIC),
        MEL.connect_material_property(normal, "RGB", unreal.MaterialProperty.MP_NORMAL),
        MEL.connect_material_property(multiply, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR),
    ))
    MEL.layout_material_expressions(material)
    MEL.recompile_material(material)
    EAL.save_asset(path, only_if_is_dirty=False)
    return material, path, ok


def apply_textures(manifest, mesh, report):
    """Imports the manifest's baked maps, builds the material and assigns it to every slot of the mesh."""
    asset = manifest["asset"]
    textures, created = {}, []
    for key, entry in manifest["textures"].items():
        texture = import_texture(asset, key, entry["path"])
        report["checks"][f"texture{key}"] = texture is not None
        if texture is None:
            return
        textures[key] = texture
        created.append(texture.get_path_name())
    material, material_path, connected = build_material(asset, textures, manifest.get("emissiveStrength", 0.0))
    report["checks"]["materialConnected"] = connected
    for index in range(len(mesh.static_materials)):
        mesh.set_material(index, material)
    EAL.save_loaded_asset(mesh, only_if_is_dirty=False)
    created.append(material.get_path_name())
    report["material"] = material_path
    report["textures"] = {key: tex.get_path_name() for key, tex in textures.items()}
    report["checks"]["noAbsolutePathInTexturesOrMaterial"] = not any(has_absolute_path(path) for path in created)


def expected_bounds_cm(manifest):
    validation = next(iter(manifest["validation"].values()))
    bmin, bmax = validation["boundsMinM"], validation["boundsMaxM"]
    # Blender (x, y, z) m -> Unreal (x, -y, z) cm: the Y mirror makes min/max swap on that axis.
    return ([bmin[0] * 100.0, -bmax[1] * 100.0, bmin[2] * 100.0], [bmax[0] * 100.0, -bmin[1] * 100.0, bmax[2] * 100.0])


def close(a, b, extent):
    return abs(a - b) <= 0.01 * max(extent, 1.0) + 0.5


def import_one(manifest):
    asset = manifest["asset"]
    # Checked before the previous import is deleted: files that do not match the manifest keep the last good import.
    file_checks = manifest_file_checks(manifest)
    if not all(file_checks.values()):
        return {"asset": asset, "source": manifest["export"], "checks": file_checks, "passed": False}
    destination = f"{DESTINATION_ROOT}/{asset}"
    if EAL.does_directory_exist(destination):
        EAL.delete_directory(destination)
    task = unreal.AssetImportTask()
    task.filename = os.path.join(PROJECT, manifest["export"])
    task.destination_path = destination
    task.automated = True
    task.replace_existing = True
    task.save = True
    ASSET_TOOLS.import_asset_tasks([task])
    imported = list(task.imported_object_paths)
    meshes = [unreal.load_asset(path) for path in imported]
    meshes = [mesh for mesh in meshes if isinstance(mesh, unreal.StaticMesh)]
    report = {"asset": asset, "source": manifest["export"], "importedObjects": imported, "checks": dict(file_checks)}
    if not meshes:
        report["checks"]["staticMeshCreated"] = False
        report["passed"] = False
        return report
    mesh = meshes[0]
    # Generated meshes render through the classic pipeline: exact authored geometry (no Nanite fallback
    # simplification), translucency support for rings, and predictable cost on the audited iGPU (ADR-019).
    nanite = mesh.get_editor_property("nanite_settings")
    if nanite.enabled:
        nanite.enabled = False
        mesh.set_editor_property("nanite_settings", nanite)
    EAL.save_loaded_asset(mesh, only_if_is_dirty=False)
    report["nanite"] = False
    report["staticMesh"] = mesh.get_path_name()
    box = mesh.get_bounding_box()
    actual_min = [box.min.x, box.min.y, box.min.z]
    actual_max = [box.max.x, box.max.y, box.max.z]
    expected_min, expected_max = expected_bounds_cm(manifest)
    extents = [hi - lo for lo, hi in zip(expected_min, expected_max)]
    validation = next(iter(manifest["validation"].values()))
    triangles = mesh.get_num_triangles(0) if hasattr(mesh, "get_num_triangles") else None
    report["boundsCm"] = {"min": [round(v, 3) for v in actual_min], "max": [round(v, 3) for v in actual_max]}
    report["expectedBoundsCm"] = {"min": [round(v, 3) for v in expected_min], "max": [round(v, 3) for v in expected_max]}
    report["checks"]["staticMeshCreated"] = True
    report["checks"]["boundsAndAxes"] = all(close(a, e, x) for a, e, x in zip(actual_min, expected_min, extents)) and \
        all(close(a, e, x) for a, e, x in zip(actual_max, expected_max, extents))
    report["checks"]["materialSlots"] = len(mesh.static_materials) == validation["materialSlots"]
    # Triangle counts are verified by the RUE.Assets.GeneratedMeshes automation test in a fresh process:
    # here the mesh is still rebuilding asynchronously after the Nanite change, so render data is stale.
    report["trianglesAtImport"] = triangles
    if manifest.get("textures"):
        apply_textures(manifest, mesh, report)
    report["checks"]["noAbsolutePathInMesh"] = not has_absolute_path(mesh.get_path_name())
    report["passed"] = all(report["checks"].values())
    return report


def main():
    only = [name.strip() for name in os.environ.get("RUE_IMPORT_ASSETS", "").split(",") if name.strip()]
    manifests = []
    for path in sorted(glob.glob(os.path.join(PROJECT, "Art", "Manifests", "*.json"))):
        with open(path, encoding="utf-8") as handle:
            manifest = json.load(handle)
        if not only or manifest["asset"] in only:
            manifests.append(manifest)
    output = os.path.join(PROJECT, "Data", "Reports", "asset_import_report.json")
    kept = []
    if only and os.path.isfile(output):
        with open(output, encoding="utf-8") as handle:
            kept = [r for r in json.load(handle).get("assets", []) if r.get("asset") not in only]
    reports = [import_one(manifest) for manifest in manifests]
    for report in reports:
        unreal.log(f"RUE import {report['asset']}: {'PASS' if report['passed'] else 'FAIL'} {report.get('boundsCm')} checks={report['checks']}")
    os.makedirs(os.path.dirname(output), exist_ok=True)
    with open(output, "w", encoding="utf-8") as handle:
        json.dump({"script": "Tools/Unreal/import_assets.py", "version": SCRIPT_VERSION,
                   "engine": unreal.SystemLibrary.get_engine_version(), "assets": sorted(kept + reports, key=lambda r: r["asset"])}, handle, indent=2)
    unreal.log(f"RUE import report {output}: {sum(r['passed'] for r in reports)}/{len(reports)} passed")
    if not all(report["passed"] for report in reports):
        unreal.log_error("RUE asset import verification failed")


main()
