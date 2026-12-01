"""
Imports the M12 surface maps (Content/Data/Imagery/surface_maps.json -> Data/Imagery/*.jpg, written
by Tools/Data/build_imagery.py) as textures at the paths the file names, and verifies them.

Settings: sRGB colour, default (BC1) compression, World texture group with mipmaps, U wraps (longitude)
and V clamps (latitude). Checks per map: a Texture2D exists at the path, it is 4096 x 2048, and the
saved package names its source relative to the project (no absolute local path; the public mirror's
publication gate refuses those). Writes Data/Reports/texture_import_report.json.
Run: Tools/Unreal/run_python.ps1 Tools/Unreal/import_textures.py
"""
import json
import os

import unreal

SCRIPT_VERSION = "1.0.0"
PROJECT = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
ASSET_TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
EAL = unreal.EditorAssetLibrary


def import_map(entry):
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
    report = {"body": entry["bodyId"], "texture": entry["texture"], "image": entry["image"], "checks": {}}
    texture = unreal.load_asset(entry["texture"])
    if not isinstance(texture, unreal.Texture2D):
        report["checks"]["texture2DCreated"] = False
        report["passed"] = False
        return report
    texture.set_editor_property("srgb", True)
    texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
    texture.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD)
    texture.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_FROM_TEXTURE_GROUP)
    texture.set_editor_property("address_x", unreal.TextureAddress.TA_WRAP)
    texture.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
    # Sampled with explicit gradients from body-fixed coordinates (M_RueBody), which the streamer cannot
    # relate to mesh UVs: keep all mips resident (five 4096 x 2048 BC1 maps, ~11 MB each with mips).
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
    with open(os.path.join(PROJECT, "Content", "Data", "Imagery", "surface_maps.json"), encoding="utf-8") as handle:
        document = json.load(handle)
    results = [import_map(entry) for entry in document["maps"]]
    passed = sum(1 for result in results if result["passed"])
    out = {"script": "Tools/Unreal/import_textures.py", "version": SCRIPT_VERSION, "passed": passed, "total": len(results), "results": results}
    with open(os.path.join(PROJECT, "Data", "Reports", "texture_import_report.json"), "w", encoding="utf-8", newline="\n") as handle:
        json.dump(out, handle, indent=2)
        handle.write("\n")
    unreal.log(f"RUE texture import: {passed}/{len(results)} passed")
    if passed != len(results):
        unreal.log_error("RUE texture import: some maps failed (see Data/Reports/texture_import_report.json)")


main()
