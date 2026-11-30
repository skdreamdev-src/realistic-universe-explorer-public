"""
Imports the Blender pipeline exports (Art/Manifests/*.json -> Art/Exports/*.glb) into
/Game/Generated/Meshes/<Asset>/ and verifies them in Unreal (BLENDER_PIPELINE.md steps 8-9).

Verification per asset: a StaticMesh was created; its bounding box equals the Blender bounds
(manifest boundsMin/MaxM) x 100 per axis within 1 % (+0.5 cm) - this checks unit scale and the
axis mapping (Blender +X forward / +Z up -> Unreal +X forward / +Z up; Blender +Y -> Unreal -Y);
material slot count matches the manifest. Triangle counts: RUE.Assets.GeneratedMeshes (fresh process).
Writes Data/Reports/asset_import_report.json. Run: Tools/Unreal/run_python.ps1 Tools/Unreal/import_assets.py
"""
import glob
import json
import os

import unreal

SCRIPT_VERSION = "1.0.0"
PROJECT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
DESTINATION_ROOT = "/Game/Generated/Meshes"
ASSET_TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
EAL = unreal.EditorAssetLibrary


def expected_bounds_cm(manifest):
    validation = next(iter(manifest["validation"].values()))
    bmin, bmax = validation["boundsMinM"], validation["boundsMaxM"]
    # Blender (x, y, z) m -> Unreal (x, -y, z) cm: the Y mirror makes min/max swap on that axis.
    return ([bmin[0] * 100.0, -bmax[1] * 100.0, bmin[2] * 100.0], [bmax[0] * 100.0, -bmin[1] * 100.0, bmax[2] * 100.0])


def close(a, b, extent):
    return abs(a - b) <= 0.01 * max(extent, 1.0) + 0.5


def import_one(manifest):
    asset = manifest["asset"]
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
    report = {"asset": asset, "source": manifest["export"], "importedObjects": imported, "checks": {}}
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
    report["passed"] = all(report["checks"].values())
    return report


def main():
    manifests = []
    for path in sorted(glob.glob(os.path.join(PROJECT, "Art", "Manifests", "*.json"))):
        with open(path, encoding="utf-8") as handle:
            manifests.append(json.load(handle))
    reports = [import_one(manifest) for manifest in manifests]
    for report in reports:
        unreal.log(f"RUE import {report['asset']}: {'PASS' if report['passed'] else 'FAIL'} {report.get('boundsCm')} checks={report['checks']}")
    output = os.path.join(PROJECT, "Data", "Reports", "asset_import_report.json")
    os.makedirs(os.path.dirname(output), exist_ok=True)
    with open(output, "w", encoding="utf-8") as handle:
        json.dump({"script": "Tools/Unreal/import_assets.py", "version": SCRIPT_VERSION,
                   "engine": unreal.SystemLibrary.get_engine_version(), "assets": reports}, handle, indent=2)
    unreal.log(f"RUE import report {output}: {sum(r['passed'] for r in reports)}/{len(reports)} passed")
    if not all(report["passed"] for report in reports):
        unreal.log_error("RUE asset import verification failed")


main()
