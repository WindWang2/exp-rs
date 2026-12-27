#!/usr/bin/env python3
"""Phase 6 heavyweight functional-domain split & shell bootstrap gate.

Dependency-free Python 3 verifier for:
  1. 4 heavyweight library splits (19 OBJECT sub-targets / 301 TUs):
       - src/geospatial/CMakeLists.txt       (sicnu_geospatial: 62 TU -> 5)
       - src/operators/CMakeLists.txt        (sicnu_operators: 182 TU -> 8)
       - src/app/classification/CMakeLists.txt (qgis_app_classify: 25 TU -> 3)
       - src/app/georeferencer/CMakeLists.txt  (qgis_app_georef: 32 TU -> 3)
  2. 100% source coverage (0 missing, 0 duplicated .cpp), 0 direct .cpp left on
     split parent libraries, POSITION_INDEPENDENT_CODE ON, and configure-time
     isolation guards on headless libraries.
  3. cmake/SicnuDomains.cmake aggregate domain target registration (10 targets)
     wiring Phase 4, Phase 5, and Phase 6 sub-targets.
  4. src/app/CMakeLists.txt headless sicnu_app_component_bootstrap OBJECT target
     wiring into sicnu_geo_rs_shell.
  5. Optional --build <dir> Ninja build graph completeness check.
"""

from __future__ import annotations

import argparse
import pathlib
import re
import sys
from typing import Dict, List, Set, Tuple

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]

SPLIT_SPECS: List[Dict[str, object]] = [
    {
        "cmake": "src/geospatial/CMakeLists.txt",
        "parent": "sicnu_geospatial",
        "expected_tu_count": 62,
        "subtargets": {
            "rs_geospatial_foundation": 11,
            "rs_geospatial_raster_io": 19,
            "rs_geospatial_vector_io": 4,
            "rs_geospatial_cloud_fabric": 21,
            "rs_geospatial_multidim_doctor": 7,
        },
        "required_guards": [
            "Qt6::Core",
            "Qt6::Gui",
            "Qt6::Widgets",
            "qgis_core",
            "qgis_gui",
            "Sicnu::app",
        ],
    },
    {
        "cmake": "src/operators/CMakeLists.txt",
        "parent": "sicnu_operators",
        "expected_tu_count": 182,
        "subtargets": {
            "rs_operators_framework": 11,
            "rs_operators_io_gdal": 10,
            "rs_operators_preprocess": 28,
            "rs_operators_spectral_spatial": 35,
            "rs_operators_sar": 23,
            "rs_operators_temporal_change": 28,
            "rs_operators_classification": 20,
            "rs_operators_model_runtime": 27,
        },
        "required_guards": [
            "Qt6::Widgets",
            "qgis_gui",
            "Sicnu::app",
        ],
    },
    {
        "cmake": "src/app/classification/CMakeLists.txt",
        "parent": "qgis_app_classify",
        "expected_tu_count": 25,
        "subtargets": {
            "rs_classify_workflow": 5,
            "rs_classify_roi_tools": 7,
            "rs_classify_ui": 13,
        },
        "required_guards": [],
    },
    {
        "cmake": "src/app/georeferencer/CMakeLists.txt",
        "parent": "qgis_app_georef",
        "expected_tu_count": 32,
        "subtargets": {
            "rs_georef_core": 9,
            "rs_georef_canvas_tools": 8,
            "rs_georef_ui": 15,
        },
        "required_guards": [],
    },
]

EXPECTED_DOMAIN_TARGETS = [
    "domain_foundation",
    "domain_display",
    "domain_raster_base",
    "domain_vector_base",
    "domain_preprocess",
    "domain_classification",
    "domain_spatial_analysis",
    "domain_extension",
    "domain_agent_headless",
    "domain_headless_all",
]


def strip_comments(text: str) -> str:
    return "\n".join(line.split("#", 1)[0] for line in text.splitlines())


def extract_block(text: str, pattern: str) -> str | None:
    m = re.search(pattern, text, flags=re.DOTALL)
    return m.group(1) if m else None


def extract_cpps_from_text(text: str) -> List[str]:
    return [tok for tok in re.findall(r"[A-Za-z0-9_./-]+\.cpp", text)]


def resolve_var_cpps(clean_text: str, var_name: str) -> List[str]:
    cpps: List[str] = []
    for m in re.finditer(
        rf"(?:set|list\s*\(\s*APPEND)\s*\(?\s*{re.escape(var_name)}\b(.*?)\)",
        clean_text,
        flags=re.DOTALL,
    ):
        cpps.extend(extract_cpps_from_text(m.group(1)))
    return cpps


def check_split_library(spec: Dict[str, object], errors: List[str]) -> Tuple[int, int]:
    cmake_rel = str(spec["cmake"])
    parent = str(spec["parent"])
    expected_total = int(spec["expected_tu_count"])
    subtargets: Dict[str, int] = spec["subtargets"]  # type: ignore[assignment]
    required_guards: List[str] = spec["required_guards"]  # type: ignore[assignment]

    cmake_path = REPO_ROOT / cmake_rel
    if not cmake_path.is_file():
        errors.append(f"Missing CMake file: {cmake_rel}")
        return 0, 0

    raw = cmake_path.read_text(encoding="utf-8")
    clean = strip_comments(raw)
    lib_dir = cmake_path.parent

    if "POSITION_INDEPENDENT_CODE ON" not in clean:
        errors.append(f"{cmake_rel}: missing POSITION_INDEPENDENT_CODE ON")

    for guard in required_guards:
        if guard not in clean:
            errors.append(f"{cmake_rel}: missing configure-time guard for {guard}")

    seen_cpps: Dict[str, str] = {}
    total_found = 0

    for sub, expected_count in subtargets.items():
        block = extract_block(
            clean,
            rf"add_library\s*\(\s*{re.escape(sub)}\s+OBJECT\b(.*?)\)",
        )
        if block is None:
            errors.append(f"{cmake_rel}: missing OBJECT sub-target {sub}")
            continue

        cpps = extract_cpps_from_text(block)
        # Also resolve ${VAR} references inside add_library(sub OBJECT ${VAR})
        for vm in re.finditer(r"\$\{([A-Za-z0-9_]+)\}", block):
            cpps.extend(resolve_var_cpps(clean, vm.group(1)))

        if len(cpps) != expected_count:
            errors.append(
                f"{cmake_rel}: {sub} has {len(cpps)} .cpp TUs (expected {expected_count})"
            )

        for cpp in cpps:
            if not (lib_dir / cpp).is_file():
                errors.append(f"{cmake_rel}: {sub} references non-existent file {cpp}")
            if cpp in seen_cpps:
                errors.append(
                    f"{cmake_rel}: duplicate TU {cpp} in {seen_cpps[cpp]} and {sub}"
                )
            seen_cpps[cpp] = sub
        total_found += len(cpps)

    if total_found != expected_total:
        errors.append(
            f"{cmake_rel}: total split TUs={total_found} (expected {expected_total})"
        )

    # Check parent target has 0 direct .cpp sources and consumes all sub-targets
    parent_block = extract_block(
        clean,
        rf"(?:qt_)?add_library\s*\(\s*{re.escape(parent)}\s+(?:STATIC|SHARED)\b(.*?)\)",
    )
    if parent_block is None:
        errors.append(f"{cmake_rel}: missing parent library {parent}")
    else:
        direct_cpps = extract_cpps_from_text(parent_block)
        if direct_cpps:
            errors.append(
                f"{cmake_rel}: parent {parent} still compiles direct .cpp files: {direct_cpps}"
            )
        for sub in subtargets:
            token = f"$<TARGET_OBJECTS:{sub}>"
            if token not in clean:
                errors.append(
                    f"{cmake_rel}: parent {parent} missing {token}"
                )

    return len(subtargets), total_found


def check_domains_cmake(errors: List[str]) -> None:
    path = REPO_ROOT / "cmake/SicnuDomains.cmake"
    if not path.is_file():
        errors.append("Missing cmake/SicnuDomains.cmake")
        return
    clean = strip_comments(path.read_text(encoding="utf-8"))
    for dt in EXPECTED_DOMAIN_TARGETS:
        short = dt.removeprefix("domain_")
        if not re.search(rf"_sicnu_add_domain_target\s*\(\s*{re.escape(short)}\b", clean):
            errors.append(f"cmake/SicnuDomains.cmake: missing domain target {dt}")
    for spec in SPLIT_SPECS:
        for sub in spec["subtargets"]:  # type: ignore[union-attr]
            if sub not in clean:
                errors.append(f"cmake/SicnuDomains.cmake: Phase 6 sub-target {sub} not wired")
    if "sicnu_app_component_bootstrap" not in clean:
        errors.append("cmake/SicnuDomains.cmake: sicnu_app_component_bootstrap not wired")


def check_shell_bootstrap(errors: List[str]) -> None:
    for rel in [
        "src/app/component_shell_bootstrap.h",
        "src/app/component_shell_bootstrap.cpp",
        "tests/components/test_shell_component_bootstrap.cpp",
    ]:
        if not (REPO_ROOT / rel).is_file():
            errors.append(f"Missing shell bootstrap file: {rel}")

    app_cmake = strip_comments((REPO_ROOT / "src/app/CMakeLists.txt").read_text(encoding="utf-8"))
    if "add_library(sicnu_app_component_bootstrap OBJECT" not in app_cmake:
        errors.append("src/app/CMakeLists.txt: missing sicnu_app_component_bootstrap OBJECT target")
    if "$<TARGET_OBJECTS:sicnu_app_component_bootstrap>" not in app_cmake:
        errors.append("src/app/CMakeLists.txt: sicnu_geo_rs_shell missing $<TARGET_OBJECTS:sicnu_app_component_bootstrap>")
    for forbidden in ("Qt6::Widgets", "qgis_gui", "qgis_core"):
        if forbidden not in app_cmake:
            errors.append(f"src/app/CMakeLists.txt: missing bootstrap guard for {forbidden}")

    tc_cmake = strip_comments(
        (REPO_ROOT / "tests/components/CMakeLists.txt").read_text(encoding="utf-8")
    )
    if "test_shell_component_bootstrap" not in tc_cmake:
        errors.append("tests/components/CMakeLists.txt: missing test_shell_component_bootstrap")


def check_ninja_build(build_dir: pathlib.Path, errors: List[str]) -> None:
    ninja_file = build_dir / "build.ninja"
    if not ninja_file.is_file():
        errors.append(f"--build specified but {ninja_file} does not exist")
        return
    ninja_text = ninja_file.read_text(encoding="utf-8", errors="ignore")

    required_targets: List[str] = [
        "sicnu_app_component_bootstrap",
        "test_shell_component_bootstrap",
        *EXPECTED_DOMAIN_TARGETS,
    ]
    for spec in SPLIT_SPECS:
        required_targets.append(str(spec["parent"]))
        required_targets.extend(spec["subtargets"].keys())  # type: ignore[union-attr]

    missing: List[str] = []
    for target in required_targets:
        if f"build {target}:" not in ninja_text and f"build {target} " not in ninja_text:
            missing.append(target)
    if missing:
        errors.append(f"{ninja_file}: missing Ninja targets: {', '.join(missing)}")


def main() -> int:
    parser = argparse.ArgumentParser(description="Verify Phase 6 heavyweight domain splits")
    parser.add_argument(
        "--build",
        type=pathlib.Path,
        default=None,
        help="Optional CMake/Ninja build directory to verify generated target graph",
    )
    args = parser.parse_args()

    errors: List[str] = []
    total_subtargets = 0
    total_tus = 0

    for spec in SPLIT_SPECS:
        n_sub, n_tu = check_split_library(spec, errors)
        total_subtargets += n_sub
        total_tus += n_tu

    check_domains_cmake(errors)
    check_shell_bootstrap(errors)

    if args.build is not None:
        check_ninja_build(args.build, errors)

    if errors:
        print("Phase 6 gate FAILED:")
        for e in errors:
            print(f"  - {e}")
        return 1

    mode = f" + Ninja graph ({args.build})" if args.build else ""
    print(
        f"Phase 6 gate PASSED: {len(SPLIT_SPECS)} heavyweight libs / "
        f"{total_subtargets} OBJECT sub-targets / {total_tus} TUs + "
        f"{len(EXPECTED_DOMAIN_TARGETS)} domain_* targets + sicnu_app_component_bootstrap{mode}"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
