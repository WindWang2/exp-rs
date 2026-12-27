#!/usr/bin/env python3
"""Per-domain modular build & debug helper for exp-rs.

Maps each of the 8 functional domains (foundation, display, raster_base,
vector_base, preprocess, classification, spatial_analysis, extension) to its
exact cmake/modules.json modules, Ninja library targets, and unit test targets
so developers can compile and debug a single functional domain without building
the entire workstation.

Examples:
    python3 scripts/dev/build_domain.py --list
    python3 scripts/dev/build_domain.py --domain classification --headless --dry-run
    python3 scripts/dev/build_domain.py --domain raster_base --build /var/tmp/exp-rs-build --jobs 2
"""

from __future__ import annotations

import argparse
import json
import pathlib
import subprocess
import sys
from typing import Dict, List, Set

REPO_ROOT = pathlib.Path(__file__).resolve().parents[2]
MODULES_JSON = REPO_ROOT / "cmake" / "modules.json"

DOMAIN_SPECS: Dict[str, Dict[str, object]] = {
    "foundation": {
        "label": "基础底座 (Foundation)",
        "description": "Qt-free platform, runtime (sicnu::components), geospatial, data, contracts, SDK",
        "headless_modules": ["platform", "runtime", "geospatial", "data", "contracts", "sdk"],
        "ui_modules": [],
        "tests": ["test_component_framework", "test_digest_unification"],
    },
    "display": {
        "label": "显示与渲染 (Display & Rendering)",
        "description": "Minimal Qt/QGIS display canvas, symbology, session, and UI language base",
        "headless_modules": ["platform", "runtime", "qgis_core", "geospatial", "data"],
        "ui_modules": ["qgis_native", "qgis_gui", "ui", "display", "session"],
        "tests": ["test_component_framework", "test_theme_selector_parity"],
    },
    "raster_base": {
        "label": "Raster 基础 (Raster Base)",
        "description": "GDAL raster I/O, chunk/tile pipeline, dataset management, core raster operators",
        "headless_modules": ["platform", "runtime", "geospatial", "data", "dataset", "operators_core", "processing", "operators"],
        "ui_modules": [],
        "tests": ["test_component_framework", "test_output_archived_read"],
    },
    "vector_base": {
        "label": "矢量基础 (Vector Base)",
        "description": "Vector geometry, CRS transforms, topology, spatial indexing, analysis",
        "headless_modules": ["platform", "runtime", "geospatial", "qgis_core", "analysis", "processing"],
        "ui_modules": [],
        "tests": ["test_component_framework", "test_geospatial_jsonio_sites"],
    },
    "preprocess": {
        "label": "遥感预处理 (RS Preprocessing)",
        "description": "Radiometric/atmospheric correction, fusion, orthorectification, georeferencing",
        "headless_modules": ["platform", "runtime", "geospatial", "data", "operators_core", "processing", "operators"],
        "ui_modules": ["app_georef"],
        "tests": ["test_component_framework"],
    },
    "classification": {
        "label": "分类算法 (Classification & OBIA)",
        "description": "Supervised/unsupervised classification, OBIA segmentation, ML runtime & UI",
        "headless_modules": ["platform", "runtime", "geospatial", "data", "operators_core", "processing", "operators"],
        "ui_modules": ["app_classify", "app_obia"],
        "tests": ["test_component_framework"],
    },
    "spatial_analysis": {
        "label": "空间分析 (Spatial Analysis)",
        "description": "Terrain, hydrology, suitability modeling, temporal analysis, spectral analysis",
        "headless_modules": ["platform", "runtime", "geospatial", "data", "dataset", "analysis", "suitability", "processing", "operators"],
        "ui_modules": [],
        "tests": ["test_component_framework"],
    },
    "extension": {
        "label": "可选扩展 (Optional Extensions)",
        "description": "AI agent, PluginV1 host, experiment studio, teaching labs, CLI, workflow",
        "headless_modules": ["platform", "runtime", "sdk", "plugins", "workflow", "jobs", "task_center", "experiment", "study"],
        "ui_modules": ["agent", "experiment_studio", "teaching", "app_agent_ops", "app_shell"],
        "tests": ["test_component_framework"],
    },
}


def load_module_registry() -> Dict[str, dict]:
    data = json.loads(MODULES_JSON.read_text(encoding="utf-8"))
    return {m["name"]: m for m in data.get("modules", [])}


def resolve_domain_targets(
    domain: str,
    modules_by_name: Dict[str, dict],
    headless: bool,
    with_tests: bool,
) -> Dict[str, object]:
    spec = DOMAIN_SPECS[domain]
    selected_modules: List[str] = list(spec["headless_modules"])  # type: ignore[arg-type]
    if not headless:
        for mod in spec["ui_modules"]:  # type: ignore[attr-defined]
            if mod not in selected_modules:
                selected_modules.append(mod)

    # Validate against cmake/modules.json
    missing = [m for m in selected_modules if m not in modules_by_name]
    if missing:
        raise ValueError(f"Domain '{domain}' references unknown modules: {missing}")

    aggregate_targets = [f"module_{m}" for m in selected_modules]
    library_targets: List[str] = []
    seen_libs: Set[str] = set()
    for m in selected_modules:
        for t in modules_by_name[m].get("targets", []):
            if t not in seen_libs:
                seen_libs.add(t)
                library_targets.append(t)

    test_targets = list(spec["tests"]) if with_tests else []  # type: ignore[arg-type]
    return {
        "domain": domain,
        "label": spec["label"],
        "description": spec["description"],
        "headless": headless,
        "modules": selected_modules,
        "aggregate_targets": aggregate_targets,
        "library_targets": library_targets,
        "test_targets": test_targets,
        "build_targets": aggregate_targets + test_targets,
    }


def main(argv: List[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build & debug exp-rs by functional domain")
    parser.add_argument("--list", action="store_true", help="List all 8 functional domains and exit")
    parser.add_argument("--domain", choices=sorted(DOMAIN_SPECS.keys()), help="Functional domain to build")
    parser.add_argument("--headless", action="store_true", help="Exclude UI/shell modules for this domain")
    parser.add_argument("--with-tests", action="store_true", default=True, help="Include domain unit tests (default: true)")
    parser.add_argument("--no-tests", dest="with_tests", action="store_false", help="Exclude unit test targets")
    parser.add_argument("--build", default="build", help="CMake build directory (default: build)")
    parser.add_argument("--jobs", type=int, default=2, help="Parallel build jobs (default: 2)")
    parser.add_argument("--dry-run", action="store_true", help="Print the cmake --build command without executing")
    parser.add_argument("--json", action="store_true", help="Emit machine-readable JSON output")
    args = parser.parse_args(argv)

    modules_by_name = load_module_registry()

    if args.list:
        listing = [
            resolve_domain_targets(d, modules_by_name, args.headless, args.with_tests)
            for d in DOMAIN_SPECS
        ]
        if args.json:
            print(json.dumps(listing, ensure_ascii=False, indent=2))
        else:
            for item in listing:
                print(f"{item['domain']:18s} | {item['label']}")
                print(f"  desc    : {item['description']}")
                print(f"  modules : {', '.join(item['modules'])}")
                print(f"  tests   : {', '.join(item['test_targets']) or '(none)'}")
        return 0

    if not args.domain:
        parser.error("either --list or --domain <name> is required")

    resolved = resolve_domain_targets(args.domain, modules_by_name, args.headless, args.with_tests)
    cmd = [
        "cmake",
        "--build",
        args.build,
        "-j",
        str(max(1, args.jobs)),
        "--target",
        *resolved["build_targets"],
    ]

    if args.json:
        print(json.dumps({"plan": resolved, "command": cmd}, ensure_ascii=False, indent=2))
        if args.dry_run:
            return 0
    elif args.dry_run:
        print("Domain :", resolved["label"])
        print("Targets:", " ".join(resolved["build_targets"]))
        print("Command:", " ".join(cmd))
        return 0

    return subprocess.call(cmd)


if __name__ == "__main__":
    sys.exit(main())
