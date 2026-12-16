#!/usr/bin/env python3
"""scan_sleep_assert.py — locate sleep-then-assert pairs in the test suite (#1751).

A *sleep site* is a call to one of the sleep primitives below in tests/.
A *sleep_assert site* is a sleep site where a bare (non-``QTRY_``) assertion
macro appears within ``--window`` lines after the sleep call (default 2 —
"sleep 后直接断言", the direct-adjacency reading of #1751; window=2 reproduces
the issue's 167 baseline as 171 on current master, see DECISIONS D-8). Those
are the timing-race candidates behind the flake catalog in #2234 (shape D);
the fix is a condition wait (``QTRY_VERIFY``/``qWaitFor``/bounded poll), not
a longer sleep.

Standard library only. Read-only over the scanned tree.

Usage:
    python scripts/test_hygiene/scan_sleep_assert.py --root .
    python scripts/test_hygiene/scan_sleep_assert.py --root tests --json out.json
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

SLEEP_PATTERNS = [
    ("QThread::msleep", re.compile(r"\bQThread::msleep\s*\(")),
    ("QThread::sleep", re.compile(r"\bQThread::sleep\s*\(")),
    ("QThread::usleep", re.compile(r"\bQThread::usleep\s*\(")),
    ("QTest::qWait", re.compile(r"\bQTest::qWait\s*\(")),
    ("std::this_thread::sleep_for", re.compile(r"\bstd::this_thread::sleep_for\s*\(")),
    ("std::this_thread::sleep_until", re.compile(r"\bstd::this_thread::sleep_until\s*\(")),
    ("usleep", re.compile(r"(?<![::\w])usleep\s*\(")),
]

# Bare assertions that terminate a wait. QTRY_* are condition waits and are
# deliberately excluded from the assertion set (they *are* the fix).
ASSERT_PATTERN = re.compile(
    r"\b(QVERIFY2|QVERIFY|QCOMPARE|QFAIL|REQUIRE_FALSE|REQUIRE|CHECK_FALSE|CHECKED_IF|CHECKED_ELSE|CHECK_THROWS|CHECK)\s*\("
)
# Any assertion-like macro, used to decide whether the window already ends in
# a condition wait (QTRY_*) so the pair should not be counted.
ANY_ASSERT_PATTERN = re.compile(
    r"\b(QTRY_VERIFY_WITH_TIMEOUT|QTRY_COMPARE_WITH_TIMEOUT|QTRY_VERIFY2|QTRY_VERIFY|QTRY_COMPARE|"
    r"QVERIFY2|QVERIFY|QCOMPARE|QFAIL|QTRY_FAIL|REQUIRE_FALSE|REQUIRE|CHECK_FALSE|CHECK|QSKIP)\s*\("
)
QTRY_PATTERN = re.compile(r"\bQTRY_[A-Z_]+\s*\(")
QWAITSFOR_PATTERN = re.compile(r"\bqWaitFor\s*\(")

EXCLUDED_DIR_PARTS = {".build", "build-dev", "build-lab", "build-ci-fast", "build-ci-full",
                      "build-sanitizer", "build-release", ".git", ".scratch",
                      ".workbuddy", ".planning", "node_modules"}
SCANNED_SUFFIXES = {".cpp", ".h", ".hpp", ".cc", ".cxx"}


def iter_test_files(root: Path):
    for p in sorted(root.rglob("*")):
        if not p.is_file() or p.suffix not in SCANNED_SUFFIXES:
            continue
        if EXCLUDED_DIR_PARTS & set(p.parts):
            continue
        yield p


def scan_file(path: Path, window: int):
    """Return (sleep_sites, sleep_assert_sites) line lists for one file."""
    try:
        lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    except OSError as exc:
        print(f"warn: cannot read {path}: {exc}", file=sys.stderr)
        return [], []

    sleep_sites: list[dict] = []
    assert_sites: list[dict] = []
    for idx, line in enumerate(lines):
        stripped = line.strip()
        if stripped.startswith("//") or stripped.startswith("*") or stripped.startswith("#"):
            continue  # comment / preprocessor lines carry no runtime sleeps
        for name, pattern in SLEEP_PATTERNS:
            m = pattern.search(line)
            if not m:
                continue
            site = {"line": idx + 1, "call": name}
            # Look ahead: any assertion in the window?
            for j in range(idx, min(idx + 1 + window, len(lines))):
                probe = lines[j]
                if QTRY_PATTERN.search(probe) or QWAITSFOR_PATTERN.search(probe):
                    # The wait already ends in a condition wait — not a defect.
                    site["ends_in_condition_wait"] = True
                    break
                hit = ANY_ASSERT_PATTERN.search(probe)
                if hit:
                    if j == idx and hit.start() < m.start():
                        continue  # assertion precedes the sleep on the same line
                    site["assert_line"] = j + 1
                    site["assert_macro"] = hit.group(1)
                    break
            sleep_sites.append(site)
            if "assert_line" in site:
                assert_sites.append(site)
    return sleep_sites, assert_sites


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--root", default=".", help="tree to scan (default: repo root)")
    ap.add_argument("--window", type=int, default=2,
                    help="lines after a sleep call in which an assertion counts (default: 2)")
    ap.add_argument("--json", dest="json_out", help="also write the full site list as JSON")
    ap.add_argument("--max-sleep-assert", type=int, default=None,
                    help="ratchet ceiling: exit 1 if sleep_assert_sites exceeds this count (#1751)")
    args = ap.parse_args()

    root = Path(args.root)
    if not root.is_dir():
        print(f"error: --root {root} is not a directory", file=sys.stderr)
        return 2

    files_report = []
    total_sleep = 0
    total_pairs = 0
    for path in iter_test_files(root):
        sleep_sites, assert_sites = scan_file(path, args.window)
        if not sleep_sites:
            continue
        total_sleep += len(sleep_sites)
        total_pairs += len(assert_sites)
        files_report.append({
            "file": path.as_posix(),
            "sleep_sites": len(sleep_sites),
            "sleep_assert_sites": len(assert_sites),
            "assert_lines": [s["assert_line"] for s in assert_sites],
        })

    files_report.sort(key=lambda r: (-r["sleep_assert_sites"], r["file"]))
    print(f"scanned_root={root.as_posix()}")
    print(f"files_with_sleeps={len(files_report)}")
    print(f"sleep_sites={total_sleep}")
    print(f"sleep_assert_sites={total_pairs}")
    for rep in files_report:
        marker = "*" if rep["sleep_assert_sites"] else " "
        print(f"{marker} {rep['file']}:{rep['sleep_assert_sites']}/{rep['sleep_sites']}")

    if args.json_out:
        Path(args.json_out).write_text(
            json.dumps({"root": root.as_posix(), "window": args.window,
                        "sleep_sites": total_sleep,
                        "sleep_assert_sites": total_pairs,
                        "files": files_report}, indent=1),
            encoding="utf-8")

    if args.max_sleep_assert is not None:
        if total_pairs > args.max_sleep_assert:
            print(
                f"FAIL: sleep_assert_sites={total_pairs} exceeds ratchet ceiling "
                f"--max-sleep-assert={args.max_sleep_assert} (+{total_pairs - args.max_sleep_assert}); "
                "replace sleep-then-assert races with QTest::qWaitFor/QTRY_VERIFY/sicnu_test::waitUntil.",
                file=sys.stderr,
            )
            return 1
        if total_pairs < args.max_sleep_assert:
            print(
                f"note: sleep_assert_sites={total_pairs} is below ratchet ceiling "
                f"{args.max_sleep_assert}; tighten --max-sleep-assert to {total_pairs}.",
                file=sys.stderr,
            )
    return 0


if __name__ == "__main__":
    sys.exit(main())
