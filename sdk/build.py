"""Builds apps into packages that the controller installs: python sdk/build.py [APP_FOLDER...] [--out FOLDER]

Each app folder has an app.json and C++ files. Without folders, builds all of this repository's apps/."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import argparse
import io
import json
import os
import re
import subprocess
import sys
import tarfile
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from toolchain import arduino_json, emscripten, root

# Also enforced by the board (src/apps/AppPackage.cpp, WasmApp.cpp)
MAX_PACKAGE = 256 * 1024
MAX_MEMORY = 512 * 1024
FLAGS = [
    "-std=c++17", "-Oz", "-flto", "-fno-exceptions", "-fno-rtti", "-Wall", "-DARDUINOJSON_USE_LONG_LONG=1",
    # What the board's WebAssembly runtime can do (lib/wamr/library.json)
    "-mno-simd128", "-mbulk-memory", "-msign-ext", "-mnontrapping-fptoint",
]
LINK = [
    "--no-entry", "-sSTANDALONE_WASM", "-sFILESYSTEM=0", "-sMALLOC=emmalloc", "-sSTACK_SIZE=16384",
    "-sINITIAL_MEMORY=131072", "-sALLOW_MEMORY_GROWTH", f"-sMAXIMUM_MEMORY={MAX_MEMORY}",
    # Rather an app that stops than one that carries on with a null pointer
    "-sABORTING_MALLOC=1", "-sWARN_ON_UNDEFINED_SYMBOLS=0",
]


def build(folder, out, compiler, json_include):
    about = json.loads((folder / "app.json").read_text(encoding="utf-8"))
    if not re.fullmatch(r"\d+\.\d+\.\d+", about["version"]):
        raise SystemExit(f"{folder}/app.json: version has to look like 1.2.3")
    sdk = root / "sdk"
    sources = [*sorted(folder.rglob("*.cpp")), *sorted((sdk / "src").rglob("*.cpp"))]
    with tempfile.TemporaryDirectory() as temporary:
        wasm = Path(temporary) / "app.wasm"
        subprocess.run([compiler, *FLAGS, *LINK, f"-I{sdk / 'include'}", f"-I{folder}", f"-I{json_include}",
                        *map(str, sources), "-o", str(wasm)], check=True)
        described = subprocess.run(["node", str(sdk / "describe.mjs"), str(wasm)], capture_output=True, text=True, encoding="utf-8")
        if described.returncode:
            raise SystemExit(f"{folder.name}: {described.stderr}")
        manifest = json.loads(described.stdout)
        code = wasm.read_bytes()

    # What the app says about itself, then what app.json adds
    manifest = {"id": manifest["id"], "name": manifest["name"], "version": about["version"], "api": manifest["api"],
                "description": about.get("description", ""), "icon": about.get("icon", ""), "tint": about.get("tint", ""),
                "permissions": {"hosts": about.get("hosts", []), "lan": about.get("lan", "")},
                "schema": manifest["schema"], "config": manifest["config"]}
    # The rest of what a board refuses (AppPackage::readManifest), told here rather than after publishing
    hosts = manifest["permissions"]["hosts"]
    if len(hosts) > 8 or not all(re.fullmatch(r"[a-z0-9.-]+", host) for host in hosts):
        raise SystemExit(f"{folder}/app.json: hosts takes up to 8 names like api.example.com, in lower case and without https://")
    if not 0 < len(manifest["name"].encode()) <= 32:
        raise SystemExit(f"{folder.name}: the app's name() may have up to 32 bytes")
    if len(json.dumps(manifest["config"], ensure_ascii=False, separators=(",", ":")).encode()) > 1500:
        raise SystemExit(f"{folder.name}: the settings' defaults are too large")
    if len(manifest["schema"]) > 32:
        raise SystemExit(f"{folder.name}: an app may have up to 32 settings")
    if not re.fullmatch(r"[a-z0-9][a-z0-9-]{0,31}", manifest["id"]):
        raise SystemExit(f"{folder.name}: the app's id() may only have a-z, 0-9 and -, and at most 32 of them")
    lan = manifest["permissions"]["lan"]
    if lan and manifest["config"].get(lan):
        raise SystemExit(f"{folder.name}: the setting {lan} has to be empty at first, as the user gives the address")
    if lan and not any(field["key"] == lan and field["type"] == "text" for field in manifest["schema"]):
        raise SystemExit(f"{folder}/app.json: lan has to name a text setting, which {lan} isn't")

    package = io.BytesIO()
    # The same sources give the same package: no times, names or modes of this computer
    with tarfile.open(fileobj=package, mode="w", format=tarfile.USTAR_FORMAT) as tar:
        for name, data in (("manifest.json", json.dumps(manifest, ensure_ascii=False, separators=(",", ":")).encode()),
                           ("app.wasm", code)):
            entry = tarfile.TarInfo(name)
            entry.size = len(data)
            tar.addfile(entry, io.BytesIO(data))
    # tarfile pads to 10 KB. Two empty blocks end an archive just as well
    end = sum(512 + -(-size // 512) * 512 for size in (len(json.dumps(manifest, ensure_ascii=False, separators=(",", ":")).encode()), len(code)))
    data = package.getvalue()[:end + 1024]
    if len(data) > MAX_PACKAGE:
        raise SystemExit(f"{folder.name}: the package has {len(data):,} bytes, more than the {MAX_PACKAGE:,} a board takes")
    target = out / f"{manifest['id']}.tar"
    target.write_bytes(data)
    print(f"{target}: {manifest['name']} {manifest['version']}, {len(data):,} bytes")
    return target


def build_all(folders, out):
    compiler, json_include = emscripten(), arduino_json()
    out.mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        return list(pool.map(lambda folder: build(folder, out, compiler, json_include), folders))


def own_apps():
    return sorted(path.parent for path in (root / "apps").glob("*/app.json"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folders", nargs="*", type=Path)
    parser.add_argument("--out", type=Path, default=root / "apps/dist")
    options = parser.parse_args()
    # Windows' shells pass on apps/* as it is, which may match other files as well
    folders = [match for given in options.folders for match in (
        [found for found in sorted(given.parent.glob(given.name)) if (found / "app.json").exists()] if "*" in given.name else [given])]
    # Other shells have done that already, so only what can't be an app is left out
    folders = [folder.resolve() for folder in folders if len(folders) == 1 or not (folder.is_file() or folder.name in ("dist", "factory"))]
    missing = [str(folder) for folder in folders if not (folder / "app.json").exists()]
    if missing or (options.folders and not folders):
        raise SystemExit(f"No app.json in {', '.join(missing) or ' '.join(map(str, options.folders))}")
    build_all(folders or own_apps(), options.out)
