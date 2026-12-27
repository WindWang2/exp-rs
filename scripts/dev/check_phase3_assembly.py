#!/usr/bin/env python3
"""Phase 3 verification gate:
- Verifies 100% TU coverage & 0 duplicate sources across the 4 split libraries
  (plugins/framework, suitability, dataset, workflow) + plugins/assembly.
- Verifies 0 QtWidgets/qgis_gui/src/app includes in headless sub-targets.
- Verifies 0 sqlite3 includes in sicnu_dataset_core and sicnu_dataset_qa.
- Optionally validates <build>/sicnu-feature-flags.json when --build is passed.
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

GUI_LEAK_RE = re.compile(
    r'^\s*#\s*include\s*[<"](?:QtWidgets|QWidget|QDialog|QMainWindow|QAction|QMenu|QToolBar|QDockWidget|qgis_gui|app/)'
)
SQLITE_LEAK_RE = re.compile(r'^\s*#\s*include\s*[<"](?:sqlite3\.h|dataset_store_impl\.h)[>"]')


def extract_cmake_set_cpps(cmake_path: Path, var_name: str) -> list[str]:
    lines = [ln.split("#", 1)[0] for ln in cmake_path.read_text(encoding="utf-8").splitlines()]
    text = "\n".join(lines)
    m = re.search(rf"set\(\s*{re.escape(var_name)}\b(.*?)\)", text, re.S)
    if not m:
        raise RuntimeError(f"Could not find set({var_name} ...) in {cmake_path}")
    return [tok for tok in m.group(1).split() if tok.endswith(".cpp")]


def check_split(
    name: str,
    rel_dir: str,
    groups: dict[str, list[str]],
    expected_total: int,
    headless_groups: set[str],
    no_sqlite_groups: set[str] | None = None,
) -> tuple[int, list[str]]:
    errors: list[str] = []
    seen: dict[str, str] = {}
    total = 0
    base = ROOT / rel_dir
    for gname, cpps in groups.items():
        for cpp in cpps:
            total += 1
            if cpp in seen:
                errors.append(f"[{name}] duplicate TU {cpp} in {seen[cpp]} and {gname}")
            seen[cpp] = gname
            p = base / cpp
            if not p.exists():
                errors.append(f"[{name}] missing source {p.relative_to(ROOT)}")
                continue
            src = p.read_text(encoding="utf-8", errors="ignore")
            if gname in headless_groups:
                for lineno, line in enumerate(src.splitlines(), 1):
                    if GUI_LEAK_RE.search(line):
                        errors.append(f"[{name}/{gname}] GUI leak at {cpp}:{lineno}: {line.strip()}")
            if no_sqlite_groups and gname in no_sqlite_groups:
                for lineno, line in enumerate(src.splitlines(), 1):
                    if SQLITE_LEAK_RE.search(line):
                        errors.append(f"[{name}/{gname}] SQLite leak at {cpp}:{lineno}: {line.strip()}")
    if total != expected_total:
        errors.append(f"[{name}] expected {expected_total} TUs, found {total}")
    return total, errors


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--build", type=Path, default=None, help="Optional CMake build directory")
    args = ap.parse_args()

    all_errors: list[str] = []
    total_tus = 0

    # 1. src/plugins/framework (9 TUs: 7 core + 2 ui)
    pf_cmake = ROOT / "src/plugins/framework/CMakeLists.txt"
    n, errs = check_split(
        "plugins_framework",
        "src/plugins/framework",
        {
            "sicnu_plugins_framework_core": extract_cmake_set_cpps(pf_cmake, "EXPRS_FRAMEWORK_CORE_SOURCES"),
            "sicnu_plugins_framework_ui": extract_cmake_set_cpps(pf_cmake, "EXPRS_FRAMEWORK_UI_SOURCES"),
        },
        expected_total=9,
        headless_groups={"sicnu_plugins_framework_core"},
    )
    total_tus += n
    all_errors.extend(errs)

    # 2. src/suitability (20 TUs: 10 core + 7 criteria + 3 adapters)
    su_cmake = ROOT / "src/suitability/CMakeLists.txt"
    n, errs = check_split(
        "suitability",
        "src/suitability",
        {
            "sicnu_suitability_core": extract_cmake_set_cpps(su_cmake, "SICNU_SUITABILITY_CORE_SOURCES"),
            "sicnu_suitability_criteria": extract_cmake_set_cpps(su_cmake, "SICNU_SUITABILITY_CRITERIA_SOURCES"),
            "sicnu_suitability_adapters": extract_cmake_set_cpps(su_cmake, "SICNU_SUITABILITY_ADAPTER_SOURCES"),
        },
        expected_total=20,
        headless_groups={"sicnu_suitability_core", "sicnu_suitability_criteria", "sicnu_suitability_adapters"},
    )
    total_tus += n
    all_errors.extend(errs)

    # 3. src/dataset (24 TUs: 12 core + 5 store + 7 qa)
    ds_cmake = ROOT / "src/dataset/CMakeLists.txt"
    n, errs = check_split(
        "dataset",
        "src/dataset",
        {
            "sicnu_dataset_core": extract_cmake_set_cpps(ds_cmake, "SICNU_DATASET_CORE_SOURCES"),
            "sicnu_dataset_store": extract_cmake_set_cpps(ds_cmake, "SICNU_DATASET_STORE_SOURCES"),
            "sicnu_dataset_qa": extract_cmake_set_cpps(ds_cmake, "SICNU_DATASET_QA_SOURCES"),
        },
        expected_total=24,
        headless_groups={"sicnu_dataset_core", "sicnu_dataset_store", "sicnu_dataset_qa"},
        no_sqlite_groups={"sicnu_dataset_core", "sicnu_dataset_qa"},
    )
    total_tus += n
    all_errors.extend(errs)

    # 4. src/workflow (19 core TUs: 8 core_obj + 11 ir2_obj)
    wf_cmake = ROOT / "src/workflow/CMakeLists.txt"
    n, errs = check_split(
        "workflow",
        "src/workflow",
        {
            "sicnu_workflow_core_obj": extract_cmake_set_cpps(wf_cmake, "SICNU_WORKFLOW_CORE_BASE_SOURCES"),
            "sicnu_workflow_ir2_obj": extract_cmake_set_cpps(wf_cmake, "SICNU_WORKFLOW_IR2_SOURCES"),
        },
        expected_total=19,
        headless_groups={"sicnu_workflow_core_obj", "sicnu_workflow_ir2_obj"},
    )
    total_tus += n
    all_errors.extend(errs)

    # 5. src/plugins/assembly (2 headless TUs)
    n, errs = check_split(
        "domain_assembly",
        "src/plugins/assembly",
        {
            "sicnu_domain_assembly": ["domain_feature_flags.cpp", "workbench_component_host.cpp"],
        },
        expected_total=2,
        headless_groups={"sicnu_domain_assembly"},
    )
    total_tus += n
    all_errors.extend(errs)

    # Optional build artifact check
    if args.build is not None:
        ff_json = args.build / "sicnu-feature-flags.json"
        ff_hdr = args.build / "generated" / "sicnu_feature_flags.h"
        if not ff_json.exists():
            all_errors.append(f"Missing feature flags manifest: {ff_json}")
        else:
            data = json.loads(ff_json.read_text(encoding="utf-8"))
            if data.get("schema") != "sicnu.feature_flags/1":
                all_errors.append(f"Unexpected schema in {ff_json}: {data.get('schema')}")
            if len(data.get("domains", {})) != 8:
                all_errors.append(f"Expected 8 domains in {ff_json}, got {len(data.get('domains', {}))}")
        if not ff_hdr.exists():
            all_errors.append(f"Missing generated header: {ff_hdr}")

    if all_errors:
        print("Phase 3 assembly gate FAILED:")
        for e in all_errors:
            print(f"  - {e}")
        return 1

    print(
        f"Phase 3 assembly gate PASS: {total_tus} TUs verified across 11 OBJECT sub-targets "
        f"(0 duplicates, 0 GUI leaks in headless targets, 0 SQLite leaks in dataset core/qa)"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
