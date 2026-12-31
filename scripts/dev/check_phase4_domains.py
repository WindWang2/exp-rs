#!/usr/bin/env python3
"""Phase 4 gate: verify unlocked functional-domain OBJECT sub-target splits.

Checks (zero external dependencies):
1. All 6 split libraries compose 100% of their expected .cpp TUs across their
   declared OBJECT sub-targets (0 dropped, 0 duplicated).
2. Every OBJECT sub-target is composed into its parent STATIC library via
   $<TARGET_OBJECTS:...> and sets POSITION_INDEPENDENT_CODE ON.
3. Configure-time isolation guards (Qt-free / GUI-free / SQLite-free / GDAL-free /
   contracts-free / Platform-free where applicable) are present.
4. When --build <dir> is provided, verifies all 22 OBJECT sub-targets and all 6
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
        "cmake": "src/verification/CMakeLists.txt",
        "parent": "sicnu_verification",
        "expected_tu_count": 30,
        "subtargets": {
            "sicnu_verification_core": 8,
            "sicnu_verification_checks": 9,
            "sicnu_verification_packs": 4,
            "sicnu_verification_legacy_engine": 9,
        },
        "required_guards": [
            "Qt6::Core",
            "Qt6::Widgets",
            "qgis_gui",
            "GDAL::GDAL",
            "SQLite::SQLite3",
            "sicnu_contracts",
        ],
    },
    {
        "cmake": "src/experiment/CMakeLists.txt",
        "parent": "sicnu_experiment",
        "expected_tu_count": 20,
        "subtargets": {
            "sicnu_experiment_core": 8,
            "sicnu_experiment_store": 3,
            "sicnu_experiment_replay": 5,
            "sicnu_experiment_benchmark": 4,
        },
        "required_guards": [
            "Qt6::Widgets",
            "qgis_gui",
            "Qt6::Network",
            "SQLite::SQLite3",
        ],
    },
    {
        "cmake": "src/science_context/CMakeLists.txt",
        "parent": "sicnu_science_context",
        "expected_tu_count": 14,
        "subtargets": {
            "sicnu_science_context_core": 5,
            "sicnu_science_context_routing": 3,
            "sicnu_science_context_assets": 3,  # 2 unconditional + 1 conditional gdal_asset_source.cpp
            "sicnu_science_context_projections": 3,
        },
        "required_guards": [
            "Qt6::Core",
            "Qt6::Widgets",
            "qgis_gui",
            "Sicnu::ScientificStateGdal",
        ],
    },
    {
        "cmake": "src/help/CMakeLists.txt",
        "parent": "sicnu_help",
        "expected_tu_count": 14,
        "subtargets": {
            "sicnu_help_core": 5,
            "sicnu_help_diagnostics": 3,
            "sicnu_help_providers": 3,
            "sicnu_help_presenters": 3,
        },
        "required_guards": [
            "Qt6::Widgets",
            "Qt6::Network",
            "qgis_gui",
            "Sicnu::app",
            "Sicnu::operators",
        ],
    },
    {
        "cmake": "src/faultlab/CMakeLists.txt",
        "parent": "sicnu_faultlab",
        "expected_tu_count": 13,
        "subtargets": {
            "sicnu_faultlab_core": 4,
            "sicnu_faultlab_transforms": 4,
            "sicnu_faultlab_runner": 5,
        },
        "required_guards": [
            "Qt6::Core",
            "Qt6::Widgets",
            "qgis_gui",
            "GDAL::GDAL",
            "SQLite::SQLite3",
        ],
    },
    {
        "cmake": "src/experiment_studio/CMakeLists.txt",
        "parent": "sicnu_experiment_studio",
        "expected_tu_count": 12,
        "subtargets": {
            "sicnu_experiment_studio_core": 4,
            "sicnu_experiment_studio_projections": 5,
            "sicnu_experiment_studio_session": 3,
        },
        "required_guards": [
            "Qt6::Widgets",
            "qgis_gui",
            "Qt6::Network",
            "Sicnu::app",
            "Sicnu::Platform",
        ],
    },
]


def strip_comments(text: str) -> str:
    return "\n".join(line.split("#", 1)[0] for line in text.splitlines())


def extract_block(text: str, pattern: str) -> str | None:
    m = re.search(pattern, text, re.MULTILINE | re.DOTALL)
    return m.group(1) if m else None


def extract_cpps(block: str) -> list[str]:
    return re.findall(r"[A-Za-z0-9_\$\{\}/.-]+\.cpp\b", block)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", default=str(Path(__file__).resolve().parents[2]))
    parser.add_argument("--build", default=None, help="Optional CMake Ninja build directory to verify targets")
    args = parser.parse_args()

    repo = Path(args.repo)
    errors: list[str] = []
    total_subtargets = 0
    total_tus = 0

    for spec in SPLITS:
        cmake_path = repo / spec["cmake"]
        if not cmake_path.is_file():
            errors.append(f"Missing {spec['cmake']}")
            continue

        raw = cmake_path.read_text(encoding="utf-8")
        cleaned = strip_comments(raw)

        seen_cpps: dict[str, str] = {}
        lib_tus = 0

        for sub, expected_count in spec["subtargets"].items():
            total_subtargets += 1
            block = extract_block(
                cleaned,
                rf"add_library\s*\(\s*{re.escape(sub)}\s+OBJECT\b(.*?)\)",
            )
            if block is None:
                errors.append(f"{spec['cmake']}: missing OBJECT sub-target '{sub}'")
                continue

            cpps = extract_cpps(block)
            # Also collect conditional target_sources(<subtarget> ...)
            for ts_match in re.finditer(
                rf"target_sources\s*\(\s*{re.escape(sub)}\b(.*?)\)",
                cleaned,
                re.MULTILINE | re.DOTALL,
            ):
                cpps.extend(extract_cpps(ts_match.group(1)))

            if len(cpps) != expected_count:
                errors.append(
                    f"{spec['cmake']}: sub-target '{sub}' has {len(cpps)} .cpp TUs, expected {expected_count}: {cpps}"
                )

            for cpp in cpps:
                if cpp in seen_cpps:
                    errors.append(
                        f"{spec['cmake']}: duplicate .cpp '{cpp}' in '{sub}' and '{seen_cpps[cpp]}'"
                    )
                seen_cpps[cpp] = sub

            lib_tus += len(cpps)

            # Verify composition into parent
            if f"$<TARGET_OBJECTS:{sub}>" not in cleaned:
                errors.append(
                    f"{spec['cmake']}: parent '{spec['parent']}' missing $<TARGET_OBJECTS:{sub}>"
                )

        if lib_tus != spec["expected_tu_count"]:
            errors.append(
                f"{spec['cmake']}: total TUs={lib_tus}, expected {spec['expected_tu_count']}"
            )
        total_tus += lib_tus

        if "POSITION_INDEPENDENT_CODE ON" not in cleaned:
            errors.append(f"{spec['cmake']}: missing POSITION_INDEPENDENT_CODE ON")

        for guard in spec["required_guards"]:
            if guard not in cleaned:
                errors.append(f"{spec['cmake']}: missing isolation guard token '{guard}'")

        # Ensure parent library itself has no direct .cpp files left (only TARGET_OBJECTS)
        parent_block = extract_block(
            cleaned,
            rf"(?:qt_)?add_library\s*\(\s*{re.escape(spec['parent'])}\s+STATIC\b(.*?)\)",
        )
        if parent_block is None:
            errors.append(f"{spec['cmake']}: missing parent STATIC library '{spec['parent']}'")
        else:
            direct_cpps = extract_cpps(parent_block)
            if direct_cpps:
                errors.append(
                    f"{spec['cmake']}: parent '{spec['parent']}' still lists direct .cpp files: {direct_cpps}"
                )

    if args.build:
        ninja_path = Path(args.build) / "build.ninja"
        if not ninja_path.is_file():
            errors.append(f"Missing Ninja build graph: {ninja_path}")
        else:
            ninja_text = ninja_path.read_text(encoding="utf-8", errors="ignore")
            for spec in SPLITS:
                for target in [spec["parent"], *spec["subtargets"].keys()]:
                    if not re.search(rf"^build {re.escape(target)}:", ninja_text, re.MULTILINE):
                        errors.append(f"Ninja build graph missing target '{target}'")

    if errors:
        print("PHASE 4 DOMAIN GATE: FAIL", file=sys.stderr)
        for e in errors:
            print(f"  - {e}", file=sys.stderr)
        return 1

    print(
        f"PHASE 4 DOMAIN GATE: PASS "
        f"({len(SPLITS)} libraries, {total_subtargets} OBJECT sub-targets, {total_tus} TUs, 0 duplicates"
        + (f", build graph verified: {args.build}" if args.build else "")
        + ")"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
