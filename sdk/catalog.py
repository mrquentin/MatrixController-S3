"""Adds built packages to a repository's catalog, the list that controllers read:

    python sdk/build.py --out dist && python sdk/catalog.py dist CATALOG_FOLDER

CATALOG_FOLDER is a checkout of the repository's catalog branch, or an empty folder for a new one. A version
that is in there already is left as it is, so raise the version in app.json to publish a change."""
from pathlib import Path
import argparse
import hashlib
import json
import shutil
import tarfile

# Enough to still offer something to controllers with older firmware
KEPT_VERSIONS = 5


def number(version):
    return tuple(map(int, version["version"].split(".")))


def publish(packages, catalog):
    index_file = catalog / "index.json"
    index = json.loads(index_file.read_text(encoding="utf-8")) if index_file.exists() else {"apps": []}
    apps = {app["id"]: app for app in index["apps"]}
    changes = []
    for package in packages:
        with tarfile.open(package) as tar:
            manifest = json.load(tar.extractfile("manifest.json"))
        data = package.read_bytes()
        app = apps.setdefault(manifest["id"], {"id": manifest["id"], "versions": []})
        digest = hashlib.sha256(data).hexdigest()
        published = next((v for v in app["versions"] if v["version"] == manifest["version"]), None)
        if published:
            if published["sha256"] != digest:
                print(f"::warning::{manifest['id']} {manifest['version']} is published already. Raise the version in its app.json to publish the changes")
            continue
        path = f"{manifest['id']}/{manifest['version']}.tar"
        (catalog / path).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(package, catalog / path)
        app["versions"].append({"version": manifest["version"], "api": manifest["api"], "path": path, "size": len(data),
                                "sha256": digest, "permissions": manifest["permissions"]})
        app["versions"].sort(key=number, reverse=True)
        if app["versions"][0]["version"] == manifest["version"]:
            app.update({key: manifest[key] for key in ("name", "description", "icon", "tint")})
        for old in app["versions"][KEPT_VERSIONS:]:
            (catalog / old["path"]).unlink(missing_ok=True)
        del app["versions"][KEPT_VERSIONS:]
        changes.append(f"{manifest['id']} {manifest['version']}")
    index["apps"] = sorted(apps.values(), key=lambda app: app["name"].lower())
    index_file.write_text(json.dumps(index, ensure_ascii=False, indent=1) + "\n", encoding="utf-8", newline="\n")
    return changes


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("packages", type=Path)
    parser.add_argument("catalog", type=Path)
    options = parser.parse_args()
    changes = publish(sorted(options.packages.glob("*.tar")), options.catalog)
    # The commit message, for .github/workflows/apps.yml
    print("Publish " + ", ".join(changes) if changes else "Nothing new to publish")
