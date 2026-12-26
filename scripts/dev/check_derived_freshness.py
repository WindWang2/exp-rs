#!/usr/bin/env python3
# scripts/dev/check_derived_freshness.py — GOAL 04 (derived-data resync).
#
# One command that answers "is the committed derived data fresh?" before a PR,
# instead of discovering it in a full test run. It chains the repo's freshness
# gates (see docs/development/derived-data.md for each category's generator,
# source and regeneration command):
#
#   labs-docs          python3 scripts/gen_lab_docs.py --check
#   scientific-recipes ctest drift-free + teaching_foundation_e2e byte gates
#   algorithm-meta     ctest sidecars-agree-with-registry + D8 derived-fields
#   contract-snapshots contract_inventory --check / --census-check (byte gates)
#   help-surface       ctest phantom/uncovered + help-knowledge + zero-diff
#                      pages + documented CLI command table
#   i18n-audit         python3 scripts/audit_i18n_strings.py --selftest --gate
#   xui02-baseline     python3 tools/X-UI-02/check_theme_scaling_bypass.py
#   benchmark-host-typing  inline: data/benchmarks/spatial_scientist_tasks.json
#                      host fields must be typed ints in the #2314 vocabulary
#   pi-bridge-domains  inline: EXP_RS_TOOL_CATEGORIES carries every bridge
#                      domain the MCP allow-list admits (mission included)
#
# Exit codes: 0 = every selected category fresh; 1 = at least one stale or
# failed check (a category whose binary, script or build tree is missing is
# reported stale with a build hint — never skipped silently); 2 = usage error
# (an --only selection that is empty or names an unknown category).
#
# The ctest-backed categories need the corresponding test binaries; configure +
# build them via `cmake --preset linux-dev` first. QT_QPA_PLATFORM=offscreen
# is exported for every ctest invocation (repo test rule).

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]

# Legal typed-host values per workflow_definition_from_json (#2314): host must
# be an integer inside [HostKind::TaskPanel=0, HostKind::Workspace=1].
BENCHMARK_HOST_RANGE = (0, 1)

CATEGORIES = [
    "labs-docs",
    "scientific-recipes",
    "algorithm-meta",
    "contract-snapshots",
    "help-surface",
    "i18n-audit",
    "xui02-baseline",
    "benchmark-host-typing",
    "pi-bridge-domains",
]


RUN_BUDGET_S = 600  # the whole chain answers within ten minutes, all steps included
_deadline = float("inf")  # set by main(); steps after it are reported, not run


def run_step(
    title: str,
    cmd: list[str],
    cwd: Path | None = None,
    env_extra: dict[str, str] | None = None,
) -> dict:
    env = os.environ.copy()
    if env_extra:
        env.update(env_extra)
    remaining = _deadline - time.monotonic()
    if remaining <= 0:
        return {
            "step": title,
            "cmd": " ".join(cmd),
            "exit_code": 124,
            "ok": False,
            "output_tail": f"chain budget ({RUN_BUDGET_S}s) exhausted before this step ran",
        }
    try:
        proc = subprocess.run(
            cmd, cwd=str(cwd) if cwd else None, env=env,
            capture_output=True, text=True, timeout=remaining,
        )
    except subprocess.TimeoutExpired:
        # A wedged gate is a failed gate, never a crash of the chain itself.
        return {
            "step": title,
            "cmd": " ".join(cmd),
            "exit_code": 124,
            "ok": False,
            "output_tail": f"timed out after {int(remaining)}s (chain budget)",
        }
    except OSError as exc:
        return {
            "step": title,
            "cmd": " ".join(cmd),
            "exit_code": 127,
            "ok": False,
            "output_tail": f"cannot run: {exc}",
        }
    tail = "\n".join(
        (proc.stdout + proc.stderr).strip().splitlines()[-8:],
    )
    return {
        "step": title,
        "cmd": " ".join(cmd),
        "exit_code": proc.returncode,
        "ok": proc.returncode == 0,
        "output_tail": tail,
    }


def check_labs_docs(repo: Path) -> list[dict]:
    return [
        run_step(
            "gen_lab_docs.py --check",
            [sys.executable, "scripts/gen_lab_docs.py", "--check"],
            cwd=repo,
        ),
    ]


def check_i18n_audit(repo: Path) -> list[dict]:
    return [
        run_step(
            "audit_i18n_strings.py --selftest --gate",
            [
                sys.executable, "scripts/audit_i18n_strings.py",
                "--files", "tests/fixtures/i18n_audit_files.txt",
                "--gate", "tests/fixtures/i18n_string_baseline.json",
                "--selftest",
            ],
            cwd=repo,
        ),
    ]


def check_xui02_baseline(repo: Path) -> list[dict]:
    return [
        run_step(
            "check_theme_scaling_bypass.py",
            [sys.executable, "tools/X-UI-02/check_theme_scaling_bypass.py"],
            cwd=repo,
        ),
    ]


def check_benchmark_host_typing(repo: Path) -> list[dict]:
    path = repo / "data/benchmarks/spatial_scientist_tasks.json"
    step = {
        "step": "benchmark host fields are typed ints (#2314 vocabulary)",
        "cmd": f"parse {path.relative_to(repo)}: every \"host\" in [{BENCHMARK_HOST_RANGE[0]}, {BENCHMARK_HOST_RANGE[1]}]",
        "exit_code": 0,
        "ok": True,
        "output_tail": "",
    }
    bad: list[str] = []
    try:
        doc = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        return [{**step, "exit_code": 1, "ok": False,
                 "output_tail": f"cannot parse benchmark JSON: {exc}"}]

    def walk(node: object, where: str) -> None:
        if isinstance(node, dict):
            if "host" in node:
                host = node["host"]
                if not isinstance(host, int) or isinstance(host, bool) or not (
                    BENCHMARK_HOST_RANGE[0] <= host <= BENCHMARK_HOST_RANGE[1]
                ):
                    bad.append(f"{where}: {host!r}")
            for key, value in node.items():
                walk(value, f"{where}.{key}")
        elif isinstance(node, list):
            for i, value in enumerate(node):
                walk(value, f"{where}[{i}]")

    walk(doc, "$")
    if bad:
        step.update(
            exit_code=1, ok=False,
            output_tail="non-typed host values (want int in [%d,%d]): %s"
            % (BENCHMARK_HOST_RANGE[0], BENCHMARK_HOST_RANGE[1],
               "; ".join(bad[:8])),
        )
    else:
        step["output_tail"] = "all host fields are typed ints"
    return [step]


def check_pi_bridge_domains(repo: Path) -> list[dict]:
    # Mirrors test_mission_surface_parity "the mission family is wired into the
    # MCP allow-list and the Pi bridge" exactly: the allow-list must admit
    # "mission:" and the bridge's EXP_RS_TOOL_CATEGORIES block must carry it.
    # Broader tool-family wiring stays the parity test's job.
    ts_path = repo / "pi/exp-rs-spatial.ts"
    registry_path = repo / "src/agent/tool_catalog/surface_registry.cpp"
    step = {
        "step": "mission is wired into the MCP allow-list and the Pi bridge",
        "cmd": "grep '\"mission:\"' in src/agent/tool_catalog/surface_registry.cpp; "
               "read the default list behind process.env.EXP_RS_TOOL_CATEGORIES ?? … "
               "in pi/exp-rs-spatial.ts",
        "exit_code": 0,
        "ok": True,
        "output_tail": "",
    }
    problems: list[str] = []
    try:
        registry = registry_path.read_text(encoding="utf-8")
        if '"mission:"' not in registry:
            problems.append("MCP allow-list lacks \"mission:\"")
    except OSError as exc:
        problems.append(f"cannot read {registry_path}: {exc}")
    try:
        ts = ts_path.read_text(encoding="utf-8")
        # The bridge's default category list is the literal behind the `??`
        # fallback of its environment override; anything else on the subject
        # (doc comments, tool descriptions) is not the list.
        default = re.search(
            r'process\.env\.EXP_RS_TOOL_CATEGORIES\s*\?\?\s*"([^"]*)"', ts)
        if not default:
            problems.append("EXP_RS_TOOL_CATEGORIES default list not found "
                            "(declaration shape changed) in pi/exp-rs-spatial.ts")
        elif "mission" not in [c.strip() for c in default.group(1).split(",")]:
            problems.append("EXP_RS_TOOL_CATEGORIES default list lacks 'mission'")
    except OSError as exc:
        problems.append(f"cannot read {ts_path}: {exc}")
    if problems:
        step.update(exit_code=1, ok=False, output_tail="; ".join(problems))
    else:
        step["output_tail"] = "mission wired into both surfaces"
    return [step]


def check_contract_snapshots(repo: Path, build_dir: Path) -> list[dict]:
    tool = build_dir / "src/contracts/contract_inventory"
    if not tool.is_file():
        return [{
            "step": "contract_inventory --check",
            "cmd": f"{tool} (missing)",
            "exit_code": 2,
            "ok": False,
            "output_tail": "contract_inventory binary not built; run "
                           "`cmake --build --preset linux-dev --target contract_inventory`",
        }]
    steps = [
        run_step(
            "contract graph snapshot byte-check",
            [str(tool), "--source-root", str(repo),
             "--check", "data/contracts/contract_graph.snap.json"],
            cwd=repo,
        ),
        run_step(
            "determinism census snapshot byte-check",
            [str(tool), "--source-root", str(repo),
             "--census-check", "data/contracts/determinism_census.snap.json"],
            cwd=repo,
        ),
    ]
    return steps


def count_ctest_gates(ctest: str, build_dir: Path, regex: str) -> int | None:
    """Gates a -R selection lists, or None when ctest could not list them."""
    try:
        proc = subprocess.run(
            [ctest, "-N", "-R", regex, "--no-tests=error"],
            cwd=str(build_dir),
            env={**os.environ, "QT_QPA_PLATFORM": "offscreen"},
            capture_output=True, text=True, timeout=60,
        )
    except (subprocess.TimeoutExpired, OSError):
        return None
    if proc.returncode != 0:
        return None
    return sum(1 for line in proc.stdout.splitlines()
               if re.match(r"\s*Test\s+#\d+:", line))


def run_ctest_family(
    title: str, build_dir: Path, regex: str, min_gates: int,
) -> dict:
    ctest = shutil.which("ctest")
    if not ctest or not (build_dir / "CTestTestfile.cmake").is_file():
        return {
            "step": title,
            "cmd": f"ctest -R <family> (missing build tree at {build_dir})",
            "exit_code": 2,
            "ok": False,
            "output_tail": "configure first: cmake --preset linux-dev",
        }
    # A family regex of alternatives keeps matching after one of its gates is
    # renamed or unregistered: count the gates before trusting a green run
    # over whatever is left of the family.
    listed = count_ctest_gates(ctest, build_dir, regex)
    if listed is None or listed < min_gates:
        found = "an unlistable number" if listed is None else str(listed)
        return {
            "step": title,
            "cmd": f"ctest -R '{regex}'",
            "exit_code": 2,
            "ok": False,
            "output_tail": f"family shrank: expected at least {min_gates} gate(s), "
                           f"the selection lists {found} — a gate was renamed, "
                           "unregistered or not built",
        }
    return run_step(
        title,
        [ctest, "-R", regex, "-j1", "--output-on-failure", "--no-tests=error"],
        cwd=build_dir,
        env_extra={"QT_QPA_PLATFORM": "offscreen"},
    )


def check_scientific_recipes(build_dir: Path) -> list[dict]:
    return [
        run_ctest_family(
            "recipes drift-free vs fresh compile (byte gate)",
            build_dir,
            r"drift-free vs a fresh compile|teaching_foundation_e2e: E2E: shipped labs compile",
            min_gates=2,
        ),
    ]


def check_algorithm_meta(build_dir: Path) -> list[dict]:
    return [
        run_ctest_family(
            "algorithm_meta sidecars agree with registry descriptors",
            build_dir,
            r"sidecars agree with the registry descriptors|D8 drift: derived sidecar fields match live descriptors",
            min_gates=2,
        ),
    ]


def check_help_surface(build_dir: Path) -> list[dict]:
    return [
        run_ctest_family(
            "help/CLI surface parity + reference pages zero-diff",
            build_dir,
            r"no phantom and no uncovered commands|Shell command ids all have help knowledge|reference pages match regeneration byte-for-byte|documented CLI command table matches the implemented surface",
            min_gates=4,
        ),
    ]


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Chain the repo's derived-data freshness gates into one command.",
    )
    parser.add_argument(
        "--json", action="store_true",
        help="emit the report as JSON on stdout",
    )
    parser.add_argument(
        "--only", default=None,
        help="comma-separated category selection (default: all); a selection "
             "that is empty or names an unknown category exits 2",
    )
    parser.add_argument(
        "--repo-root", default=str(REPO_ROOT),
        help="repository root to inspect (default: the repo this script lives in)",
    )
    parser.add_argument(
        "--build-dir", default="",
        help="cmake build tree for the ctest-backed categories "
             "(default: <repo-root>/.build/linux-dev)",
    )
    args = parser.parse_args()

    selected = (
        [c.strip() for c in args.only.split(",") if c.strip()]
        if args.only is not None else list(CATEGORIES)
    )
    unknown = [c for c in selected if c not in CATEGORIES]
    if unknown:
        print(
            f"unknown category selection: {', '.join(unknown)}; "
            f"valid: {', '.join(CATEGORIES)}",
            file=sys.stderr,
        )
        return 2
    if not selected:
        print("empty category selection; valid: " + ", ".join(CATEGORIES), file=sys.stderr)
        return 2

    repo = Path(args.repo_root).resolve()
    build_dir = Path(args.build_dir).resolve() if args.build_dir else repo / ".build/linux-dev"

    runners = {
        "labs-docs": lambda: check_labs_docs(repo),
        "scientific-recipes": lambda: check_scientific_recipes(build_dir),
        "algorithm-meta": lambda: check_algorithm_meta(build_dir),
        "contract-snapshots": lambda: check_contract_snapshots(repo, build_dir),
        "help-surface": lambda: check_help_surface(build_dir),
        "i18n-audit": lambda: check_i18n_audit(repo),
        "xui02-baseline": lambda: check_xui02_baseline(repo),
        "benchmark-host-typing": lambda: check_benchmark_host_typing(repo),
        "pi-bridge-domains": lambda: check_pi_bridge_domains(repo),
    }

    global _deadline
    _deadline = time.monotonic() + RUN_BUDGET_S

    report: dict = {"repo": str(repo), "build_dir": str(build_dir), "categories": {}}
    all_ok = True
    for category in selected:
        steps = runners[category]()
        ok = all(s["ok"] for s in steps)
        report["categories"][category] = {"ok": ok, "steps": steps}
        all_ok = all_ok and ok

    report["ok"] = all_ok
    if args.json:
        print(json.dumps(report, indent=2, ensure_ascii=False))
    else:
        for category, result in report["categories"].items():
            mark = "FRESH" if result["ok"] else "STALE"
            print(f"[{mark}] {category}")
            for step in result["steps"]:
                print(f"  exit={step['exit_code']} {step['step']}")
                if not step["ok"] and step["output_tail"]:
                    for line in step["output_tail"].splitlines()[-6:]:
                        print(f"    | {line}")
        verdict = "FRESH" if all_ok else "STALE"
        print(f"derived-data freshness: {verdict}")
    return 0 if all_ok else 1


if __name__ == "__main__":
    sys.exit(main())
