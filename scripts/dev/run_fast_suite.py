#!/usr/bin/env python3
"""run_fast_suite.py — chunked local driver for the full fast CTest suite.

Answers "is the full fast suite green on this host?" with reproducible
evidence: the suite is discovered once, split into fixed-size chunks (default
200), and every chunk runs with `-j1 --timeout 600 --output-on-failure`,
writing one log + one meta JSON per chunk plus a machine-readable summary
under `<build-dir>/build-logs/fast-suite/`. A heuristic classifier buckets
each failure into the six baseline categories from
`.planning/foundation-main-green-and-wave4-debt-202612` (fixture-path /
source-root-env / python-env / host/perf / host-ui / product-baseline); the
bucketing is triage evidence, per-item attribution still needs a human (or
agent) look at the chunk log.

Constraints honoured (see AGENTS.md §1/§2 and the track GOAL):
  * parallelism is pinned to 1 (CTEST_PARALLEL_LEVEL semantics); the script
    never raises it and refuses `--jobs` above 1,
  * nothing else may write the build tree while chunks run — rebuilds during
    a chunked run regenerate Catch2 `*_tests.cmake` and corrupt parsing
    (foundation-main-green-and-wave4-debt D-007); the script does not police
    this beyond documenting it (the agent-build lock stays opt-in via
    resource_guard.py for callers that need it),
  * stdlib only, exit codes follow the scripts/dev contract: 0 green (or
    dry-run), 1 red suite / infra failure, 2 refused (fail-closed
    precondition).

Usage:
    python scripts/dev/run_fast_suite.py --dry-run
    python scripts/dev/run_fast_suite.py                       # full suite
    python scripts/dev/run_fast_suite.py --chunks 3,7-9        # resume slices
    python scripts/dev/run_fast_suite.py --aggregate-only      # re-summarize
"""

from __future__ import annotations

import argparse
import json
import os
import re
import signal
import subprocess
import sys
import time
from pathlib import Path

EXIT_OK = 0
EXIT_FAILURE = 1
EXIT_REFUSED = 2

DEFAULT_EXCLUDE_LABELS = "SLOW|LONG_RUN|tier=platform"

# Heuristic failure bucketing, keyed on strings that historically appear in
# the failing test's own output (--output-on-failure). Ordered: first match
# wins. "product-baseline" is the fallback bucket — it means "needs eyes",
# not "product bug confirmed".
CATEGORY_PATTERNS: list[tuple[str, list[str]]] = [
    ("fixture-path", [
        r"\.build/tests/data",
        r"artifact not found:.*tests/data",
        r"missing_artifact",
        r"worker script not found:.*tests/data",
        r"test_infer_identity\.onnx",
        r"py_worker_fake",
        r"identityModelPath",
        r"corpus.*schema",
    ]),
    ("source-root-env", [
        r"SICNU_SOURCE_DIR",
        r"REQUIRE\(\s*in\.good\(\)\s*\)",
        r"readRepoFile",
    ]),
    ("python-env", [
        r"SRE module mismatch",
        r"_sre\.MAGIC",
        r"Fatal Python error",
        r"ModuleNotFoundError",
        r"No module named",
        r"ImportError",
        r"python\.environment",
    ]),
    ("host/perf", [
        r"\bballpark\b",
        r"rssGrowth",
        r"RSS.*budget",
        r"private / loopback",
    ]),
    ("host-ui", [
        r"fontId\s*>=\s*0",
        r"QFontDatabase",
        r"offscreen.*font",
    ]),
]
CATEGORY_FALLBACK = "product-baseline"


def classify(text: str) -> str:
    for category, patterns in CATEGORY_PATTERNS:
        for pattern in patterns:
            if re.search(pattern, text, re.IGNORECASE):
                return category
    return CATEGORY_FALLBACK


def parse_args() -> argparse.Namespace:
    repo_root = Path(__file__).resolve().parents[2]
    parser = argparse.ArgumentParser(
        description="Chunked -j1 driver for the full fast CTest suite.")
    parser.add_argument(
        "--build-dir", type=Path, default=repo_root / ".build" / "linux-dev",
        help="CMake build tree with CTestTestfile.cmake (default: %(default)s)")
    parser.add_argument(
        "--chunk-size", type=int, default=200,
        help="tests per chunk (default: %(default)s)")
    parser.add_argument(
        "--timeout", type=int, default=600,
        help="per-test ctest --timeout seconds (default: %(default)s)")
    parser.add_argument(
        "--exclude-le", default=DEFAULT_EXCLUDE_LABELS,
        help="ctest -LE label regex (default: %(default)s)")
    parser.add_argument(
        "--chunks", default="",
        help="chunk selection like '3' or '3,7-9' (default: all)")
    parser.add_argument(
        "--max-chunk-minutes", type=int, default=40,
        help="wall-clock cap per chunk; overflow kills ctest and marks the "
             "chunk killed=1 (default: %(default)s)")
    parser.add_argument(
        "--log-root", type=Path, default=None,
        help="log directory (default: <build-dir>/build-logs/fast-suite)")
    parser.add_argument("--dry-run", action="store_true",
                        help="discover and print chunking only, run nothing")
    parser.add_argument("--aggregate-only", action="store_true",
                        help="re-summarize existing chunk metas, run nothing")
    parser.add_argument("--reparse", action="store_true",
                        help="re-parse existing chunk-NN.log files with the "
                             "current parser and regenerate the metas and "
                             "the summary; runs no tests")
    parser.add_argument("--json", type=Path, default=None,
                        help="also write the summary JSON here (default: "
                             "<log-root>/summary.json)")
    parser.add_argument("--jobs", type=int, default=1,
                        help="refused above 1; parallelism is pinned by policy")
    args = parser.parse_args()

    if args.jobs > 1:
        parser.error("--jobs > 1 is refused: the fast suite runs -j1 by policy")
    if args.chunk_size < 1 or args.timeout < 1:
        parser.error("--chunk-size and --timeout must be >= 1")
    return args


def discover(build_dir: Path, exclude_le: str) -> list[tuple[int, str]]:
    """Return the fast-suite (ctest number, name) pairs, in ctest -N order."""
    cmd = ["ctest", "-N", "-LE", exclude_le]
    proc = subprocess.run(cmd, cwd=build_dir, capture_output=True, text=True)
    if proc.returncode != 0:
        sys.stderr.write(proc.stdout + proc.stderr)
        raise SystemExit(EXIT_REFUSED)
    tests: list[tuple[int, str]] = []
    # ctest -N prints `  Test     #12: <name>` (indented, multi-space); test
    # names may themselves contain '#<digits>:' (swarm case ids), so match
    # the line shape rather than splitting on ':'.
    line_re = re.compile(r"^\s*Test\s+#(\d+):\s*(.*)$")
    for line in proc.stdout.splitlines():
        match = line_re.match(line)
        if match:
            tests.append((int(match.group(1)), match.group(2).strip()))
    return tests


def parse_chunk_selection(spec: str, count: int) -> list[int]:
    if not spec:
        return list(range(count))
    chosen: set[int] = set()
    for part in spec.split(","):
        part = part.strip()
        if "-" in part:
            lo, hi = part.split("-", 1)
            chosen.update(range(int(lo), int(hi) + 1))
        else:
            chosen.add(int(part))
    bad = [c for c in chosen if c < 0 or c >= count]
    if bad:
        raise SystemExit(f"chunk index out of range: {sorted(bad)}")
    return sorted(chosen)


def parse_chunk_log(text: str, base: dict) -> dict:
    """Parse one chunk's ctest output into counts + classified failures."""
    summary = {"total": base["total"], "passed": 0, "failed": 0,
               "skipped": 0, "not_run": 0, "killed": base["killed"],
               "exit": base["exit"], "wall_sec": base["wall_sec"],
               "summary_line_failed": None, "count_mismatch": None}
    # ctest 4.x status lines (progress prefix optional):
    #   " 17/200 Test #217: <name> ......   Passed    0.02 sec"
    #   " 15/200 Test #425: <name> ......***Failed    0.15 sec"
    #   " 50/200 Test #3505: <name> ....Subprocess aborted***Exception:   0.15 sec"
    #   "  ... Test #...: <name> ......***Timeout (600.01 seconds)"
    #   "  ... Test #...: <name> ......***Skipped" / "***Not Run" / "***Exit Code: N"
    # Dots (>=3) delimit the name column so legitimate trailing dots in names
    # survive; an optional crash descriptor ("Subprocess aborted") precedes
    # the *** marker and belongs to status, never to the test name.
    line_re = re.compile(
        r"Test\s+#(\d+):\s*(.*?)\.{3,}\s*"
        r"((?:[A-Za-z]+\s+\w+\s*)?(?:\*{3}[A-Za-z ]+|Passed))(.*)$")
    # ctest prints a test's failure output right after its status line and
    # before the next `        Start N:` / next `Test #` line. Collect bodies
    # so classification sees the assertion text, not just `***Failed`.
    bodies: dict[str, list[str]] = {}
    current_name: str | None = None
    start_re = re.compile(r"^\s*(?:\d+/\d+\s+Test\s+#\d+:|Start\s+\d+:)")
    for line in text.splitlines():
        m = line_re.search(line)
        if m:
            current_name = m.group(2).strip()
            bodies.setdefault(current_name, [])
        elif current_name is not None:
            if start_re.match(line):
                current_name = None
            else:
                bodies[current_name].append(line)

    failures: list[dict] = []
    seen_names: set[str] = set()
    for line in text.splitlines():
        # Summary reconciliation line: "93% tests passed, 1 tests failed out
        # of 200, 2 skipped".
        summary_match = re.search(
            r"(\d+)% tests passed,\s*(\d+) tests failed out of (\d+)"
            r"(?:,\s*(\d+) skipped)?", line)
        if summary_match:
            summary["summary_line_failed"] = int(summary_match.group(2))
            if summary_match.group(4):
                summary["skipped"] = int(summary_match.group(4))
            continue
        match = line_re.search(line)
        if not match:
            continue
        name, status = match.group(2).strip(), match.group(3)
        if name in seen_names:
            continue
        seen_names.add(name)
        if status == "Passed":
            summary["passed"] += 1
            continue
        if status.startswith("***Skipped") or status == "Skipped":
            summary["skipped"] += 1
            continue
        if "Not Run" in status:
            summary["not_run"] += 1
            continue
        star = status.find("***")
        how = (status[star + 3:] if star >= 0 else status).split()[0].rstrip(":").lower() or "failed"
        summary["failed"] += 1
        body_lines = [l.strip() for l in bodies.get(name, []) if l.strip()]
        # Drop Catch2 banner noise so the excerpt leads with the assertion.
        signal_lines = [l for l in body_lines
                        if not l.startswith(("Filters:", "Randomness seeded",
                                             "~~~~", "Run with -?", "------",
                                             "....", "======")) and
                        "is a Catch2" not in l]
        excerpt = " | ".join(signal_lines[:8])[:500]
        failures.append({"name": name,
                         "how": how,
                         "detail": excerpt or status.strip()[:200],
                         "category": classify(name + "\n" + "\n".join(body_lines))})
    if summary["summary_line_failed"] is not None and \
            summary["summary_line_failed"] != summary["failed"]:
        # Parsing discrepancy: keep the parsed list, flag for manual review.
        summary["count_mismatch"] = {
            "summary_line": summary["summary_line_failed"],
            "parsed": summary["failed"]}
    summary["failures"] = failures
    return summary


def run_chunk(build_dir: Path, log_path: Path, numbers: list[int],
              timeout: int, max_minutes: int) -> dict:
    # `-I` numbers are evaluated against the filtered index space whenever
    # -LE is present, while `ctest -N -LE` still prints the underlying test
    # numbers. Select the exact discovered numbers and do not repeat -LE in
    # the execution command: the explicit list is already label-filtered, and
    # repeating the filter would reinterpret those numbers densely (#2956).
    selection = "0,0,1," + ",".join(str(n) for n in numbers)
    cmd = ["ctest", "-I", selection,
           "--timeout", str(timeout), "--output-on-failure"]
    env = dict(os.environ)
    env.setdefault("QT_QPA_PLATFORM", "offscreen")
    env["CTEST_PARALLEL_LEVEL"] = "1"
    began = time.monotonic()
    killed = False
    with open(log_path, "w", encoding="utf-8") as log:
        proc = subprocess.Popen(cmd, cwd=build_dir, stdout=log,
                                stderr=subprocess.STDOUT, text=True,
                                start_new_session=True)
        try:
            proc.wait(timeout=max_minutes * 60)
        except subprocess.TimeoutExpired:
            killed = True
            os.killpg(os.getpgid(proc.pid), signal.SIGKILL)
            proc.wait()
            log.write(f"\n*** CHUNK KILLED by run_fast_suite after "
                      f"{max_minutes} min wall clock ***\n")
    wall = time.monotonic() - began
    text = log_path.read_text(encoding="utf-8", errors="replace")
    return parse_chunk_log(text, {"total": len(numbers),
                                  "killed": int(killed),
                                  "exit": proc.returncode,
                                  "wall_sec": round(wall, 2)})


def aggregate(log_root: Path, chunk_metas: list[dict]) -> dict:
    total = {"chunks": len(chunk_metas), "total": 0, "passed": 0,
             "failed": 0, "skipped": 0, "not_run": 0, "killed_chunks": 0,
             "wall_sec": 0.0, "failures": []}
    for meta in chunk_metas:
        for key in ("total", "passed", "failed", "skipped", "not_run"):
            total[key] += meta[key]
        total["killed_chunks"] += meta["killed"]
        total["wall_sec"] += meta["wall_sec"]
        for failure in meta["failures"]:
            total["failures"].append({
                "chunk": meta["chunk"], "name": failure["name"],
                "how": failure["how"], "category": failure["category"],
                "detail": failure.get("detail", "")})
    buckets: dict[str, int] = {}
    for failure in total["failures"]:
        buckets[failure["category"]] = buckets.get(failure["category"], 0) + 1
    total["categories"] = buckets
    return total


def main() -> int:
    args = parse_args()
    build_dir = args.build_dir.resolve()
    if not (build_dir / "CTestTestfile.cmake").exists() and not args.dry_run:
        print(f"refused: {build_dir} is not a configured CTest tree",
              file=sys.stderr)
        return EXIT_REFUSED

    tests = discover(build_dir, args.exclude_le)
    count = len(tests)
    chunks = [tests[i:i + args.chunk_size]
              for i in range(0, count, args.chunk_size)]
    chunk_count = len(chunks)
    covered = [number for chunk in chunks for number, _name in chunk]
    expected = [number for number, _name in tests]
    if covered != expected:
        print("refused: chunking does not cover every filtered ctest index",
              file=sys.stderr)
        return EXIT_REFUSED
    max_number = max(expected, default=0)
    log_root = (args.log_root or
                build_dir / "build-logs" / "fast-suite").resolve()

    if args.dry_run:
        print(f"fast suite: {count} tests -> {chunk_count} chunks of "
              f"{args.chunk_size} (max ctest index: {max_number}; "
              f"log root: {log_root})")
        return EXIT_OK

    log_root.mkdir(parents=True, exist_ok=True)
    summary_path = args.json or log_root / "summary.json"

    if not (args.aggregate_only or args.reparse):
        for chunk in parse_chunk_selection(args.chunks, chunk_count):
            selected = chunks[chunk]
            numbers = [number for number, _name in selected]
            start, end = min(numbers), max(numbers)
            meta_path = log_root / f"chunk-{chunk:02d}.meta.json"
            log_path = log_root / f"chunk-{chunk:02d}.log"
            print(f"[chunk {chunk:02d}] {len(numbers)} tests "
                  f"(ctest indices {start}-{end}) -> {log_path.name}", flush=True)
            summary = run_chunk(build_dir, log_path,
                                numbers, args.timeout,
                                args.max_chunk_minutes)
            meta = {"chunk": chunk, "start": start, "end": end,
                    "numbers": numbers, **summary}
            meta_path.write_text(json.dumps(meta, indent=2) + "\n",
                                 encoding="utf-8")
            print(f"[chunk {chunk:02d}] passed={summary['passed']} "
                  f"failed={summary['failed']} skipped={summary['skipped']} "
                  f"not_run={summary['not_run']} killed={summary['killed']} "
                  f"wall={summary['wall_sec']}s", flush=True)

    if args.reparse:
        # Re-parse existing chunk logs with the current parser (counts and
        # failure records only); the execution facts stay from the metas.
        for meta_path in sorted(log_root.glob("chunk-*.meta.json")):
            meta = json.loads(meta_path.read_text(encoding="utf-8"))
            log_path = log_root / meta_path.name.replace(".meta.json", ".log")
            if not log_path.exists():
                continue
            text = log_path.read_text(encoding="utf-8", errors="replace")
            parsed = parse_chunk_log(text, {
                "total": len(meta.get("numbers", [])) or
                         meta["end"] - meta["start"] + 1,
                "killed": meta.get("killed", 0),
                "exit": meta.get("exit"),
                "wall_sec": meta.get("wall_sec", 0.0)})
            meta_path.write_text(
                json.dumps({**meta, **parsed}, indent=2) + "\n",
                encoding="utf-8")
            print(f"[reparse {meta_path.name}] passed={parsed['passed']} "
                  f"failed={parsed['failed']} skipped={parsed['skipped']} "
                  f"not_run={parsed['not_run']} "
                  f"mismatch={parsed['count_mismatch'] is not None}",
                  flush=True)

    metas = []
    for meta_path in sorted(log_root.glob("chunk-*.meta.json")):
        metas.append(json.loads(meta_path.read_text(encoding="utf-8")))
    total = aggregate(log_root, metas)
    total["command"] = "scripts/dev/run_fast_suite.py"
    total["build_dir"] = str(build_dir)
    total["test_count"] = count
    total["max_ctest_index"] = max_number
    # Coverage must reflect execution evidence, not the chunking plan: with
    # `--chunks 3,7-9` (or a killed chunk) only a subset of the suite ran, so
    # comparing the plan against the discovery list would always report full
    # coverage. A ctest index counts as covered when a completed (not
    # wall-clock-killed) chunk actually selected it.
    executed_numbers: set[int] = set()
    for meta in metas:
        if meta.get("killed"):
            continue
        meta_numbers = meta.get("numbers")
        if meta_numbers is None:
            # Legacy metas (pre-#2956 chunking) carry no `numbers`; their
            # start/end are dense positions in the filtered -N list, not
            # ctest indices. Treating positions as indices reports false
            # coverage gaps whenever label exclusions leave holes above
            # len(expected), so map positions back through the current
            # discovery order (1-based: position p <-> expected[p - 1]).
            start, end = meta.get("start", 0), meta.get("end", -1)
            meta_numbers = (expected[start - 1:end]
                            if 1 <= start <= end <= len(expected) else [])
        executed_numbers.update(meta_numbers)
    total["ctest_index_coverage"] = all(n in executed_numbers for n in expected)
    summary_path.write_text(json.dumps(total, indent=2) + "\n",
                            encoding="utf-8")

    print(f"\nTOTAL: {total['passed']} passed / {total['failed']} failed / "
          f"{total['skipped']} skipped / {total['not_run']} not run "
          f"({total['killed_chunks']} chunk(s) killed, "
          f"{total['wall_sec']:.1f} s)")
    print("categories:", json.dumps(total["categories"], ensure_ascii=False))
    if args.aggregate_only or args.reparse:
        return EXIT_OK
    red = total["failed"] + total["not_run"] + total["killed_chunks"]
    return EXIT_OK if red == 0 else EXIT_FAILURE


if __name__ == "__main__":
    sys.exit(main())
