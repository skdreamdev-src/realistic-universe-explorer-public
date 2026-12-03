"""
Offline regression tests for the tool fixes of the 2026-12-02 audit (findings F50, F53, F121, F122, F125; for
F53 only the crash-report folders are tested, the rest of the launch check needs a packaged game). Run:

    python -I Tools\\Data\\tests\\test_audit_tools.py

Nothing here uses the network, Blender or Unreal, and nothing in the repository is written:
- the data builder and its outputs are read as they are;
- the Blender toolkit is imported with stand-in bpy/bmesh/mathutils modules (only pure helpers are called);
- the Unreal import helpers are compiled from their source with stand-in engine objects;
- the PowerShell scripts run as copies in a temporary project. Blender is a .cmd stand-in, or a file that must
  never be started (a .ps1 that would leave a marker, an empty .exe that Windows refuses). Invoke-WebRequest is
  shadowed by a stand-in function (the harness refuses to run if the real cmdlet would be called);
- from package.ps1 only the launch check's crash-report code is taken (through the PowerShell parser) and run.
Each test's first docstring line is its ID (RUE.Audit.<Area>.<What>).
"""
import ast
import errno
import hashlib
import importlib.util
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import types
import unittest
from pathlib import Path
from unittest import mock

sys.dont_write_bytecode = True  # leave no __pycache__ beside the scripts under test

ROOT = Path(__file__).resolve().parents[3]
DATA_TOOLS = ROOT / "Tools" / "Data"
BLENDER_SCRIPTS = ROOT / "Tools" / "Blender" / "scripts"
IMPORT_ASSETS = ROOT / "Tools" / "Unreal" / "import_assets.py"
M14_SCRIPTS = ("make_spacecraft_explorer_v003.py", "make_space_station_v002.py", "make_asteroid_v002.py", "make_astronaut_v001.py",
               "make_rover_v001.py")
POWERSHELL = shutil.which("powershell") if sys.platform == "win32" else None
NEEDS_POWERSHELL = unittest.skipUnless(POWERSHELL, "needs Windows PowerShell 5.1 (the documented host of the scripts)")


def load_module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def sha256_bytes(data):
    return hashlib.sha256(data).hexdigest()


def functions_from_source(path, names, namespace):
    """Compiles only the named top-level functions of a script (whose module code needs an engine) into namespace."""
    tree = ast.parse(Path(path).read_text(encoding="utf-8"))
    wanted = [node for node in tree.body if isinstance(node, ast.FunctionDef) and node.name in names]
    missing = set(names) - {node.name for node in wanted}
    if missing:
        raise AssertionError(f"{Path(path).name} lacks {sorted(missing)}")
    exec(compile(ast.Module(body=wanted, type_ignores=[]), str(path), "exec"), namespace)
    return namespace


def run_powershell(script, *arguments, env=None, timeout=180):
    result = subprocess.run([POWERSHELL, "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File", str(script),
                             *[str(a) for a in arguments]], capture_output=True, env=env, timeout=timeout)
    output = (result.stdout + result.stderr).decode("utf-8", "replace")
    return result.returncode, output


def read_ps_log(path):
    """Windows PowerShell 5.1 writes '*>' redirections as UTF-16 with a BOM."""
    data = Path(path).read_bytes()
    return data.decode("utf-16") if data[:2] in (b"\xff\xfe", b"\xfe\xff") else data.decode("utf-8", "replace")


# --- F50 ---------------------------------------------------------------------------------------------------

class NamedStarConstellations(unittest.TestCase):
    """RUE.Audit.Data.NamedStarConstellations (F50): every named star carries its IAU constellation tag."""

    @classmethod
    def setUpClass(cls):
        cls.m8 = load_module("rue_audit_build_m8_data", DATA_TOOLS / "build_m8_data.py")

    def test_iau_abbreviations(self):
        """RUE.Audit.Data.IauAbbreviations: the 88 IAU abbreviations, including the ten with an inner capital."""
        self.assertEqual(len(self.m8.IAU_CONSTELLATIONS), 88)
        for abbreviation in ("CMa", "CMi", "CVn", "CrA", "CrB", "LMi", "PsA", "TrA", "UMa", "UMi", "Ori", "Sco", "Cen"):
            self.assertIn(abbreviation, self.m8.IAU_CONSTELLATIONS)

    def test_every_source_row_resolves(self):
        """RUE.Audit.Data.CsnConstellationColumn: the parse equals the fixed-width Con column on every star row."""
        star_row = re.compile(r"\s(\d+|_)\s+(\d+|_)\s+(\d+\.\d+)\s+(-?\d+\.\d+)\s+(\d{4}-\d{2}-\d{2})")  # as build_stars
        text = (ROOT / "Data" / "Sources" / "m8" / "iau_csn.txt").read_text(encoding="utf-8", errors="replace")
        rows = 0
        for line in text.splitlines():
            if line.startswith("#") or len(line) < 40 or not star_row.search(line):
                continue
            rows += 1
            self.assertEqual(self.m8.constellation_of(line), line[61:64].strip(), line[:18].strip())
        self.assertGreater(rows, 400)

    def test_shipped_named_stars_are_tagged(self):
        """RUE.Audit.Data.NamedStarTags: named_stars.json has a constellation tag on all 338 stars (Sirius: cma)."""
        dataset = json.loads((ROOT / "Content" / "Data" / "Catalogs" / "named_stars.json").read_text(encoding="utf-8"))
        tags = {record["id"]: record["tags"] for record in dataset["objects"]}
        self.assertEqual(len(tags), 338)
        lower = {abbreviation.lower() for abbreviation in self.m8.IAU_CONSTELLATIONS}
        for record_id, record_tags in tags.items():
            self.assertEqual(record_tags[:3], ["star", "named-star", "hipparcos"], record_id)
            self.assertEqual(len(record_tags), 4, record_id)
            self.assertIn(record_tags[3], lower, record_id)
        expected = {"hip.32349": "cma", "hip.54061": "uma", "hip.11767": "umi", "hip.113368": "psa", "hip.37279": "cmi",
                    "hip.63125": "cvn", "hip.76267": "crb", "hip.82273": "tra", "hip.27989": "ori", "hip.91262": "lyr"}
        for record_id, constellation in expected.items():
            self.assertEqual(tags[record_id][3], constellation, record_id)
        self.assertEqual(dataset["generator"]["version"], self.m8.VERSION)


# --- F122 (Blender side) -----------------------------------------------------------------------------------

class BakeStagedUntilValidated(unittest.TestCase):
    """RUE.Audit.Blender.BakeStagedUntilValidated (F122): maps reach Art/Textures only after validation."""

    @classmethod
    def setUpClass(cls):
        try:
            import numpy  # noqa: F401  (rue_pbr needs it at import)
        except ImportError as error:
            raise unittest.SkipTest(f"numpy is not installed: {error}")
        stand_ins = {}
        for name in ("bpy", "bmesh"):
            stand_ins[name] = types.ModuleType(name)
        mathutils = types.ModuleType("mathutils")
        mathutils.Matrix = type("Matrix", (), {})
        mathutils.Vector = type("Vector", (), {})
        stand_ins["mathutils"] = mathutils
        cls.saved_modules = {name: sys.modules.get(name) for name in (*stand_ins, "rue_assets_common")}
        sys.modules.update(stand_ins)
        sys.modules["rue_assets_common"] = load_module("rue_assets_common", BLENDER_SCRIPTS / "rue_assets_common.py")
        cls.pbr = load_module("rue_audit_rue_pbr", BLENDER_SCRIPTS / "rue_pbr.py")

    @classmethod
    def tearDownClass(cls):
        for name, module in cls.saved_modules.items():
            if module is None:
                sys.modules.pop(name, None)
            else:
                sys.modules[name] = module

    def stage_maps(self, root):
        """Writes four stand-in maps into the asset's staging folder under root; returns ({map: path}, texture folder)."""
        staging = Path(self.pbr.staging_dir(root, "SM_Test_LOD0"))
        staging.mkdir(parents=True)
        staged = {}
        for key in ("BaseColor", "ORM", "Normal", "Emissive"):
            staged[key] = str(staging / f"T_Test_{key}.png")
            Path(staged[key]).write_bytes(key.encode("ascii"))
        return staged, Path(root, "Art", "Textures", "SM_Test_LOD0")

    def assert_committed(self, staged, final, texture_dir):
        self.assertEqual(list(final), list(staged))
        for key, path in final.items():
            self.assertEqual(Path(path), texture_dir / f"T_Test_{key}.png")
            self.assertEqual(Path(path).read_bytes(), key.encode("ascii"))
            self.assertFalse(Path(staged[key]).exists())

    def test_staging_folder_is_ignored_and_outside_art(self):
        """RUE.Audit.Blender.StagingFolder: Saved/RueBakeStaging/<asset>, a folder git ignores."""
        staging = Path(self.pbr.staging_dir(str(ROOT), "SM_Test_LOD0"))
        self.assertEqual(staging.relative_to(ROOT).parts, ("Saved", "RueBakeStaging", "SM_Test_LOD0"))
        ignored = [line.strip() for line in (ROOT / ".gitignore").read_text(encoding="utf-8").splitlines()]
        self.assertIn("Saved/", ignored)

    def test_commit_moves_the_maps(self):
        """RUE.Audit.Blender.CommitTextures: the staged maps are moved (not copied) into the texture folder."""
        with tempfile.TemporaryDirectory() as temp:
            staged, texture_dir = self.stage_maps(temp)
            self.assert_committed(staged, self.pbr.commit_textures(staged, str(texture_dir)), texture_dir)

    def test_commit_across_volumes(self):
        """RUE.Audit.Blender.CommitAcrossVolumes: a rename refused across volumes (EXDEV, e.g. Saved/ on another drive)
        becomes a copy and delete; any other error is raised and the maps stay in staging."""
        cross_volume = OSError(errno.EXDEV, "The system cannot move the file to a different disk drive")
        with tempfile.TemporaryDirectory() as temp, mock.patch.object(os, "replace", side_effect=cross_volume):
            staged, texture_dir = self.stage_maps(temp)
            self.assert_committed(staged, self.pbr.commit_textures(staged, str(texture_dir)), texture_dir)
        denied = PermissionError(errno.EACCES, "Access is denied")
        with tempfile.TemporaryDirectory() as temp, mock.patch.object(os, "replace", side_effect=denied):
            staged, texture_dir = self.stage_maps(temp)
            with self.assertRaises(PermissionError):
                self.pbr.commit_textures(staged, str(texture_dir))
            self.assertTrue(all(Path(path).exists() for path in staged.values()))

    def test_scripts_bake_to_staging_and_commit_after_finish(self):
        """RUE.Audit.Blender.ScriptOrder: bake -> rue.finish -> commit_textures -> export, material, manifest."""
        for script in M14_SCRIPTS:
            with self.subTest(script=script):
                tree = ast.parse((BLENDER_SCRIPTS / script).read_text(encoding="utf-8"))
                main = next(node for node in tree.body if isinstance(node, ast.FunctionDef) and node.name == "main")
                calls = sorted((((node.lineno, node.col_offset), ast.unparse(node.func), node)
                                for node in ast.walk(main) if isinstance(node, ast.Call)), key=lambda call: call[0])
                first = {}
                for position, name, node in calls:
                    first.setdefault(name, (position, node))
                for name in ("pbr.bake_textures", "rue.finish", "pbr.commit_textures", "rue.export_glb", "pbr.apply_baked_material",
                             "rue.write_manifest"):
                    self.assertIn(name, first)
                bake = first["pbr.bake_textures"][1]
                self.assertTrue(ast.unparse(bake.args[2]).startswith("pbr.staging_dir("), ast.unparse(bake.args[2]))
                order = [first[name][0] for name in ("pbr.bake_textures", "rue.finish", "pbr.commit_textures")]
                self.assertEqual(order, sorted(order))
                for later in ("rue.export_glb", "pbr.apply_baked_material", "rue.write_manifest"):
                    self.assertLess(first["pbr.commit_textures"][0], first[later][0], later)


# --- F122 (Unreal side) ------------------------------------------------------------------------------------

class ReachedEngine(Exception):
    """Raised by the stand-in engine objects: the import went past the manifest check."""


class StandInEngine:
    def __init__(self):
        self.calls = []

    def __getattr__(self, name):
        def call(*args, **kwargs):
            self.calls.append(name)
            raise ReachedEngine(name)
        return call


class ImportChecksManifestHashes(unittest.TestCase):
    """RUE.Audit.Unreal.ImportChecksManifestHashes (F122): files that do not match the manifest are refused."""

    def make_asset(self, project):
        files = {"Art/Exports/SM_Test_LOD0.glb": b"glb v2", "Art/Textures/SM_Test_LOD0/T_Test_BaseColor.png": b"base v2",
                 "Art/Textures/SM_Test_LOD0/T_Test_ORM.png": b"orm v2"}
        for relative, data in files.items():
            Path(project, relative).parent.mkdir(parents=True, exist_ok=True)
            Path(project, relative).write_bytes(data)
        return {"asset": "SM_Test_LOD0", "export": "Art/Exports/SM_Test_LOD0.glb", "exportSha256": sha256_bytes(b"glb v2"),
                "textures": {"BaseColor": {"path": "Art/Textures/SM_Test_LOD0/T_Test_BaseColor.png", "sha256": sha256_bytes(b"base v2")},
                             "ORM": {"path": "Art/Textures/SM_Test_LOD0/T_Test_ORM.png", "sha256": sha256_bytes(b"orm v2")}}}

    def helpers(self, project, engine=None):
        engine = engine or StandInEngine()
        namespace = {"os": os, "hashlib": hashlib, "PROJECT": str(project), "DESTINATION_ROOT": "/Game/Generated/Meshes",
                     "EAL": engine, "ASSET_TOOLS": engine, "unreal": engine}
        return functions_from_source(IMPORT_ASSETS, ("file_sha256", "manifest_file_checks", "import_one"), namespace)

    def test_file_checks(self):
        """RUE.Audit.Unreal.ManifestFileChecks: export and maps against exportSha256 and textures[*].sha256."""
        with tempfile.TemporaryDirectory() as temp:
            manifest = self.make_asset(temp)
            checks = self.helpers(temp)["manifest_file_checks"]
            self.assertEqual(checks(manifest), {"exportMatchesManifest": True, "textureBaseColorMatchesManifest": True,
                                                "textureORMMatchesManifest": True})
            Path(temp, manifest["textures"]["ORM"]["path"]).write_bytes(b"orm v3, baked by a run that then failed")
            self.assertEqual(checks(manifest), {"exportMatchesManifest": True, "textureBaseColorMatchesManifest": True,
                                                "textureORMMatchesManifest": False})
            Path(temp, manifest["export"]).unlink()
            self.assertFalse(checks(manifest)["exportMatchesManifest"])
            self.assertFalse(checks({"asset": "SM_Test_LOD0", "export": manifest["export"]})["exportMatchesManifest"])

    def test_mismatch_keeps_the_previous_import(self):
        """RUE.Audit.Unreal.RefuseBeforeDelete: a mismatch fails the asset before anything is deleted or imported."""
        with tempfile.TemporaryDirectory() as temp:
            manifest = self.make_asset(temp)
            Path(temp, manifest["textures"]["BaseColor"]["path"]).write_bytes(b"newer atlas")
            engine = StandInEngine()
            report = self.helpers(temp, engine)["import_one"](manifest)
            self.assertEqual(engine.calls, [])
            self.assertFalse(report["passed"])
            self.assertFalse(report["checks"]["textureBaseColorMatchesManifest"])
            self.assertTrue(report["checks"]["exportMatchesManifest"])

    def test_matching_files_are_imported(self):
        """RUE.Audit.Unreal.ImportWhenMatching: matching files go on to the engine import."""
        with tempfile.TemporaryDirectory() as temp:
            manifest = self.make_asset(temp)
            engine = StandInEngine()
            with self.assertRaises(ReachedEngine):
                self.helpers(temp, engine)["import_one"](manifest)
            self.assertEqual(engine.calls[:1], ["does_directory_exist"])

    def test_repository_assets_match_their_manifests(self):
        """RUE.Audit.Unreal.RepositoryManifests: every committed export and baked map matches its manifest."""
        checks = self.helpers(ROOT)["manifest_file_checks"]
        manifests = sorted((ROOT / "Art" / "Manifests").glob("*.json"))
        self.assertGreater(len(manifests), 0)
        for path in manifests:
            manifest = json.loads(path.read_text(encoding="utf-8"))
            result = checks(manifest)
            self.assertTrue(all(result.values()), f"{manifest['asset']}: {result}")


# --- F121 --------------------------------------------------------------------------------------------------

STAND_IN_BLENDER = ("@echo off\r\n"
                    "echo RUE step before the error\r\n"
                    ">&2 echo Traceback (most recent call last):\r\n"
                    ">&2 echo   File \"make_demo_v001.py\", line 12, in ^<module^>\r\n"
                    ">&2 echo KeyError: 'demo'\r\n"
                    "echo RUE step after the error\r\n"
                    "exit /b 3\r\n")


@NEEDS_POWERSHELL
class RunBlenderKeepsStderr(unittest.TestCase):
    """RUE.Audit.Tools.RunBlenderKeepsStderr (F121): a traceback on stderr is logged and Blender's code returned."""

    def make_project(self, temp):
        """A temporary project with a copy of run_blender.ps1 and a stand-in asset script."""
        project = Path(temp)
        (project / "Tools" / "Blender").mkdir(parents=True)
        shutil.copy(ROOT / "Tools" / "Blender" / "run_blender.ps1", project / "Tools" / "Blender" / "run_blender.ps1")
        (project / "make_demo_v001.py").write_text("print('stand-in')\n", encoding="ascii")
        return project

    def run_wrapper(self, project, blender):
        env = dict(os.environ, RUE_BLENDER_EXE=str(blender))
        return run_powershell(project / "Tools" / "Blender" / "run_blender.ps1", project / "make_demo_v001.py", env=env)

    def test_traceback_logged_and_exit_code_kept(self):
        """RUE.Audit.Tools.RunBlenderTraceback: exit code 3, the whole traceback and the later output in the log."""
        with tempfile.TemporaryDirectory() as temp:
            project = self.make_project(temp)
            blender = project / "blender_stand_in.cmd"
            blender.write_bytes(STAND_IN_BLENDER.encode("ascii"))
            code, output = self.run_wrapper(project, blender)
            self.assertEqual(code, 3, output)
            log = read_ps_log(project / "Saved" / "Logs" / "RueBlender-make_demo_v001.log")
            for line in ("RUE step before the error", "Traceback (most recent call last):", 'File "make_demo_v001.py", line 12',
                         "KeyError: 'demo'", "RUE step after the error"):
                self.assertIn(line, log)
            self.assertIn("KeyError: 'demo'", output)
            self.assertIn("Blender exit code: 3", output)

    def test_not_a_program_is_refused(self):
        """RUE.Audit.Tools.RunBlenderRefusesNonPrograms: a folder, or a file that is not a program, fails with exit 1
        before anything is started (the .ps1 stand-in would leave a marker file if it ran)."""
        with tempfile.TemporaryDirectory() as temp:
            project = self.make_project(temp)
            folder = project / "Blender Foundation"
            folder.mkdir()
            not_a_program = project / "blender_stand_in.ps1"
            not_a_program.write_text("Set-Content -LiteralPath (Join-Path $PSScriptRoot 'ran.marker') -Value ran\n", encoding="ascii")
            for blender, message in ((folder, "Blender not found"), (not_a_program, "Blender must be a program file")):
                with self.subTest(blender=blender.name):
                    code, output = self.run_wrapper(project, blender)
                    self.assertEqual(code, 1, output)
                    self.assertIn(message, output)
                    self.assertFalse((project / "ran.marker").exists())
                    self.assertFalse((project / "Saved" / "Logs" / "RueBlender-make_demo_v001.log").exists())

    def test_program_that_cannot_start(self):
        """RUE.Audit.Tools.RunBlenderStartFailure: a program that cannot be started fails with exit 1, not 0."""
        with tempfile.TemporaryDirectory() as temp:
            project = self.make_project(temp)
            blender = project / "blender.exe"
            blender.write_bytes(b"")  # not a valid executable: Windows refuses to start it
            code, output = self.run_wrapper(project, blender)
            self.assertEqual(code, 1, output)
            self.assertIn("FAILED: Blender did not start", output)


# --- F125 --------------------------------------------------------------------------------------------------

# Runs a fetch script with Invoke-WebRequest shadowed by a stand-in: no network. Each request is logged as
# "<method>\t<URL>\t<OutFile>". -Mode ok writes a complete body; nolength too, but announces no Content-Length;
# short writes less than the Content-Length it announces (Windows PowerShell 5.1 reports such a body as a success);
# fail writes part of the body and then throws (an interrupted transfer). The projection, datum and unit pages
# (the scripts' temporary rue_imagery_*/rue_relief_* files) get a text that every excerpt pattern matches.
FAKE_WEB_HARNESS = r"""
param([string]$Script, [string]$RequestLog, [string]$Mode, [string]$Only, [string]$CacheDir, [switch]$UseCache)
$ErrorActionPreference = 'Stop'
$global:RueRequestLog = $RequestLog
$global:RueMode = $Mode
$global:RueExcerptText = 'The map is centered on 0 deg longitude. Available as either floating-point TIFFs in kilometers, relative to a radius ' +
    'of 1737.4 km. A seamless, true-color mosaic of every square kilometer. Pixels in the rectangular map cover equal increments of ' +
    'planetocentric latitude. The reference surface for all LRO data is a sphere of radius 1737.4 km. We smoothed the final DEM relative ' +
    'to a datum radius of 2439.4 km. Vertical Coordinate System Units Meters'
function global:Invoke-WebRequest {
    param([switch]$UseBasicParsing, [string]$Uri, [string]$OutFile, [int]$TimeoutSec, [string]$Method = 'Get', [switch]$PassThru)
    Add-Content -LiteralPath $global:RueRequestLog -Value "$Method`t$Uri`t$OutFile" -Encoding UTF8
    if ([IO.Path]::GetFileName($OutFile) -match '^rue_(imagery|relief)_\w+\.txt$') { [IO.File]::WriteAllText($OutFile, $global:RueExcerptText); return }
    $body = [Text.Encoding]::ASCII.GetBytes("stand-in download of $Uri")
    $headers = @{}
    if ($global:RueMode -ne 'nolength') { $headers['Content-Length'] = [string]$body.Length }
    $response = [pscustomobject]@{ Headers = $headers }
    if ($Method -eq 'Head') { return $response }
    if ($global:RueMode -eq 'ok' -or $global:RueMode -eq 'nolength') { [IO.File]::WriteAllBytes($OutFile, $body) }
    else {
        [IO.File]::WriteAllBytes($OutFile, [byte[]]$body[0..9])
        if ($global:RueMode -eq 'fail') { throw 'The connection was reset (stand-in)' }
    }
    if ($PassThru) { return $response }
}
if ((Get-Command Invoke-WebRequest).CommandType -ne 'Function') { throw 'the stand-in does not shadow Invoke-WebRequest' }
$arguments = @{ Only = @($Only) }
if ($CacheDir) { $arguments.CacheDir = $CacheDir }
if ($UseCache) { $arguments.UseCache = $true }
& $Script @arguments
"""


@NEEDS_POWERSHELL
class FetchScriptsKeepGoodFiles(unittest.TestCase):
    """RUE.Audit.Data.FetchKeepsGoodFiles (F125): no partial download is cached, kept or recorded."""

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.project = Path(self.temp.name)
        self.harness = self.project / "fake_web.ps1"
        self.harness.write_text(FAKE_WEB_HARNESS, encoding="ascii")
        self.requests = self.project / "requests.log"

    def tearDown(self):
        self.temp.cleanup()

    def copy_script(self, name):
        target = self.project / "Tools" / "Data" / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy(DATA_TOOLS / name, target)
        return target

    def run_fetch(self, script, mode, only, cache_dir=None, use_cache=False):
        """Runs a fetch script through the stand-in; returns (exit code, output, [(method, URL, OutFile path or None)])."""
        if self.requests.exists():
            self.requests.unlink()
        arguments = [script, "-RequestLog", self.requests, "-Mode", mode]
        if only:
            arguments += ["-Only", only]
        if cache_dir:
            arguments += ["-CacheDir", cache_dir]
        if use_cache:
            arguments.append("-UseCache")
        # The stand-in must be what the script calls: a refusal here would otherwise mean a real download.
        code, output = run_powershell(self.harness, *arguments)
        self.assertNotIn("does not shadow", output)
        requests = []
        if self.requests.exists():
            for line in self.requests.read_text(encoding="utf-8-sig").splitlines():
                if line:
                    method, url, out_file = line.split("\t")
                    requests.append((method, url, Path(out_file) if out_file else None))
        return code, output, requests

    def cache_case(self, script_name, kind, name, folder):
        """A temporary project whose manifest records name (a distinctive retrieval time), and its empty cache folder."""
        script = self.copy_script(script_name)
        real = json.loads((ROOT / "Data" / "Sources" / kind / "manifest.json").read_text(encoding="utf-8-sig"))
        good = b"complete source file " * 64
        entry = dict(next(f for f in real["files"] if f["name"] == name), sha256=sha256_bytes(good), bytes=len(good),
                     retrievedUtc="2026-01-02T03:04:05Z")
        manifest_path = self.project / "Data" / "Sources" / kind / "manifest.json"
        manifest_path.parent.mkdir(parents=True)
        manifest_path.write_text(json.dumps({"generatedBy": "test", "files": [entry]}), encoding="utf-8")
        cache_dir = self.project / "cache"
        cached = cache_dir / folder / name
        cached.parent.mkdir(parents=True)
        return types.SimpleNamespace(script=script, cache_dir=cache_dir, cached=cached, manifest_path=manifest_path, good=good, entry=entry,
                                     url=entry["url"])

    def manifest_entry(self, manifest_path, name):
        document = json.loads(manifest_path.read_text(encoding="utf-8-sig"))
        return next(f for f in document["files"] if f.get("name") == name or f.get("file", "").endswith("/" + name))

    def check_use_cache(self, script_name, kind, name, folder):
        case = self.cache_case(script_name, kind, name, folder)
        part = Path(str(case.cached) + ".part")
        fresh = f"stand-in download of {case.url}".encode("ascii")

        # A cached file that matches the manifest is kept with its entry, retrieval time included: no request at all.
        case.cached.write_bytes(case.good)
        code, output, requests = self.run_fetch(case.script, "fail", name, case.cache_dir, use_cache=True)
        self.assertEqual(code, 0, output)
        self.assertEqual(requests, [])
        self.assertIn(f"CACHED {name}", output)
        kept = self.manifest_entry(case.manifest_path, name)
        self.assertEqual((kept["sha256"], kept["bytes"], kept["retrievedUtc"]),
                         (case.entry["sha256"], case.entry["bytes"], case.entry["retrievedUtc"]))

        # A truncated cached file (an interrupted download) is fetched again through <file>.part; the manifest records
        # the new file and its new retrieval time.
        case.cached.write_bytes(case.good[:100])
        code, output, requests = self.run_fetch(case.script, "ok", name, case.cache_dir, use_cache=True)
        self.assertEqual(code, 0, output)
        self.assertEqual(requests, [("Head", case.url, None), ("Get", case.url, part)])
        self.assertEqual(case.cached.read_bytes(), fresh)
        entry = self.manifest_entry(case.manifest_path, name)
        self.assertEqual((entry["sha256"], entry["bytes"]), (sha256_bytes(fresh), len(fresh)))
        self.assertNotEqual(entry["retrievedUtc"], case.entry["retrievedUtc"])
        self.assertFalse(part.exists())

        # A server that announces no Content-Length: the download is kept, and a warning says its size is unchecked.
        case.cached.write_bytes(case.good[:100])
        code, output, _ = self.run_fetch(case.script, "nolength", name, case.cache_dir, use_cache=True)
        self.assertEqual(code, 0, output)
        self.assertIn("No Content-Length announced for", output)
        self.assertEqual(case.cached.read_bytes(), fresh)

        # A download shorter than its Content-Length, or one that fails, changes neither the cache nor the manifest.
        for mode, message in (("short", "Incomplete download"), ("fail", "connection was reset")):
            case.cached.write_bytes(case.good[:100])
            before = case.manifest_path.read_bytes()
            code, output, _ = self.run_fetch(case.script, mode, name, case.cache_dir, use_cache=True)
            self.assertNotEqual(code, 0, output)
            self.assertIn(message, output)
            self.assertEqual(case.cached.read_bytes(), case.good[:100])
            self.assertEqual(case.manifest_path.read_bytes(), before)
            self.assertFalse(part.exists())

    def check_unreadable_manifest(self, script_name, kind, name, folder, source_count):
        case = self.cache_case(script_name, kind, name, folder)
        case.cached.write_bytes(case.good)
        case.manifest_path.write_text('{"generatedBy": "test", "files": [\n<<<<<<< HEAD\n', encoding="utf-8")
        broken = case.manifest_path.read_bytes()
        # -UseCache and -Only need the old entries: they stop with a clear message, fetch nothing and change nothing.
        for only, use_cache in ((name, True), (name, False), (None, True)):
            with self.subTest(only=only, use_cache=use_cache):
                code, output, requests = self.run_fetch(case.script, "ok", only, case.cache_dir, use_cache=use_cache)
                self.assertNotEqual(code, 0, output)
                self.assertIn("Cannot read", output)
                self.assertEqual(requests, [])
                self.assertEqual(case.manifest_path.read_bytes(), broken)
                self.assertEqual(case.cached.read_bytes(), case.good)
        # A full fetch needs nothing from it: it warns, fetches every file and writes a new manifest.
        code, output, _ = self.run_fetch(case.script, "ok", None, case.cache_dir)
        self.assertEqual(code, 0, output)
        self.assertIn("Cannot read", output)
        document = json.loads(case.manifest_path.read_text(encoding="utf-8-sig"))
        self.assertEqual(len(document["files"]), source_count)
        self.assertEqual(case.cached.read_bytes(), f"stand-in download of {case.url}".encode("ascii"))

    def test_imagery_use_cache(self):
        """RUE.Audit.Data.ImageryUseCache: -UseCache verifies the cache against the manifest (size, SHA-256)."""
        self.check_use_cache("fetch_imagery_sources.ps1", "imagery", "moon_lroc_color_poles_4k.tif", "moon_lroc_color_poles_4k")

    def test_relief_use_cache(self):
        """RUE.Audit.Data.ReliefUseCache: -UseCache verifies the cache against the manifest (size, SHA-256)."""
        self.check_use_cache("fetch_relief_sources.ps1", "relief", "moon_lola_ldem_16.tif", "moon_lola_ldem_16_tif")

    def test_imagery_unreadable_manifest(self):
        """RUE.Audit.Data.ImageryUnreadableManifest: a broken manifest stops -UseCache and -Only; a full fetch rebuilds it."""
        self.check_unreadable_manifest("fetch_imagery_sources.ps1", "imagery", "moon_lroc_color_poles_4k.tif", "moon_lroc_color_poles_4k", 7)

    def test_relief_unreadable_manifest(self):
        """RUE.Audit.Data.ReliefUnreadableManifest: a broken manifest stops -UseCache and -Only; a full fetch rebuilds it."""
        self.check_unreadable_manifest("fetch_relief_sources.ps1", "relief", "moon_lola_ldem_16.tif", "moon_lola_ldem_16_tif", 4)

    def check_repository_download(self, script_name, kind, name):
        script = self.copy_script(script_name)
        target = self.project / "Data" / "Sources" / kind / name
        target.parent.mkdir(parents=True)
        target.write_bytes(b"previous complete file")
        manifest_path = target.parent / "manifest.json"
        manifest_path.write_text(json.dumps({"generatedBy": "test", "files": [
            {"file": f"Data/Sources/{kind}/{name}", "url": "https://example.invalid/old", "retrievedUtc": "2026-01-01T00:00:00Z",
             "sha256": sha256_bytes(b"previous complete file"), "bytes": 22}]}), encoding="utf-8")
        before = manifest_path.read_bytes()
        # Partial downloads go to the git-ignored Saved\RueDownloads\<kind>, never into the tracked source folder.
        part = self.project / "Saved" / "RueDownloads" / kind / (name + ".part")
        for mode, message in (("fail", "connection was reset"), ("short", "Incomplete download")):
            code, output, requests = self.run_fetch(script, mode, name)
            self.assertNotEqual(code, 0, output)
            self.assertIn(message, output)
            self.assertEqual([out_file for _, _, out_file in requests], [part])
            self.assertEqual(target.read_bytes(), b"previous complete file")
            self.assertEqual(manifest_path.read_bytes(), before)
            self.assertFalse(part.exists())
            self.assertEqual(sorted(path.name for path in target.parent.iterdir()), sorted([name, "manifest.json"]))
        code, output, requests = self.run_fetch(script, "ok", name)
        self.assertEqual(code, 0, output)
        method, url, out_file = requests[0]
        self.assertEqual((method, out_file), ("Get", part))
        self.assertEqual(target.read_bytes(), f"stand-in download of {url}".encode("ascii"))
        self.assertEqual(self.manifest_entry(manifest_path, name)["sha256"], sha256_bytes(target.read_bytes()))
        self.assertFalse(part.exists())

    def test_m8_interrupted_download(self):
        """RUE.Audit.Data.M8InterruptedDownload: a failed or cut-short download keeps the previous tracked file."""
        self.check_repository_download("fetch_m8_sources.ps1", "m8", "iers_leap_second.dat")

    def test_deep_sky_interrupted_download(self):
        """RUE.Audit.Data.DeepSkyInterruptedDownload: a failed or cut-short download keeps the previous tracked file."""
        self.check_repository_download("fetch_deep_sky_sources.ps1", "deep_sky", "montreal_wd_cooling_mass_0.60.txt")


# --- F53 ---------------------------------------------------------------------------------------------------

# Takes the launch check's crash-report code out of package.ps1 through the PowerShell parser (package.ps1 itself
# is not run) and exercises it on temporary folders.
LAUNCH_CHECK_HARNESS = r"""
param([string]$PackageScript, [string]$Temp)
$ErrorActionPreference = 'Stop'
$tokens = $null; $errors = $null
$ast = [System.Management.Automation.Language.Parser]::ParseFile($PackageScript, [ref]$tokens, [ref]$errors)
$crashDirsAst = $ast.Find({ param($n) $n -is [System.Management.Automation.Language.AssignmentStatementAst] -and $n.Left.Extent.Text -eq '$crashDirs' }, $true)
$newCrashesAst = $ast.Find({ param($n) $n -is [System.Management.Automation.Language.AssignmentStatementAst] -and $n.Left.Extent.Text -eq '$newCrashes' }, $true)
$functionAst = $ast.Find({ param($n) $n -is [System.Management.Automation.Language.FunctionDefinitionAst] -and $n.Name -eq 'Get-RueCrashReports' }, $true)
if (-not ($crashDirsAst -and $newCrashesAst -and $functionAst)) { Write-Output 'MISSING: launch-check crash-report code'; exit 2 }
$gameRoot = Join-Path $Temp 'game'
. ([scriptblock]::Create($crashDirsAst.Extent.Text))
$perUser = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'UniverseExplorer\Saved\Crashes'
$besideGame = Join-Path $gameRoot 'UniverseExplorer\Saved\Crashes'
if ($crashDirs -notcontains $perUser -or $crashDirs -notcontains $besideGame) { Write-Output "NOT WATCHED: $($crashDirs -join '; ')"; exit 3 }
$crashDirs = @((Join-Path $Temp 'game\UniverseExplorer\Saved\Crashes'), (Join-Path $Temp 'user\UniverseExplorer\Saved\Crashes'))
. ([scriptblock]::Create($functionAst.Extent.Text))
New-Item -ItemType Directory -Force (Join-Path $crashDirs[1] 'UECC-old') | Out-Null
$crashesBefore = @(Get-RueCrashReports)
. ([scriptblock]::Create($newCrashesAst.Extent.Text))
if ($newCrashes.Count -ne 0) { Write-Output "FALSE REPORT: $($newCrashes -join ', ')"; exit 4 }
Remove-Item -LiteralPath (Join-Path $crashDirs[1] 'UECC-old')
New-Item -ItemType Directory -Force (Join-Path $crashDirs[1] 'UECC-new'), (Join-Path $crashDirs[0] 'UECC-dev') | Out-Null
. ([scriptblock]::Create($newCrashesAst.Extent.Text))
if ($newCrashes.Count -ne 2) { Write-Output "MISSED: $($newCrashes -join ', ')"; exit 5 }
Write-Output 'OK'
"""


@NEEDS_POWERSHELL
class LaunchCheckCrashReports(unittest.TestCase):
    """RUE.Audit.Tools.LaunchCheckCrashReports (F53): the launch check sees Shipping's per-user crash reports."""

    def test_crash_folders(self):
        """RUE.Audit.Tools.LaunchCheckCrashFolders: both folders watched; new reports found by name, not by count."""
        with tempfile.TemporaryDirectory() as temp:
            harness = Path(temp, "launch_check.ps1")
            harness.write_text(LAUNCH_CHECK_HARNESS, encoding="ascii")
            code, output = run_powershell(harness, ROOT / "Tools" / "package.ps1", Path(temp, "folders"))
        self.assertEqual(code, 0, output)
        self.assertIn("OK", output)


# --- F53, F121, F125: the edited PowerShell scripts parse ---------------------------------------------------

PARSE_CHECK = r"""
$failed = 0
foreach ($path in $args) {
    $tokens = $null; $errors = $null
    [void][System.Management.Automation.Language.Parser]::ParseFile($path, [ref]$tokens, [ref]$errors)
    foreach ($e in $errors) { Write-Output ('{0}:{1}: {2}' -f $path, $e.Extent.StartLineNumber, $e.Message); $failed++ }
}
exit $failed
"""


@NEEDS_POWERSHELL
class PowerShellScriptsParse(unittest.TestCase):
    """RUE.Audit.Tools.PowerShellScriptsParse: the edited scripts parse in Windows PowerShell 5.1 (not run)."""

    def test_parse(self):
        """RUE.Audit.Tools.ScriptsParse: package.ps1, run_blender.ps1 and the four fetch scripts."""
        scripts = [ROOT / "Tools" / "package.ps1", ROOT / "Tools" / "Blender" / "run_blender.ps1"] + \
                  [DATA_TOOLS / name for name in ("fetch_imagery_sources.ps1", "fetch_relief_sources.ps1", "fetch_m8_sources.ps1",
                                                  "fetch_deep_sky_sources.ps1")]
        with tempfile.TemporaryDirectory() as temp:
            checker = Path(temp, "parse_check.ps1")
            checker.write_text(PARSE_CHECK, encoding="ascii")
            code, output = run_powershell(checker, *scripts)
        self.assertEqual(code, 0, output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
