#!/usr/bin/env python3
"""Phase 5 gate: verify unlocked functional-domain OBJECT sub-target splits.

Checks (zero external dependencies):
1. All 9 split libraries compose 100% of their expected .cpp TUs across their
   28 declared OBJECT sub-targets (0 dropped, 0 duplicated).
2. Every OBJECT sub-target is composed into its parent STATIC library via
   $<TARGET_OBJECTS:...>, sets POSITION_INDEPENDENT_CODE ON, and no direct .cpp
   files remain on any split parent STATIC library.
3. Configure-time isolation guards (Qt-free / GUI-free / GDAL-free / workflow-free /
   geospatial-free / grader-free / ADR-0174 jsoncpp-only allowlist) are present.
4. When --build <dir> is provided, verifies all 28 OBJECT sub-targets and all 9
   parent libraries exist in build.ninja.
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

# TU expectations reflect the tree after the digest-unification follow-up
# (standing-gates-green-202612): src/platform/digest.cpp no longer compiles
# into the *_core/*_model/*_engine sub-targets — every consumer links the
# shared sicnu_digest target instead (one count lower than the split baselines).
SPLITS = [
    {
        "cmake": "src/teaching_admin/CMakeLists.txt",
        "parent": "sicnu_teaching_admin",
        "expected_tu_count": 13,
        "subtargets": {
            "sicnu_teaching_admin_authoring": 4,
            "sicnu_teaching_admin_rubric_packs": 2,
            "sicnu_teaching_admin_adapters": 3,
            "sicnu_teaching_admin_assessment": 4,
        },
        "required_guards": [
            "sicnu_geospatial",
            "sicnu_grader",
            "Qt6::Widgets",
            "qgis_gui",
            "Qt6::Network",
            "Sicnu::app",
        ],
    },
    {
        "cmake": "src/preflight/CMakeLists.txt",
        "parent": "sicnu_preflight",
        "expected_tu_count": 9,
        "subtargets": {
            "sicnu_preflight_model": 3,
            "sicnu_preflight_rules": 3,
            "sicnu_preflight_engine": 3,
        },
        "required_guards": [
            "sicnu_data",
            "Qt6::Core",
            "Qt6::Widgets",
            "qgis_gui",
            "GDAL::GDAL",
        ],
    },
    {
        "cmake": "src/planner/CMakeLists.txt",
        "parent": "sicnu_planner",
        "expected_tu_count": 10,
        "subtargets": {
            "sicnu_planner_model": 4,
            "sicnu_planner_engine": 4,
            "sicnu_planner_projections": 2,
        },
        "required_guards": [
            "Qt6::Core",
            "Qt6::Widgets",
            "qgis_gui",
            "GDAL::GDAL",
        ],
    },
    {
        "cmake": "src/contracts/CMakeLists.txt",
        "parent": "sicnu_contracts",
        "expected_tu_count": 10,
        "subtargets": {
            "sicnu_contracts_scanners": 4,
            "sicnu_contracts_graph": 3,
            "sicnu_contracts_analysis": 3,
        },
        "required_guards": [
            "Qt6::Core",
            "Qt6::Widgets",
            "qgis_gui",
            "GDAL::GDAL",
        ],
    },
    {
        "cmake": "src/recipes/CMakeLists.txt",
        "parent": "sicnu_recipes",
        "expected_tu_count": 9,
        "subtargets": {
            "sicnu_recipes_model": 4,
            "sicnu_recipes_compiler": 3,
            "sicnu_recipes_registry": 2,
        },
        "required_guards": [
            "Qt6::Core",
            "Qt6::Widgets",
            "qgis_gui",
            "GDAL::GDAL",
        ],
    },
    {
        "cmake": "src/agentbench/CMakeLists.txt",
        "parent": "sicnu_agentbench",
        "expected_tu_count": 9,
        "subtargets": {
            "sicnu_agentbench_schema": 4,
            "sicnu_agentbench_eval": 3,
            "sicnu_agentbench_reporting": 2,
        },
        "required_guards": [
            "Qt6::Core",
            "Qt6::Widgets",
            "qgis_gui",
            "GDAL::GDAL",
        ],
    },
    {
        "cmake": "src/repair_planner/CMakeLists.txt",
        "parent": "sicnu_repair_planner",
        "expected_tu_count": 7,
        "subtargets": {
            "sicnu_repair_planner_model": 3,
            "sicnu_repair_planner_engine": 2,
            "sicnu_repair_planner_projections": 2,
        },
        "required_guards": [
            "Qt6::Core",
            "Qt6::Widgets",
            "qgis_gui",
            "GDAL::GDAL",
        ],
    },
    {
        "cmake": "src/grader/CMakeLists.txt",
        "parent": "sicnu_grader",
        "expected_tu_count": 7,
        "subtargets": {
            "sicnu_grader_model": 3,
            "sicnu_grader_engine": 2,
            "sicnu_grader_io": 2,
        },
        "required_guards": [
            "SICNU_GRADER_ALLOWED_LINKS",
            "FATAL_ERROR",
        ],
    },
    {
        "cmake": "src/agent/autonomy/CMakeLists.txt",
        "parent": "sicnu_autonomy",
        "expected_tu_count": 8,
        "subtargets": {
            "sicnu_autonomy_model": 3,
            "sicnu_autonomy_engine": 3,
            "sicnu_autonomy_observability": 2,
        },
        "required_guards": [
            "Qt6::Core",
            "Qt6::Widgets",
            "qgis_gui",
            "GDAL::GDAL",
        ],
    },
]

CPP_RE = re.compile(r"[A-Za-z0-9_\$\{\}/.-]+\.cpp\b")


def strip_comments(text: str) -> str:
    return "\n".join(line.split("#", 1)[0] for line in text.splitlines())


def extract_block(text: str, pattern: str) -> str | None:
    m = re.search(pattern, text, flags=re.MULTILINE)
    if not m:
        return None
    start = m.end()
    depth = 1
    i = start
    while i < len(text) and depth > 0:
        if text[i] == "(":
            depth += 1
        elif text[i] == ")":
            depth -= 1
        i += 1
    return text[start : i - 1]


def check_split(repo_root: Path, spec: dict, errors: list[str]) -> tuple[int, int]:
    cmake_path = repo_root / spec["cmake"]
    if not cmake_path.is_file():
        errors.append(f"Missing CMake file: {spec['cmake']}")
        return 0, 0

    raw = cmake_path.read_text(encoding="utf-8")
    clean = strip_comments(raw)

    seen_cpps: dict[str, str] = {}
    subtarget_count = 0

    for sub, expected_n in spec["subtargets"].items():
        block = extract_block(
            clean,
            rf"(?:add_library|qt_add_library)\s*\(\s*{re.escape(sub)}\s+OBJECT\b",
        )
        if block is None:
            errors.append(f"{spec['cmake']}: missing OBJECT sub-target '{sub}'")
            continue
        subtarget_count += 1
        cpps = CPP_RE.findall(block)
        if len(cpps) != expected_n:
            errors.append(
                f"{spec['cmake']}: sub-target '{sub}' has {len(cpps)} .cpp TUs, expected {expected_n}"
            )
        for cpp in cpps:
            if cpp in seen_cpps:
                errors.append(
                    f"{spec['cmake']}: duplicate .cpp '{cpp}' in '{sub}' and '{seen_cpps[cpp]}'"
                )
            seen_cpps[cpp] = sub

    if len(seen_cpps) != spec["expected_tu_count"]:
        errors.append(
            f"{spec['cmake']}: total TUs across sub-targets = {len(seen_cpps)}, expected {spec['expected_tu_count']}"
        )

    parent = spec["parent"]
    parent_block = extract_block(
        clean,
        rf"(?:add_library|qt_add_library)\s*\(\s*{re.escape(parent)}\s+STATIC\b",
    )
    if parent_block is None:
        errors.append(f"{spec['cmake']}: missing parent STATIC library '{parent}'")
    else:
        direct_cpps = CPP_RE.findall(parent_block)
        if direct_cpps:
            errors.append(
                f"{spec['cmake']}: parent '{parent}' still compiles direct .cpp files: {direct_cpps}"
            )
        for sub in spec["subtargets"]:
            token = f"$<TARGET_OBJECTS:{sub}>"
            if token not in parent_block:
                errors.append(
                    f"{spec['cmake']}: parent '{parent}' missing '{token}'"
                )

    if "POSITION_INDEPENDENT_CODE ON" not in clean:
        errors.append(f"{spec['cmake']}: missing POSITION_INDEPENDENT_CODE ON")

    if "FATAL_ERROR" not in clean:
        errors.append(f"{spec['cmake']}: missing configure-time FATAL_ERROR isolation guard")

    for guard in spec["required_guards"]:
        if guard not in clean:
            errors.append(f"{spec['cmake']}: missing isolation guard token '{guard}'")

    return subtarget_count, len(seen_cpps)


def check_build_ninja(build_dir: Path, errors: list[str]) -> int:
    ninja_file = build_dir / "build.ninja"
    if not ninja_file.is_file():
        errors.append(f"Missing build.ninja in {build_dir}")
        return 0

    content = ninja_file.read_text(encoding="utf-8", errors="ignore")
    verified = 0
    for spec in SPLITS:
        targets = [spec["parent"], *spec["subtargets"].keys()]
        for tgt in targets:
            if f"build {tgt}:" not in content and f"/{tgt}.dir/" not in content:
                errors.append(f"build.ninja: target '{tgt}' not found")
            else:
                verified += 1
    return verified


def main() -> int:
    parser = argparse.ArgumentParser(description="Verify Phase 5 functional-domain OBJECT splits")
    parser.add_argument(
        "--repo",
        type=Path,
        default=Path(__file__).resolve().parents[2],
        help="Repository root directory",
    )
    parser.add_argument(
        "--build",
        type=Path,
        default=None,
        help="Optional CMake/Ninja build directory to verify build.ninja targets",
    )
    args = parser.parse_args()

    errors: list[str] = []
    total_subs = 0
    total_tus = 0

    for spec in SPLITS:
        subs, tus = check_split(args.repo, spec, errors)
        total_subs += subs
        total_tus += tus

    ninja_verified = 0
    if args.build is not None:
        ninja_verified = check_build_ninja(args.build, errors)

    if errors:
        print("Phase 5 domain split gate: FAIL", file=sys.stderr)
        for err in errors:
            print(f"  - {err}", file=sys.stderr)
        return 1

    extra = f", build.ninja targets={ninja_verified}" if args.build is not None else ""
    print(
        f"Phase 5 domain split gate: PASS "
        f"(libraries={len(SPLITS)}, subtargets={total_subs}, tus={total_tus}, duplicates=0{extra})"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
