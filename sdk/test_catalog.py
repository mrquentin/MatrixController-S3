"""Tests catalog.py: python sdk/test_catalog.py"""
from pathlib import Path
import io
import json
import sys
import tarfile
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
from catalog import publish


class Catalog(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.root = Path(self.folder.name)
        self.catalog = self.root / "catalog"
        self.catalog.mkdir()

    def package(self, version, content=b"program", **changes):
        manifest = {"id": "demo", "name": "Demo", "version": version, "api": "1.0", "description": "", "icon": "", "tint": "",
                    "permissions": {"hosts": [], "lan": ""}, **changes}
        path = self.root / f"{manifest['id']}.tar"
        with tarfile.open(path, "w") as tar:
            for name, data in (("manifest.json", json.dumps(manifest).encode()), ("app.wasm", content)):
                entry = tarfile.TarInfo(name)
                entry.size = len(data)
                tar.addfile(entry, io.BytesIO(data))
        return path

    def index(self):
        return json.loads((self.catalog / "index.json").read_text(encoding="utf-8"))["apps"]

    def test_adds_apps_and_versions(self):
        self.assertEqual(publish([self.package("1.9.0")], self.catalog), ["demo 1.9.0"])
        self.assertEqual(publish([self.package("1.10.0", name="Renamed")], self.catalog), ["demo 1.10.0"])
        app, = self.index()
        self.assertEqual([v["version"] for v in app["versions"]], ["1.10.0", "1.9.0"])
        self.assertEqual(app["name"], "Renamed")
        self.assertTrue((self.catalog / app["versions"][1]["path"]).exists())

    def test_published_version_never_changes(self):
        publish([self.package("1.0.0")], self.catalog)
        before = self.index()
        self.assertEqual(publish([self.package("1.0.0", b"something else")], self.catalog), [])
        self.assertEqual(self.index(), before)

    def test_keeps_the_newest_versions(self):
        for minor in range(8):
            publish([self.package(f"1.{minor}.0")], self.catalog)
        self.assertEqual([v["version"] for v in self.index()[0]["versions"]], [f"1.{minor}.0" for minor in (7, 6, 5, 4, 3)])
        self.assertEqual(len(list(self.catalog.glob("demo/*.tar"))), 5)


if __name__ == "__main__":
    unittest.main()
