#!/usr/bin/env python3
"""scan_json_reader_sites.py — repo-wide audit of unbounded jsoncpp parse sites.

Finds every `Json::CharReaderBuilder` construction site whose reader is not
pinned with `stackLimit` (and is not already routed through a bounded helper).
An unpinned builder lets a deeply nested or malformed document exhaust the
thread stack during jsoncpp parsing; jsoncpp's stack overflow is not a
catchable exception and terminates the process (#2862).

Scope and method:
  * Scans C++ sources (.cpp/.cc/.h/.hpp/.cxx/.hh) under --root.
  * Strips // and /* */ comments and string/char literal bodies before
    matching, so a comment that mentions CharReaderBuilder is never a hit
    (e.g. scientific_state/model_sidecar.h's header doc block).
  * A construction site is BOUNDED when the region between this construction
    and the next one (capped at 60 lines) assigns the builder's
    `["stackLimit"]` setting (any subscript spelling). Otherwise UNBOUNDED.
    A bare `stackLimit` identifier in that region (a parameter, a local)
    does NOT count — only the setting subscript does.
  * Deprecated `Json::Reader` constructions are reported as an informational
    counter (never part of the exit-code decision; migration tracked
    separately per docs/development/json-io-boundaries.md).
  * With --exclude-owned-by-open-prs, an OPEN_PR_OWNED entry whose file is
    gone or no longer constructs a builder is reported as STALE-EXCLUDED
    (drop the entry); it never changes the exit code.

Known limits (kept deliberately simple — a regex audit, not a parser):
  * `Json::CharReaderBuilder` must be spelled on one line; an alias
    (`using Builder = Json::CharReaderBuilder;`) counts as one site and its
    later constructions are invisible.
  * Raw string literals (R"()") are not masked.

Usage:
    python scripts/dev/scan_json_reader_sites.py --root src
    python scripts/dev/scan_json_reader_sites.py --root src --exclude-owned-by-open-prs

Exit codes: 0 when unbounded_sites=0, 1 when any unbounded site remains,
2 on usage/refusal errors.
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

CXX_SUFFIXES = {".cpp", ".cc", ".h", ".hpp", ".cxx", ".hh"}

# Snapshot of the CharReaderBuilder-bearing files owned by open PRs at the
# 2026-12-25 baseline (8de0c23f4): #2863 #2864 #2866 #2867 #2868 #2869 #2870
# #2871. They are being bounded by their own PRs; --exclude-owned-by-open-prs
# keeps this scanner green on master until those merge, while still counting
# them separately (excluded_unbounded_sites=…). Remove an entry once its PR
# lands and the file is bounded.
OPEN_PR_OWNED = frozenset(
    {
        "src/agent/data_platform_tools.cpp",
        "src/agent/harness/jsonio.h",
        "src/agent/spatial_tools/governance_tools.cpp",
        "src/app/diagnostics_bundle.cpp",
        "src/app/session/autosave_store.cpp",
        "src/app/session/crash_record.cpp",
        "src/app/session/recent_projects.cpp",
        "src/app/session/safe_mode.cpp",
        "src/app/shell/rs_job_panel.cpp",
        "src/app/shell/schema_form_builder.cpp",
        "src/cli/cli_batch_runner.cpp",
        "src/cli/cli_commands.cpp",
        "src/cli/cli_project_ops.cpp",
        "src/geospatial/fabric/catalog_service.cpp",
        "src/geospatial/fabric/mirror.cpp",
        "src/geospatial/io/finalize_manifest.cpp",
        "src/geospatial/io/stage_ledger.cpp",
        "src/geospatial/products/sensor_profile.cpp",
        "src/geospatial/remote/http_fetch.cpp",
        "src/geospatial/stac/stac_mapper.cpp",
        "src/geospatial/util/atomic_fs.cpp",
        "src/operators/rs/rs_obia_common.cpp",
        "src/operators/rs/rs_recode_operator.cpp",
        "src/operators/rs/rs_temporal_extract_regions_operator.cpp",
        "src/operators/rs/rs_temporal_region_features_operator.cpp",
        "src/operators/runtime/provenance_verify.cpp",
        "src/operators/runtime/python_environment.cpp",
        "src/processing/algorithms/temporal/temporal_collection.cpp",
        "src/processing/algorithms/temporal/temporal_workspace.cpp",
        "src/processing/features/feature_cube.cpp",
        "src/processing/framework/task_center.cpp",
        "src/sdk/exprs/plugin_registry.cpp",
        "src/workflow/workflow_run_coordinator.cpp",
    }
)

BUILDER_RE = re.compile(r"\bJson::CharReaderBuilder\b")
LEGACY_READER_RE = re.compile(r"\bJson::Reader\b")
# The stackLimit SETTING subscript — `builder["stackLimit"]`, `builder[ "stackLimit" ]`,
# `settings_['stackLimit']` — not a bare identifier of that name.
PIN_RE = re.compile(r"""\[\s*["']stackLimit["']\s*\]""")
SITE_WINDOW_LINES = 60


def mask_source(text: str) -> list[str]:
    """Per-line copies with comment bodies blanked and literal `/` neutralized.

    Newlines and line count are preserved so masked lines map 1:1 back to the
    original file. Comment bodies are blanked so a comment that names a class
    is never a hit. Inside string/char literals every character is kept EXCEPT
    `/` (replaced by a space): that alone prevents `"//"` or `"/*"` inside a
    literal from opening a phantom comment, while keeping the visible
    `builder["stackLimit"]` subscript readable to the boundedness check —
    blanking whole literal bodies would hide the very token that marks a
    pinned site. Raw multi-line strings (R"()") are not used by the audited
    sources; if introduced later this masker needs a state for them.
    """
    out: list[str] = []
    state = "code"  # code | line_comment | block_comment | string | char
    for raw in text.splitlines():
        buf: list[str] = []
        i = 0
        n = len(raw)
        while i < n:
            ch = raw[i]
            nxt = raw[i + 1] if i + 1 < n else ""
            if state == "code":
                if ch == "/" and nxt == "/":
                    state = "line_comment"
                    buf.append("  ")
                    i += 2
                elif ch == "/" and nxt == "*":
                    state = "block_comment"
                    buf.append("  ")
                    i += 2
                elif ch == '"':
                    state = "string"
                    buf.append('"')
                    i += 1
                elif ch == "'":
                    state = "char"
                    buf.append("'")
                    i += 1
                else:
                    buf.append(ch)
                    i += 1
            elif state in ("string", "char"):
                closer = '"' if state == "string" else "'"
                if ch == "\\":
                    buf.append("  " if i + 1 < n else " ")
                    i += 2
                elif ch == closer:
                    state = "code"
                    buf.append(closer)
                    i += 1
                elif ch == "/":
                    buf.append(" ")
                    i += 1
                else:
                    buf.append(ch)
                    i += 1
            elif state == "line_comment":
                buf.append(" ")
                i += 1
            else:  # block_comment
                if ch == "*" and nxt == "/":
                    state = "code"
                    buf.append("  ")
                    i += 2
                else:
                    buf.append(" ")
                    i += 1
        out.append("".join(buf))
        if state == "line_comment":
            state = "code"
    return out


def construction_lines(masked: list[str]) -> list[int]:
    return [lineno for lineno, line in enumerate(masked, start=1) if BUILDER_RE.search(line)]


def unbounded_sites(masked: list[str]) -> list[int]:
    """Line numbers (1-based) of unbounded CharReaderBuilder constructions."""
    hits = construction_lines(masked)
    if not hits:
        return []
    unbounded = []
    for idx, start in enumerate(hits):
        end = hits[idx + 1] if idx + 1 < len(hits) else start + SITE_WINDOW_LINES
        end = min(end, start + SITE_WINDOW_LINES)
        region = "\n".join(masked[start - 1 : end])
        if not PIN_RE.search(region):
            unbounded.append(start)
    return unbounded


def read_masked(path: Path) -> list[str]:
    return mask_source(path.read_text(encoding="utf-8", errors="replace"))


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--root", default="src", help="directory to scan (default: src)")
    parser.add_argument(
        "--exclude-owned-by-open-prs",
        action="store_true",
        help="skip the CharReaderBuilder files owned by open PRs (counted separately)",
    )
    args = parser.parse_args(argv)

    repo_root = Path.cwd()
    root = (repo_root / args.root).resolve()
    if not root.is_dir():
        print(f"error: --root {args.root} is not a directory under {repo_root}", file=sys.stderr)
        return 2

    unbounded: list[tuple[str, int]] = []
    excluded_unbounded: list[tuple[str, int]] = []
    files_scanned = 0
    files_excluded = 0
    legacy_reader_sites = 0

    for path in sorted(root.rglob("*")):
        if path.suffix not in CXX_SUFFIXES or not path.is_file():
            continue
        rel = path.relative_to(repo_root).as_posix()
        files_scanned += 1
        if args.exclude_owned_by_open_prs and rel in OPEN_PR_OWNED:
            files_excluded += 1
            continue
        masked = read_masked(path)
        legacy_reader_sites += sum(len(LEGACY_READER_RE.findall(line)) for line in masked)
        for lineno in unbounded_sites(masked):
            unbounded.append((rel, lineno))

    # Files inside OPEN_PR_OWNED still report their unbounded count separately
    # so the post-merge recheck can verify they reached zero.
    if args.exclude_owned_by_open_prs:
        for rel in sorted(OPEN_PR_OWNED):
            path = repo_root / rel
            if not path.is_file():
                print(f"STALE-EXCLUDED {rel} (file is gone — drop the entry)")
                continue
            masked = read_masked(path)
            if not construction_lines(masked):
                print(f"STALE-EXCLUDED {rel} (no CharReaderBuilder left — drop the entry)")
                continue
            for lineno in unbounded_sites(masked):
                excluded_unbounded.append((rel, lineno))

    for rel, lineno in unbounded:
        print(f"UNBOUNDED {rel}:{lineno}")
    if args.exclude_owned_by_open_prs:
        for rel, lineno in excluded_unbounded:
            print(f"EXCLUDED-UNBOUNDED {rel}:{lineno}")
    print(f"files_scanned={files_scanned}")
    if args.exclude_owned_by_open_prs:
        print(f"excluded_files={files_excluded}")
        print(f"excluded_unbounded_sites={len(excluded_unbounded)}")
    print(f"legacy_JsonReader_sites={legacy_reader_sites}")
    print(f"unbounded_sites={len(unbounded)}")
    return 1 if unbounded else 0


if __name__ == "__main__":
    sys.exit(main())
