"""Turns the addresses of a crash into functions and lines of code.

    python scripts/decode_crash.py http://matrixcontroller.local/api/system/report
    python scripts/decode_crash.py matrix-report.txt --elf firmware.elf

The report is under Status -> Logs and restarts in the web UI. The addresses only mean something together with the
firmware.elf of exactly that build: releases have it as firmware.elf.gz, which is downloaded (with the gh command)
unless --elf says where it is. For a build of your own it's in .pio/build/adafruit_matrixportal_esp32s3/.
"""
from pathlib import Path
from urllib.request import urlopen
import argparse
import gzip
import re
import shutil
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
repository = "mrquentin/MatrixController-S3"


def addr2line():
    name = "xtensa-esp32s3-elf-addr2line"
    found = shutil.which(name) or shutil.which(name, path=Path.home() / ".platformio/packages/toolchain-xtensa-esp32s3/bin")
    if not found:
        raise SystemExit(f"{name} is missing: build the firmware once with PlatformIO, which installs it.")
    return found


def release_elf(version):
    """The firmware.elf of a release, or None if this isn't one or it has none."""
    if not re.fullmatch(r"v\d+\.\d+\.\d+", version):
        return None
    folder = root / ".pio/releases" / version
    elf = folder / "firmware.elf"
    if not elf.exists():
        folder.mkdir(parents=True, exist_ok=True)
        try:
            subprocess.run(["gh", "release", "download", version, "--repo", repository, "--pattern", "firmware.elf.gz",
                            "--dir", str(folder), "--clobber"], check=True)
        except (OSError, subprocess.CalledProcessError):
            return None
        elf.write_bytes(gzip.decompress((folder / "firmware.elf.gz").read_bytes()))
    return elf


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("report", help="a saved report, or its address on the controller")
    parser.add_argument("--elf", type=Path, help="the firmware.elf of the build that crashed")
    options = parser.parse_args()
    if options.report.startswith("http://"):
        with urlopen(options.report, timeout=20) as answer:
            report = answer.read().decode("utf-8", "replace")
    else:
        report = Path(options.report).read_text(encoding="utf-8", errors="replace")

    version = ""
    for line in report.splitlines():
        print(line)
        if line.startswith("* "):
            version = ""
        elif line.startswith("  firmware: "):
            version = line.split(": ", 1)[1]
        elif line.startswith("  backtrace: "):
            elf = options.elf or release_elf(version)
            if not elf:
                print(f"    (no firmware.elf for {version or 'this build'}, see --help)")
                continue
            addresses = re.findall(r"0x[0-9a-f]{8}", line)
            # Only addresses go on the command line, whatever the report says
            lines = subprocess.run([addr2line(), "-pfiaC", "-e", str(elf), *addresses], check=True,
                                   capture_output=True, text=True, encoding="utf-8", errors="replace").stdout
            print("".join(f"    {text}\n" for text in lines.splitlines()), end="")


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    main()
