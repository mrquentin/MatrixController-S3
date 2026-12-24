"""Compile the firmware apps for the standalone browser simulator."""
from pathlib import Path
import os
import shutil
import subprocess

root = Path(__file__).resolve().parents[1]
os.chdir(root)
compiler = shutil.which("em++")
if not compiler and os.name == "nt":
    local = Path(os.environ["LOCALAPPDATA"]) / "MatrixEmSDK/upstream/emscripten/em++.bat"
    if local.exists():
        compiler = str(local)
if not compiler:
    raise SystemExit("Activate Emscripten first (see README.md).")

headers = Path(".pio/libdeps/native/ArduinoJson/src")
if not (headers / "ArduinoJson.h").exists():
    subprocess.run(["pio", "pkg", "install", "-e", "native"], check=True)

out = Path("ui/simulator/generated/matrix.mjs")
out.parent.mkdir(parents=True, exist_ok=True)
apps = "AppManager AppSettings ClockApp TextApp WeatherApp WeatherIcons F1App F1Timing"
display = "IDisplay Font5x7 Text ScrollingText Shapes"
subprocess.run([
    compiler, "-std=c++17", "-O2", "-Isimulator/include", "-Iinclude", f"-I{headers}",
    "simulator/main.cpp",
    *(f"src/apps/{name}.cpp" for name in apps.split()),
    *(f"src/display/{name}.cpp" for name in display.split()),
    "--no-entry", "-sMODULARIZE", "-sSINGLE_FILE", "-sENVIRONMENT=web",
    "-sEXPORTED_RUNTIME_METHODS=ccall,HEAPU8", "-Wl,--wrap=time",
    "-o", str(out)
], check=True)
