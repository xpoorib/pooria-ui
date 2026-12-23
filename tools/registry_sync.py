#!/usr/bin/env python3
"""Refresh registry/ metadata from dist/release.json.

Run after `tools/package.sh` (which produces dist/release.json via
`por publish`). Updates registry/index.json, registry/packages/<name>/
package.json and versions.json. The .ppkg itself must be copied to
registry/releases/<name>/ separately (the release workflow does this).
"""
import datetime
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
REG = ROOT / "registry"


def semver_key(v: str):
    m = re.match(r"^(\d+)\.(\d+)\.(\d+)(?:-(.*))?$", v)
    if not m:
        return (0, 0, 0, v)
    pre = m.group(4) or "\uffff"  # releases sort after prereleases
    return (int(m.group(1)), int(m.group(2)), int(m.group(3)), pre)


def load(p: pathlib.Path, default):
    if p.exists():
        return json.loads(p.read_text())
    return default


def dump(p: pathlib.Path, obj) -> None:
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(json.dumps(obj, indent=2, ensure_ascii=False) + "\n")


def main() -> int:
    rel_path = ROOT / "dist" / "release.json"
    if not rel_path.exists():
        print("registry_sync: %s missing - run tools/package.sh first"
              % rel_path, file=sys.stderr)
        return 1
    rel = json.loads(rel_path.read_text())

    name = rel["name"]
    version = rel["version"]
    repo = rel["repository"]
    url = "%s/releases/download/%s/%s" % (repo, rel["tag"], rel["artifact"])
    now = datetime.datetime.now(datetime.timezone.utc).strftime(
        "%Y-%m-%dT%H:%M:%SZ")

    manifest = load(ROOT / "pooria.json", {})
    keywords = manifest.get("keywords", [])

    # packages/<name>/package.json
    pkg_path = REG / "packages" / name / "package.json"
    pkg = load(pkg_path, {})
    versions = sorted(set(pkg.get("versions", []) + [version]),
                      key=semver_key)
    pkg = {
        "name": name,
        "description": rel.get("description", manifest.get("description", "")),
        "keywords": keywords,
        "homepage": repo,
        "repository": repo,
        "latest": version,
        "versions": versions,
    }
    dump(pkg_path, pkg)

    # packages/<name>/versions.json
    ver_path = REG / "packages" / name / "versions.json"
    ver_doc = load(ver_path, {"name": name, "versions": []})
    entries = {e["version"]: e for e in ver_doc.get("versions", [])}
    entries[version] = {
        "version": version,
        "sha256": rel["sha256"],
        "url": url,
        "repository": repo,
        "pooria": rel.get("pooria", ">=0.1.0"),
        "released": now,
        "yanked": False,
    }
    if manifest.get("dependencies"):
        entries[version]["dependencies"] = manifest["dependencies"]
    ver_doc = {
        "name": name,
        "versions": [entries[v] for v in sorted(entries, key=semver_key)],
    }
    dump(ver_path, ver_doc)

    # index.json
    idx_path = REG / "index.json"
    idx = load(idx_path, {"registryVersion": 1, "name": "pooria-ui",
                          "packages": []})
    pkgs = {p["name"]: p for p in idx.get("packages", [])}
    pkgs[name] = {
        "name": name,
        "description": pkg["description"],
        "keywords": keywords,
        "latest": version,
        "versions": versions,
    }
    idx = {
        "registryVersion": 1,
        "name": idx.get("name", "pooria-ui"),
        "updated": now,
        "packages": [pkgs[k] for k in sorted(pkgs)],
    }
    dump(idx_path, idx)

    print("registry_sync: %s %s -> registry/ (sha256 %s...)"
          % (name, version, rel["sha256"][:12]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
