"""What the simulator and the apps are both compiled with."""
from pathlib import Path
import json
import os
import re
import shutil
import subprocess

root = Path(__file__).resolve().parents[1]


def emscripten():
    """The em++ to use. CI installs the version in this file too, so everyone builds the same."""
    compiler = shutil.which("em++")
    if not compiler and os.name == "nt":
        local = Path(os.environ["LOCALAPPDATA"]) / "MatrixEmSDK/upstream/emscripten/em++.bat"
        if local.exists():
            compiler = str(local)
    if not compiler:
        raise SystemExit("Activate Emscripten first (see README.md).")
    wanted = (root / "simulator/emscripten-version").read_text().strip()
    found = subprocess.run([compiler, "-dumpversion"], check=True, capture_output=True, text=True).stdout.strip()
    if found != wanted:
        raise SystemExit(f"This needs Emscripten {wanted}, but {compiler} is {found} (see README.md).")
    return compiler


def arduino_json():
    """The include folder of the ArduinoJson that the board uses, so platformio.ini must pin a single version."""
    pins = set(re.findall(r"^\s*bblanchon/ArduinoJson\s*@\s*(\S+)", (root / "platformio.ini").read_text(encoding="utf-8"), re.M))
    if len(pins) != 1:
        raise SystemExit(f"platformio.ini must pin one ArduinoJson version, found: {sorted(pins) or 'none'}")
    pin = pins.pop()
    library = root / ".pio/libdeps/native/ArduinoJson"

    def installed():
        manifest = library / "library.json"
        return json.loads(manifest.read_text(encoding="utf-8"))["version"] if manifest.exists() else None

    if installed() != pin:
        # Left by an older pin. PlatformIO would keep it next to the new one
        shutil.rmtree(library, ignore_errors=True)
        # Only this library: installing the whole environment would download its platform as well
        subprocess.run(["pio", "pkg", "install", "-e", "native", "--no-save",
                        "-l", f"bblanchon/ArduinoJson@{pin}"], check=True, cwd=root)
        if installed() != pin:
            raise SystemExit(f"PlatformIO did not install ArduinoJson {pin} in {library}.")
    return library / "src"
