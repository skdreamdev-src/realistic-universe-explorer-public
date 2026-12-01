"""
Imports the M12 surface maps (Content/Data/Imagery/surface_maps.json -> Data/Imagery/*.jpg, written
by Tools/Data/build_imagery.py) and the M13 relief slope maps (Content/Data/Imagery/relief_maps.json ->
Data/Imagery/*_relief_*.png, written by Tools/Data/build_relief.py) as textures at the paths the files
name, and verifies them.

Settings: surface maps are sRGB colour with default (BC1) compression; slope maps are linear BC5 normal
maps (R and G kept). Both: World texture groups with mipmaps, U wraps (longitude) and V clamps (latitude). Checks per map: a Texture2D exists at the path, it is 4096 x 2048, and the
saved package names its source relative to the project (no absolute local path; the public mirror's
publication gate refuses those). Writes Data/Reports/texture_import_report.json.
Run: Tools/Unreal/run_python.ps1 Tools/Unreal/import_textures.py
"""
import json
import os

import unreal

SCRIPT_VERSION = "1.1.0"  # 1.1.0 (M13): relief slope maps
PROJECT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
ASSET_TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
EAL = unreal.EditorAssetLibrary


def import_map(entry, kind="surface"):
    """kind: "surface" (colour map) or "relief" (slope map). Relief entries name their texture and image
    under normalTexture / normalImage; they are normalised here to texture / image."""
    if kind == "relief":
        entry = dict(entry, texture=entry["normalTexture"], image=entry["normalImage"])
    package_path, name = entry["texture"].rsplit("/", 1)
    if EAL.does_asset_exist(entry["texture"]):
        EAL.delete_asset(entry["texture"])
    task = unreal.AssetImportTask()
    task.filename = os.path.join(PROJECT, entry["image"])
    task.destination_path = package_path
    task.destination_name = name
    task.automated = True
    task.replace_existing = True
    task.save = False
    # The classic texture factory records the source relative to the project; the Interchange importer
    # would also store node IDs containing the absolute path of the image.
    task.factory = unreal.TextureFactory()
    ASSET_TOOLS.import_asset_tasks([task])
    report = {"body": entry["bodyId"], "kind": kind, "texture": entry["texture"], "image": entry["image"], "checks": {}}
    texture = unreal.load_asset(entry["texture"])
    if not isinstance(texture, unreal.Texture2D):
        report["checks"]["texture2DCreated"] = False
        report["passed"] = False
        return report
    if kind == "relief":
        # Encoded slopes, not colours: linear, BC5 (two channels, ~8 bits each), no green flip.
        texture.set_editor_property("srgb", False)
        texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
        texture.set_editor_property("flip_green_channel", False)
        texture.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD_NORMAL_MAP)
    else:
        texture.set_editor_property("srgb", True)
        texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
        texture.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD)
    texture.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_FROM_TEXTURE_GROUP)
    texture.set_editor_property("address_x", unreal.TextureAddress.TA_WRAP)
    texture.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
    # Sampled with explicit gradients from body-fixed coordinates (M_RueBody), which the streamer cannot
    # relate to mesh UVs: keep all mips resident (five 4096 x 2048 BC1 maps, ~11 MB each with mips, and
    # three BC5 slope maps, ~11 MB each).
    texture.set_editor_property("never_stream", True)
    EAL.save_asset(entry["texture"], only_if_is_dirty=False)
    report["checks"]["texture2DCreated"] = True
    report["checks"]["size"] = [texture.blueprint_get_size_x(), texture.blueprint_get_size_y()]
    report["checks"]["size4096x2048"] = report["checks"]["size"] == [4096, 2048]
    package_file = os.path.join(PROJECT, "Content", entry["texture"][len("/Game/"):] + ".uasset")
    with open(package_file, "rb") as handle:
        data = handle.read()
    absolute = PROJECT.replace("\\", "/").rstrip("/")
    report["checks"]["noAbsoluteSourcePath"] = absolute.encode("utf-8") not in data and absolute.replace("/", "\\").encode("utf-8") not in data
    report["passed"] = all(value for key, value in report["checks"].items() if isinstance(value, bool))
    return report


def main():
    # RUE_IMPORT_KINDS=relief (or surface) imports one kind and keeps the other's previous report entries,
    # so unchanged textures are not regenerated.
    kinds = [k.strip() for k in os.environ.get("RUE_IMPORT_KINDS", "surface,relief").split(",") if k.strip()]
    report_path = os.path.join(PROJECT, "Data", "Reports", "texture_import_report.json")
    results = []
    if os.path.isfile(report_path):
        with open(report_path, encoding="utf-8") as handle:
            results = [r for r in json.load(handle).get("results", []) if r.get("kind", "surface") not in kinds]
    for file_name, kind in (("surface_maps.json", "surface"), ("relief_maps.json", "relief")):
        if kind not in kinds:
            continue
        with open(os.path.join(PROJECT, "Content", "Data", "Imagery", file_name), encoding="utf-8") as handle:
            document = json.load(handle)
        results += [import_map(entry, kind) for entry in document["maps"]]
    passed = sum(1 for result in results if result["passed"])
    out = {"script": "Tools/Unreal/import_textures.py", "version": SCRIPT_VERSION, "passed": passed, "total": len(results), "results": results}
    with open(report_path, "w", encoding="utf-8", newline="\n") as handle:
        json.dump(out, handle, indent=2)
        handle.write("\n")
    unreal.log(f"RUE texture import: {passed}/{len(results)} passed")
    if passed != len(results):
        unreal.log_error("RUE texture import: some maps failed (see Data/Reports/texture_import_report.json)")


main()
