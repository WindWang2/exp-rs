#!/usr/bin/env python3
"""Coverage gate: toolbox_manifest algorithms ↔ algorithm_meta sidecars.

Track 02 WP E. The denominator is data/processing/toolbox_manifest.json
(READ-ONLY source): every unique algorithm id across all categories must have
a sidecar. Sidecars are matched by their "id" field, or by canonical filename
(`:` and `_` → `-`, the AlgorithmMetaStore::idToFileName rule) across:

  data/processing/algorithm_meta/*.json           (top-level, descriptor catalog)
  data/processing/algorithm_meta/capability/*.json (rs: capability catalog)
  data/processing/algorithm_meta/toolbox/*.json    (this track's toolbox sidecars)

Exit code 0 iff "missing" is empty.

Python standard library only (Autonomy default #7).
"""

import argparse
import json
import os
import sys

TOOLBOX_DIRNAMES = ("", "capability", "toolbox")


def id_to_filename(algorithm_id: str) -> str:
    """AlgorithmMetaStore::idToFileName — ':' and '_' both map to '-'."""
    return algorithm_id.replace(":", "-").replace("_", "-") + ".json"


def manifest_algorithm_ids(root: str) -> list:
    path = os.path.join(root, "data", "processing", "toolbox_manifest.json")
    with open(path, "r", encoding="utf-8") as handle:
        manifest = json.load(handle)
    ids = set()
    for category in manifest.get("categories", {}).values():
        for algorithm_id in category.get("required", []):
            ids.add(algorithm_id)
    return sorted(ids)


def handcrafted_ids(root: str) -> list:
    path = os.path.join(root, "data", "processing", "toolbox_manifest.json")
    with open(path, "r", encoding="utf-8") as handle:
        manifest = json.load(handle)
    return sorted(set(manifest.get("handcrafted_required", [])))


def scan_sidecars(root: str):
    """Returns (by_id, by_filename, invalid, dirs_seen).

    by_id:        id field -> [paths]
    by_filename:  basename -> [paths]
    invalid:      [paths] — unparseable JSON or non-object documents
    """
    by_id = {}
    by_filename = {}
    invalid = []
    base = os.path.join(root, "data", "processing", "algorithm_meta")
    for dirname in TOOLBOX_DIRNAMES:
        directory = os.path.join(base, dirname) if dirname else base
        if not os.path.isdir(directory):
            continue
        dirs_seen = os.path.relpath(directory, root)
        for name in sorted(os.listdir(directory)):
            if not name.endswith(".json"):
                continue
            path = os.path.join(directory, name)
            try:
                with open(path, "r", encoding="utf-8") as handle:
                    document = json.load(handle)
            except (OSError, UnicodeDecodeError, json.JSONDecodeError):
                invalid.append(os.path.relpath(path, root))
                continue
            if not isinstance(document, dict):
                invalid.append(os.path.relpath(path, root))
                continue
            rel = os.path.relpath(path, root)
            by_filename.setdefault(name, []).append(rel)
            sidecar_id = document.get("id")
            if isinstance(sidecar_id, str) and sidecar_id:
                by_id.setdefault(sidecar_id, []).append(rel)
    return by_id, by_filename, invalid, None


def coverage(root: str) -> dict:
    algorithm_ids = manifest_algorithm_ids(root)
    by_id, by_filename, invalid, _ = scan_sidecars(root)

    present = []
    missing = []
    for algorithm_id in algorithm_ids:
        covered = algorithm_id in by_id or id_to_filename(algorithm_id) in by_filename
        (present if covered else missing).append(algorithm_id)

    duplicates = sorted(
        algorithm_id for algorithm_id, paths in by_id.items() if len(paths) > 1
    )
    return {
        "denominator": "data/processing/toolbox_manifest.json",
        "total": len(algorithm_ids),
        "present": present,
        "missing": missing,
        "duplicate_sidecar_ids": duplicates,
        "invalid_json": sorted(invalid),
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", default=".", help="repository root (default: cwd)")
    parser.add_argument("--json", action="store_true", help="machine-readable report")
    args = parser.parse_args()

    report = coverage(args.root)
    if args.json:
        print(json.dumps(report, indent=2, ensure_ascii=False))
    else:
        print("total:   %d" % report["total"])
        print("present: %d" % len(report["present"]))
        print("missing: %d" % len(report["missing"]))
        for algorithm_id in report["missing"]:
            print("  MISSING %s (want %s)" % (algorithm_id, id_to_filename(algorithm_id)))
        if report["duplicate_sidecar_ids"]:
            print("duplicate sidecar ids:")
            for algorithm_id in report["duplicate_sidecar_ids"]:
                print("  DUPLICATE %s" % algorithm_id)
        if report["invalid_json"]:
            print("invalid JSON documents:")
            for path in report["invalid_json"]:
                print("  INVALID %s" % path)

    ok = not report["missing"] and not report["invalid_json"]
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
