#!/usr/bin/env python3
"""Validate algorithm_meta sidecars against the AlgorithmMetaStore parsing rules.

Track 02 WP E. Checks the fields `algorithm_meta_store.cpp` actually parses
(id required + non-empty; task/input/output/notes strings; gpu bool; accuracy
number in [0, 1]; tags string array), plus the two track-02 marker fields:

  "authoring": "handcrafted"  — REQUIRED (with --require-handcrafted) for
                                every id listed in toolbox_manifest.json's
                                handcrafted_required
  "coverage":  "partial"      — a declared, honest marker for sidecars whose
                                algorithm parameters could not be fully
                                verified in-repo

Default scope: top-level algorithm_meta/*.json + algorithm_meta/toolbox/*.json
(the `capability/` directory carries a richer schema with its own guard test
and is not validated here). Exit 0 iff no errors.

Python standard library only (Autonomy default #7).
"""

import argparse
import json
import os
import sys

STRING_FIELDS = ("task", "input", "output", "notes")


def id_to_filename(algorithm_id: str) -> str:
    return algorithm_id.replace(":", "-").replace("_", "-") + ".json"


_JSON_BOUND = 64 * 1024 * 1024


def read_json_text(path: str):
    """Bounded UTF-8 read. Raises ValueError when the file exceeds the cap.

    json.load() slurps first (X-IO-01-F08); a huge sidecar must become a
    typed error, not an unbounded allocation.
    """
    with open(path, "r", encoding="utf-8") as handle:
        text = handle.read(_JSON_BOUND + 1)
    if len(text) > _JSON_BOUND:
        raise ValueError(f"exceeds the {_JSON_BOUND >> 20} MiB JSON bound")
    return text


def load_manifest(root: str) -> dict:
    path = os.path.join(root, "data", "processing", "toolbox_manifest.json")
    try:
        return json.loads(read_json_text(path))
    except (OSError, UnicodeDecodeError, json.JSONDecodeError, ValueError) as exc:
        raise SystemExit(f"error: {path} is not valid JSON: {exc}")


def sidecar_paths(root: str) -> list:
    base = os.path.join(root, "data", "processing", "algorithm_meta")
    paths = []
    for dirname in ("", "toolbox"):
        directory = os.path.join(base, dirname) if dirname else base
        if not os.path.isdir(directory):
            continue
        for name in sorted(os.listdir(directory)):
            if name.endswith(".json"):
                paths.append(os.path.join(directory, name))
    return paths


def validate_document(path: str, document) -> list:
    errors = []
    if not isinstance(document, dict):
        return ["%s: document is not a JSON object" % path]

    sidecar_id = document.get("id")
    if not isinstance(sidecar_id, str) or not sidecar_id:
        errors.append("%s: 'id' is required and must be a non-empty string" % path)
        return errors  # nothing else is checkable without the id

    for field in STRING_FIELDS:
        if field in document and not isinstance(document[field], str):
            errors.append("%s: '%s' must be a string" % (path, field))

    if "gpu" in document and not isinstance(document["gpu"], bool):
        errors.append("%s: 'gpu' must be a bool" % path)

    if "accuracy" in document:
        accuracy = document["accuracy"]
        if not isinstance(accuracy, (int, float)) or isinstance(accuracy, bool):
            errors.append("%s: 'accuracy' must be a number in [0, 1]" % path)
        elif not 0.0 <= float(accuracy) <= 1.0:
            errors.append("%s: 'accuracy' %r outside [0, 1]" % (path, accuracy))

    if "tags" in document:
        tags = document["tags"]
        if not isinstance(tags, list) or not all(isinstance(tag, str) for tag in tags):
            errors.append("%s: 'tags' must be an array of strings" % path)

    if "authoring" in document and document["authoring"] != "handcrafted":
        errors.append("%s: 'authoring' must be \"handcrafted\" when present" % path)

    if "coverage" in document and document["coverage"] != "partial":
        errors.append("%s: 'coverage' must be \"partial\" when present" % path)

    # Filename discipline: the store resolves sidecars by canonical filename.
    expected_name = id_to_filename(sidecar_id)
    actual_name = os.path.basename(path)
    if actual_name != expected_name:
        errors.append(
            "%s: filename should be %s for id %r"
            % (path, expected_name, sidecar_id)
        )
    return errors


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", default=".", help="repository root (default: cwd)")
    parser.add_argument(
        "--require-handcrafted",
        action="store_true",
        help="every handcrafted_required manifest id must have a sidecar "
        "carrying \"authoring\": \"handcrafted\"",
    )
    args = parser.parse_args()

    errors = []
    handcrafted_covered = {}
    for path in sidecar_paths(args.root):
        try:
            document = json.loads(read_json_text(path))
        except (OSError, UnicodeDecodeError, json.JSONDecodeError, ValueError) as error:
            errors.append("%s: unparseable JSON (%s)" % (path, error))
            continue
        errors.extend(validate_document(path, document))
        if isinstance(document, dict) and document.get("authoring") == "handcrafted":
            sidecar_id = document.get("id")
            if isinstance(sidecar_id, str):
                handcrafted_covered[sidecar_id] = path

    if args.require_handcrafted:
        manifest = load_manifest(args.root)
        for algorithm_id in manifest.get("handcrafted_required", []):
            if algorithm_id not in handcrafted_covered:
                errors.append(
                    "missing handcrafted authoring for %s (want %s)"
                    % (algorithm_id, id_to_filename(algorithm_id))
                )

    for error in errors:
        print("ERROR %s" % error)
    print("validated: %s" % ("OK" if not errors else "%d error(s)" % len(errors)))
    return 0 if not errors else 1


if __name__ == "__main__":
    sys.exit(main())
