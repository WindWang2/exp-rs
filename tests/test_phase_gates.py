#!/usr/bin/env python3
"""test_phase_gates.py — aggregate driver for the standing phase-split gates.

Runs the per-phase gate scripts (Phase 2-8 componentization splits, domain
targets, module includes) against this repository and prints one summary row
per execution. The exit code is 0 only when every executed row exits 0 —
failures are never swallowed. This script is the single CTest entry point
(`ctest -R '^phase_gates$'`, LABELS SLOW); each gate can also be executed
alone via `--only <script-stem>`.

Rows: every gate always gets a *static* row (no build tree needed, works on a
clean checkout). Gates that accept `--build` additionally get a *build* row
when `--build <dir>` is passed (they then verify build.ninja /
compile_commands.json / configure-generated artifacts, all present right
after configure).

Usage:
    python3 tests/test_phase_gates.py                          # static rows
    python3 tests/test_phase_gates.py --build .build/linux-dev # + build rows
    python3 tests/test_phase_gates.py --only check_phase4_domains
    python3 tests/test_phase_gates.py --json

Exit codes: 0 all executed rows passed; 1 at least one row failed (or a gate
could not be executed); 2 refused (bad arguments).
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
import time
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
SCRIPTS = REPO / "scripts" / "dev"

# (script stem, supports --build, supports --repo, per-row timeout seconds)
GATES = [
    ("check_phase3_assembly", True, False, 120),
    ("check_phase4_domains", True, True, 120),
    ("check_phase5_domains", True, True, 120),
    ("check_phase6_heavy_domains", True, False, 120),
    ("check_phase7_display_cli", True, True, 120),
    ("check_domain_targets", False, True, 120),
    ("check_module_includes", True, True, 240),
    ("check_phase8_processing_shell", True, False, 120),
]


def run_row(stem: str, extra: list[str], timeout: int) -> dict:
    script = SCRIPTS / f"{stem}.py"
    argv = [sys.executable, str(script), *extra]
    row = {"name": stem, "mode": "build" if "--build" in extra else "static",
           "argv": " ".join(extra) if extra else "(static)"}
    t0 = time.monotonic()
    try:
        proc = subprocess.run(argv, cwd=str(REPO), capture_output=True,
                              text=True, encoding="utf-8", errors="replace",
                              timeout=timeout)
        out = (proc.stdout or "") + (proc.stderr or "")
        row.update(exit=proc.returncode, seconds=round(time.monotonic() - t0, 2))
        lines = [ln for ln in out.splitlines() if ln.strip()]
        row["head"] = lines[0][:160] if lines else "(no output)"
        if proc.returncode != 0:
            row["tail"] = "\n".join(lines[-10:])[:2000]
    except subprocess.TimeoutExpired:
        row.update(exit=-1, seconds=round(time.monotonic() - t0, 2),
                   head=f"TIMEOUT after {timeout}s", tail="")
    except OSError as exc:
        row.update(exit=-1, seconds=round(time.monotonic() - t0, 2),
                   head=f"could not execute: {exc}", tail="")
    row["ok"] = row["exit"] == 0
    return row


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--repo", type=Path, default=REPO,
                    help="Repository root (default: this script's repo)")
    ap.add_argument("--build", type=Path, default=None,
                    help="CMake build dir: adds a build-graph row per gate that supports --build")
    ap.add_argument("--only", default=None,
                    help="Run a single gate by script stem (e.g. check_phase4_domains)")
    ap.add_argument("--json", action="store_true", help="Machine-readable JSON summary")
    ap.add_argument("--list", action="store_true", help="List known gates and exit")
    args = ap.parse_args(argv)

    if args.list:
        for stem, supports_build, _, timeout in GATES:
            print(f"{stem:<32} --build={'yes' if supports_build else 'no ':<3} timeout={timeout}s")
        return 0

    repo = args.repo.resolve()
    # Gate subprocesses run with cwd=REPO, so a relative --build resolves
    # against REPO there; resolve it the same way here for the pre-check below.
    build_dir = None
    if args.build is not None:
        build_dir = Path(args.build)
        if not build_dir.is_absolute():
            build_dir = repo / build_dir
    if not (repo / "cmake" / "modules.json").is_file():
        print(f"phase_gates: not a registry repo (no cmake/modules.json under {repo})",
              file=sys.stderr)
        return 2
    selected = [(s, b, r, t) for (s, b, r, t) in GATES
                if args.only is None or s == args.only]
    if not selected:
        print(f"phase_gates: unknown gate '{args.only}' (--list to see names)",
              file=sys.stderr)
        return 2

    rows: list[dict] = []
    # check_module_includes silently degrades to its weak static analysis and
    # exits 0 when the --build dir has no compile_commands.json (unlike the
    # phase3-7 gates, which fail closed on missing artifacts) — refuse that
    # row up front instead of reporting a green row that verified nothing.
    includes_refused = (
        build_dir is not None
        and not (build_dir / "compile_commands.json").is_file()
    )
    for stem, supports_build, supports_repo, timeout in selected:
        static_extra = ["--repo", str(repo)] if supports_repo else []
        rows.append(run_row(stem, static_extra, timeout))
        if build_dir is not None and supports_build:
            if stem == "check_module_includes" and includes_refused:
                rows.append({"name": stem, "mode": "build", "argv": "",
                             "exit": 1, "seconds": 0.0, "ok": False,
                             "head": f"refused: compile_commands.json missing in {build_dir}",
                             "tail": ""})
                continue
            build_extra = ["--build", str(build_dir)]
            if supports_repo:
                build_extra = ["--repo", str(repo), *build_extra]
            rows.append(run_row(stem, build_extra, timeout))

    if args.json:
        print(json.dumps({"repo": str(repo), "build": str(args.build) if args.build else None,
                          "rows": rows,
                          "failed": sum(1 for r in rows if not r["ok"])}, indent=2))
    else:
        bmode = f", build={args.build}" if args.build else ""
        print(f"phase gates summary (repo={repo}{bmode}):")
        print(f"  {'script':<30} {'mode':<6} {'exit':>5} {'ok':>4} {'sec':>7}  first output line")
        for r in rows:
            print(f"  {r['name']:<30} {r['mode']:<6} {r['exit']:>5} "
                  f"{'yes' if r['ok'] else 'NO':>4} {r['seconds']:>7}  {r['head']}")
        for r in rows:
            if not r["ok"]:
                print(f"  FAIL {r['name']} [{r['mode']}] — tail of output:")
                for line in (r.get("tail") or r["head"]).splitlines():
                    print(f"    {line}")

    failed = sum(1 for r in rows if not r["ok"])
    if not args.json:
        print(f"{'OK' if failed == 0 else 'FAILED'}: "
              f"{len(rows) - failed}/{len(rows)} rows passed")
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
