"""Compile the firmware apps for the standalone browser simulator."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import json
import os
import re
import shutil
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
os.chdir(root)
compiler = shutil.which("em++")
if not compiler and os.name == "nt":
    local = Path(os.environ["LOCALAPPDATA"]) / "MatrixEmSDK/upstream/emscripten/em++.bat"
    if local.exists():
        compiler = str(local)
if not compiler:
    raise SystemExit("Activate Emscripten first (see README.md).")

# CI installs the version in this file too, so everyone builds the same simulator
wanted = Path("simulator/emscripten-version").read_text().strip()
found = subprocess.run([compiler, "-dumpversion"], check=True, capture_output=True, text=True).stdout.strip()
if found != wanted:
    raise SystemExit(f"The simulator needs Emscripten {wanted}, but {compiler} is {found} (see README.md).")

# The simulator has to use the board's ArduinoJson, so platformio.ini must pin a single version
pins = set(re.findall(r"^\s*bblanchon/ArduinoJson\s*@\s*(\S+)", Path("platformio.ini").read_text(encoding="utf-8"), re.M))
if len(pins) != 1:
    raise SystemExit(f"platformio.ini must pin one ArduinoJson version, found: {sorted(pins) or 'none'}")
pin = pins.pop()
library = Path(".pio/libdeps/native/ArduinoJson")


def installed():
    manifest = library / "library.json"
    return json.loads(manifest.read_text(encoding="utf-8"))["version"] if manifest.exists() else None


if installed() != pin:
    # Left by an older pin. PlatformIO would keep it next to the new one
    shutil.rmtree(library, ignore_errors=True)
    # Only this library: installing the whole environment would download its platform as well
    subprocess.run(["pio", "pkg", "install", "-e", "native", "--no-save",
                    "-l", f"bblanchon/ArduinoJson@{pin}"], check=True)
    if installed() != pin:
        raise SystemExit(f"PlatformIO did not install ArduinoJson {pin} in {library}.")

out = Path("ui/simulator/generated/matrix.mjs")
out.parent.mkdir(parents=True, exist_ok=True)
apps = "AppManager AppSettings PeriodicTask ClockApp TextApp WeatherApp WeatherIcons F1App F1Timing F1Events F1Look F1Screens F1Season F1SeasonFeed"
display = "IDisplay Font5x7 Font4x5 Text ScrollingText Shapes Hub75Display FrameMirror FrameStats Orientation QrCode TestPattern"
system = "Config RestartPolicy SystemManager SystemSettings net/WifiSetup net/WifiStore sensors/AutoOrientation"
sources = [
    "simulator/main.cpp", "simulator/F1Sessions.cpp", "simulator/F1SeasonData.cpp", "simulator/Tasks.cpp", "simulator/faults.cpp",
    "simulator/storage.cpp", "simulator/boot.cpp",
    *(path.as_posix() for path in Path("simulator/esp_qrcode").glob("*.c")),
    *(f"src/apps/{name}.cpp" for name in apps.split()),
    *(f"src/display/{name}.cpp" for name in display.split()),
    *(f"src/{name}.cpp" for name in system.split()),
]


def compile_source(source):
    target = Path(objects) / (source.replace("/", "_") + ".o")
    language = ["-x", "c"] if source.endswith(".c") else ["-std=c++17"]
    subprocess.run([
        compiler, *language, "-O2", "-Isimulator/include", "-Iinclude", f"-I{library / 'src'}",
        "-Isimulator/esp_qrcode", "-c", source, "-o", str(target)
    ], check=True)
    return str(target)


# em++ compiles files one after another, so start one per processor
with tempfile.TemporaryDirectory() as objects, ThreadPoolExecutor(os.cpu_count()) as pool:
    subprocess.run([
        compiler, "-O2", *pool.map(compile_source, sources),
        "--no-entry", "-sMODULARIZE", "-sSINGLE_FILE", "-sENVIRONMENT=web",
        "-sEXPORTED_RUNTIME_METHODS=ccall,HEAPU8", "-sEXPORTED_FUNCTIONS=_malloc", "-Wl,--wrap=time",
        # Lets tasks and delay() wait, see Tasks.cpp and boot.cpp. Instrumenting every function that calls through a pointer
        # would double the WebAssembly, so the ones on the way into a job, and the one
        # that starts boot.cpp's fiber, are listed instead
        "-sASYNCIFY", "-sASYNCIFY_IMPORTS=leaveTask", "-sASYNCIFY_IGNORE_INDIRECT",
        "-sASYNCIFY_ADD=dynCall_vi,taskMain,PeriodicTask::*",
        # Recorded F1 replies can be larger than the default 16 MB of memory
        "-sALLOW_MEMORY_GROWTH",
        "-o", str(out)
    ], check=True)
