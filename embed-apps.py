import os
import sys
from pathlib import Path

Import("env")

# Builds the packages in apps/factory/ into the firmware. They are kept in git, so building the firmware
# doesn't take Emscripten: python sdk/build.py --out apps/factory makes new ones.
project = Path(env.subst("$PROJECT_DIR"))
sys.path.insert(0, str(project / "sdk"))
from embed import write_header

write_header(sorted((project / "apps/factory").glob("*.tar")), project / "include/factory/FactoryPackages.h")
