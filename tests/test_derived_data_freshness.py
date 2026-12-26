#!/usr/bin/env python3
# tests/test_derived_data_freshness.py — GOAL 04 (derived-data resync).
#
# Hermetic self-test of scripts/dev/check_derived_freshness.py: the chain's
# verdict must be driven by the data it inspects and by nothing else —
# fresh ⇒ exit 0, stale ⇒ exit 1, a selection naming nothing the chain knows
# ⇒ exit 2, and a category whose tool or build tree is missing ⇒ stale, never
# skipped. A chain that cannot fail is worse than no chain, so every exit code
# is pinned from both sides against a throwaway repo root (no build tree, no
# dependence on the real repo's state).

import importlib.util
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[1]
CHECKER = REPO_ROOT / "scripts" / "dev" / "check_derived_freshness.py"

# Hermetic category: one JSON file under the repo root, no scripts or build
# tree involved.
HOST = "benchmark-host-typing"
TASKS = Path("data/benchmarks/spatial_scientist_tasks.json")

checks_run = 0
failures: list[str] = []


def check(name: str, condition: bool, detail: str = "") -> None:
    global checks_run
    checks_run += 1
    if condition:
        print(f"ok   {name}")
    else:
        print(f"FAIL {name}" + (f" — {detail}" if detail else ""))
        failures.append(name)


def chain(
    repo_root: Path, *extra: str, build_dir: Path | None = None,
) -> tuple[int, dict]:
    cmd = [
        sys.executable, str(CHECKER),
        "--repo-root", str(repo_root),
        "--build-dir", str(build_dir or repo_root / "no-build"),
        "--json", *extra,
    ]
    proc = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
    report = json.loads(proc.stdout) if proc.stdout.strip() else {}
    return proc.returncode, report


def categories() -> list[str]:
    """The chain's own category list, in its documented order."""
    spec = importlib.util.spec_from_file_location("check_derived_freshness", CHECKER)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return list(module.CATEGORIES)


def fixture(tasks_host) -> tempfile.TemporaryDirectory:
    td = tempfile.TemporaryDirectory()
    path = Path(td.name) / TASKS
    path.parent.mkdir(parents=True)
    path.write_text(
        json.dumps({"tasks": [{"id": "wf-001", "host": tasks_host}]}),
        encoding="utf-8",
    )
    return td


def main() -> int:
    # 1. Fresh: a typed host (#2314 vocabulary) passes and reports exactly the
    #    selected category.
    with fixture(0) as td:
        code, report = chain(Path(td), "--only", HOST)
        check("fresh data exits 0", code == 0, f"exit {code}: {report}")
        check("fresh report is ok", report.get("ok") is True)
        check("only the selected category ran",
              list(report.get("categories", {})) == [HOST])

    # 2. Stale from both sides of the vocabulary bug: the string form the
    #    benchmark shipped, and an out-of-range integer.
    for bad in ("TaskPanel", 7):
        with fixture(bad) as td:
            code, report = chain(Path(td), "--only", HOST)
            step = report.get("categories", {}).get(HOST, {}).get("steps", [{}])[0]
            check(f"stale host {bad!r} exits 1", code == 1, f"exit {code}")
            check(f"stale host {bad!r} is reported, not swallowed",
                  report.get("ok") is False and not step.get("ok", True)
                  and repr(bad) in step.get("output_tail", ""),
                  f"report: {report}")
    # JSON true arrives as a bool, which Python's isinstance(…, int) would let
    # through: the typed-host vocabulary wants a real integer.
    with fixture(True) as td:
        code, report = chain(Path(td), "--only", HOST)
        check("boolean host exits 1", code == 1 and report.get("ok") is False,
              f"exit {code}")

    # 3. Unparseable data is stale too, not a crash.
    with tempfile.TemporaryDirectory() as raw:
        path = Path(raw) / TASKS
        path.parent.mkdir(parents=True)
        path.write_text("{not json", encoding="utf-8")
        code, report = chain(Path(raw), "--only", HOST)
        check("unparseable data exits 1", code == 1 and report.get("ok") is False,
              f"exit {code}")

    # 4. Usage errors: a selection naming nothing the chain knows must never
    #    pass — neither an unknown name, nor an empty list in any spelling,
    #    nor an explicitly empty --only (only omitting --only selects all).
    for selection in ("__no_such_category__", ",", " , ", ""):
        with fixture(0) as td:
            code, _ = chain(Path(td), "--only", selection)
            check(f"selection {selection!r} is rejected with exit 2", code == 2,
                  f"exit {code}")

    # 5. Unknown next to known: still a usage error, nothing silently dropped.
    with fixture(0) as td:
        code, _ = chain(Path(td), "--only", f"{HOST},__no_such_category__")
        check("partially unknown selection is rejected with exit 2", code == 2,
              f"exit {code}")

    # 6. Missing tooling is stale with a hint, never a silent pass and never a
    #    crash of the chain: a script gate whose script is absent, and a
    #    ctest-backed category without a configured build tree.
    with fixture(0) as td:
        code, report = chain(Path(td), "--only", "labs-docs")
        step = report.get("categories", {}).get("labs-docs", {}).get("steps", [{}])[0]
        check("missing generator script exits 1", code == 1, f"exit {code}")
        # The interpreter names the file it could not open on every platform;
        # its errno wording is platform-specific and must not be asserted on.
        check("missing generator script is reported as not runnable",
              step.get("ok") is False and "gen_lab_docs.py" in step.get("output_tail", ""),
              f"step: {step}")
    with fixture(0) as td:
        code, report = chain(Path(td), "--only", "scientific-recipes")
        step = report.get("categories", {}).get("scientific-recipes", {}).get("steps", [{}])[0]
        check("missing build tree exits 1", code == 1, f"exit {code}")
        check("missing build tree carries the configure hint",
              step.get("ok") is False and "cmake --preset" in step.get("output_tail", ""),
              f"step: {step}")

    # 7. Default selection is exactly the chain's category list, in order.
    with fixture(0) as td:
        code, report = chain(Path(td))
        check("no --only inspects every category, none dropped",
              list(report.get("categories", {})) == categories(),
              f"{list(report.get('categories', {}))}")
        check("full chain over a bare fixture root is stale (exit 1)", code == 1,
              f"exit {code}")

    # 8. A family regex of alternatives keeps matching after one of its gates
    #    is renamed or unregistered: the chain must report the family shrinking
    #    instead of passing over whatever is left of it.
    with fixture(0) as td:
        build = Path(td) / "shrunken-build"
        build.mkdir()
        (build / "CTestTestfile.cmake").write_text(
            "add_test([=[Committed artifacts are drift-free vs a fresh compile]=] not-built)\n",
            encoding="utf-8")
        code, report = chain(Path(td), "--only", "scientific-recipes", build_dir=build)
        step = report.get("categories", {}).get("scientific-recipes", {}).get("steps", [{}])[0]
        check("a ctest family that lost a gate is stale (exit 1)",
              code == 1 and step.get("ok") is False, f"exit {code}: {step}")
        if shutil.which("ctest"):
            check("the shrunk family is reported with its expected gate count",
                  "family shrank" in step.get("output_tail", "")
                  and "expected at least 2 gate(s)" in step.get("output_tail", ""),
                  f"step: {step}")

    print(f"test_derived_data_freshness: {checks_run - len(failures)}/{checks_run} checks passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
