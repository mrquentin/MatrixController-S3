"""Compile the firmware apps for the standalone browser simulator."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
os.chdir(root)
sys.path.insert(0, str(root / "sdk"))
from build import build_all, own_apps
from embed import write_header
from toolchain import arduino_json, emscripten

compiler = emscripten()
library = arduino_json()

# The simulator runs the same packages as a board, made from apps/ as it is now
packages = build_all(own_apps(), root / "apps/dist")
# For ui/simulator/packages.test.ts: does everything that an app shouldn't
build_all([root / "simulator/test-app"], root / "ui/simulator/generated")

out = Path("ui/simulator/generated/matrix.mjs")
out.parent.mkdir(parents=True, exist_ok=True)
apps = "AppManager AppNetwork AppPackage ClockApp CrashGuard FactoryApps WasmApp"
shared = "AppSettings IDisplay ScrollingText Text"
display = "Font5x7 Text Shapes Hub75Display FrameMirror FrameStats Orientation QrCode TestPattern"
system = "Config RestartPolicy SystemManager SystemSettings net/WifiSetup net/WifiStore sensors/AutoOrientation"
sources = [
    "simulator/main.cpp", "simulator/F1Sessions.cpp", "simulator/F1SeasonData.cpp", "simulator/Tasks.cpp", "simulator/faults.cpp",
    "simulator/storage.cpp", "simulator/boot.cpp",
    *(path.as_posix() for path in Path("simulator/esp_qrcode").glob("*.c")),
    *(path.as_posix() for path in Path("lib/wamr/src").rglob("*.c")),
    *(f"src/apps/{name}.cpp" for name in apps.split()),
    *(f"sdk/src/{name}.cpp" for name in shared.split()),
    *(f"src/display/{name}.cpp" for name in display.split()),
    *(f"src/{name}.cpp" for name in system.split()),
]


wamr = [f"-Ilib/wamr/src/core/{folder}" for folder in (
    "iwasm/include", "shared/platform/matrix", "shared/platform/include", "shared/utils", "shared/mem-alloc",
    "iwasm/common", "iwasm/interpreter")]


def compile_source(source):
    target = Path(objects) / (source.replace("/", "_") + ".o")
    language = ["-x", "c"] if source.endswith(".c") else ["-std=c++17"]
    if source.startswith("lib/wamr/"):
        language += ["-w", *wamr]
    subprocess.run([
        compiler, *language, "-O2", "-Isimulator/include", f"-I{objects}", "-Iinclude", "-Isdk/include", wamr[0], f"-I{library}",
        "-Isimulator/esp_qrcode", "-c", source, "-o", str(target)
    ], check=True)
    return str(target)


# em++ compiles files one after another, so start one per processor
with tempfile.TemporaryDirectory() as objects, ThreadPoolExecutor(os.cpu_count()) as pool:
    write_header(packages, Path(objects) / "factory/FactoryPackages.h")
    subprocess.run([
        compiler, "-O2", *pool.map(compile_source, sources),
        "--no-entry", "-sMODULARIZE", "-sSINGLE_FILE", "-sENVIRONMENT=web",
        "-sEXPORTED_RUNTIME_METHODS=ccall,HEAPU8", "-sEXPORTED_FUNCTIONS=_malloc", "-Wl,--wrap=time",
        # Lets tasks and delay() wait, see Tasks.cpp and boot.cpp. Instrumenting every function that calls through a pointer
        # would double the WebAssembly, so the ones on the way into a job, and the one
        # that starts boot.cpp's fiber, are listed instead
        "-sASYNCIFY", "-sASYNCIFY_IMPORTS=leaveTask", "-sASYNCIFY_IGNORE_INDIRECT",
        "-sASYNCIFY_ADD=dynCall_vi,taskMain,AppNetwork::*",
        # Recorded F1 replies can be larger than the default 16 MB of memory
        "-sALLOW_MEMORY_GROWTH",
        "-o", str(out)
    ], check=True)
