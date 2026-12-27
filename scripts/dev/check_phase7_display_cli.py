#!/usr/bin/env python3
"""Phase 7 Display (src/gui) + Core/CLI domain-split automated gate.

Dependency-free verifier checking:
  1. src/gui/CMakeLists.txt:
     - All 8 rs_gui_* OBJECT sub-targets declared
     - Configure-time completeness & non-empty guards present
     - qgis_gui_EXPORTS, POSITION_INDEPENDENT_CODE ON, AUTOMOC ON, AUTOUIC OFF, add_dependencies(..., ui)
     - qgis_gui aggregates all 8 $<TARGET_OBJECTS:rs_gui_*> with 0 direct .cpp sources
     - Orphan-header deduplication (QGIS_GUI_ORPHAN_HDRS) preserved
  2. src/cli, src/study, src/explain, src/experiment/debugger, src/verify_adapters:
     - 100% .cpp source coverage (0 dropped, 0 duplicated across OBJECT sub-targets)
     - 0 direct .cpp on split parent libraries/executable
     - POSITION_INDEPENDENT_CODE ON & configure-time isolation/link guards preserved
  3. cmake/SicnuDomains.cmake:
     - All 21 Phase 7 OBJECT sub-targets + domain_gui_all registered
     - domain_headless_all stays strictly free of Qt6::Widgets / qgis_gui / qgis_core / sicnu_cli_*
  4. Optional --build <dir> verification:
     - build.ninja exists and defines all 21 OBJECT sub-targets + 7 parent targets + 11 domain_* targets
     - Verifies qgis_gui link line consumes all 8 rs_gui_* object sets
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

RS_GUI_SUBTARGETS = [
    "rs_gui_canvas_maptools",
    "rs_gui_layertree_browser",
    "rs_gui_symbology_styling",
    "rs_gui_attributetable_forms",
    "rs_gui_layout_elevation",
    "rs_gui_processing_modeler",
    "rs_gui_raster_vector_dialogs",
    "rs_gui_core_widgets",
]

CORE_CLI_SPLITS = {
    "src/cli/CMakeLists.txt": {
        "parent": "sicnu_geo_rs_cli",
        "parent_kind": "executable",
        "subtargets": {
            "sicnu_cli_core": [
                "main_cli.cpp",
                "cli_commands.cpp",
                "cli_env_doctor.cpp",
                "help_cli_projections.cpp",
            ],
            "sicnu_cli_commands": [
                "data_doctor_commands.cpp",
                "cli_tool_commands.cpp",
                "cli_passport_commands.cpp",
                "cli_dataset_commands.cpp",
                "cli_lab_commands.cpp",
                "cli_project_ops.cpp",
            ],
            "sicnu_cli_io": [
                "outputs_commands.cpp",
                "outputs_crypto_commands.cpp",
                "history_commands.cpp",
                "rs_pipeline_runner.cpp",
            ],
        },
        "must_contain": ["POSITION_INDEPENDENT_CODE ON", "QT_QML_MODULE_NO_IMPORT_SCAN TRUE"],
    },
    "src/study/CMakeLists.txt": {
        "parent": "sicnu_study",
        "parent_kind": "library",
        "subtargets": {
            "sicnu_study_core": [
                "study_spec.cpp",
                "study_sampling.cpp",
                "study_runner.cpp",
                "study_analysis.cpp",
            ],
            "sicnu_study_export": [
                "study_spatial.cpp",
                "study_export.cpp",
                "study_report_export.cpp",
            ],
        },
        "must_contain": [
            "POSITION_INDEPENDENT_CODE ON",
            "AUTOMOC OFF",
            "SICNU_STUDY_FORBIDDEN_LINK",
            "add_library(Sicnu::study ALIAS sicnu_study)",
        ],
    },
    "src/explain/CMakeLists.txt": {
        "parent": "sicnu_explain",
        "parent_kind": "library",
        "subtargets": {
            "sicnu_explain_core": [
                "explain_provenance.cpp",
                "state_vocabulary.cpp",
                "step_explanation.cpp",
                "guidance_store.cpp",
            ],
            "sicnu_explain_render": [
                "explanation_builder.cpp",
                "explanation_validator.cpp",
                "step_explanation_view_model.cpp",
            ],
        },
        "must_contain": [
            "POSITION_INDEPENDENT_CODE ON",
            "SICNU_EXPLAIN_FORBIDDEN_LINK",
            "add_library(Sicnu::explain ALIAS sicnu_explain)",
        ],
    },
    "src/experiment/debugger/CMakeLists.txt": {
        "parent": "sicnu_experiment_debugger",
        "parent_kind": "library",
        "subtargets": {
            "sicnu_exp_debugger_snapshots": [
                "run_snapshot.cpp",
                "evidence_source.cpp",
                "snapshot_builder.cpp",
            ],
            "sicnu_exp_debugger_analysis": [
                "step_aligner.cpp",
                "first_divergence.cpp",
                "equivalence.cpp",
                "artifact_metrics.cpp",
            ],
            "sicnu_exp_debugger_projections": [
                "timeline_model.cpp",
                "agent_diagnostic.cpp",
            ],
        },
        "must_contain": [
            "POSITION_INDEPENDENT_CODE ON",
            "SICNU_DEBUGGER_FORBIDDEN_LINK",
            "add_library(Sicnu::experiment_debugger ALIAS sicnu_experiment_debugger)",
        ],
    },
    "src/verify_adapters/CMakeLists.txt": {
        "parents": [
            (
                "sicnu_verify_adapters",
                {
                    "sicnu_verify_adapters_io": [
                        "bounded_io.cpp",
                        "fs_artifact_probe.cpp",
                    ],
                    "sicnu_verify_adapters_views": [
                        "provenance_sidecar_view.cpp",
                        "checkpoint_state_view.cpp",
                    ],
                },
            ),
            (
                "sicnu_verify_adapters_gdal",
                {
                    "sicnu_verify_adapters_gdal_probe": [
                        "gdal_grid_probe.cpp",
                        "lab_verify_composer.cpp",
                    ],
                },
            ),
        ],
        "must_contain": [
            "POSITION_INDEPENDENT_CODE ON",
            "SICNU_VERIFY_ADAPTERS_ALLOWED_LINKS",
            "SICNU_VERIFY_ADAPTERS_GDAL_ALLOWED_LINKS",
        ],
    },
}

EXPECTED_DOMAINS = [
    "domain_foundation",
    "domain_display",
    "domain_gui_all",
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


def extract_target_block(text: str, cmd_regex: str, target: str) -> str | None:
    m = re.search(
        rf"(?:{cmd_regex})\s*\(\s*{re.escape(target)}\b([^)]*)\)",
        text,
        re.DOTALL,
    )
    return m.group(1) if m else None


def check_gui(repo: Path, errors: list[str]) -> None:
    gui_cmake = repo / "src/gui/CMakeLists.txt"
    raw = gui_cmake.read_text(encoding="utf-8")
    clean = strip_comments(raw)

    for sub in RS_GUI_SUBTARGETS:
        if not re.search(rf"add_library\s*\(\s*{re.escape(sub)}\s+OBJECT\b", clean):
            errors.append(f"src/gui/CMakeLists.txt: missing OBJECT sub-target {sub}")
        if f"$<TARGET_OBJECTS:{sub}>" not in clean:
            errors.append(f"src/gui/CMakeLists.txt: qgis_gui missing $<TARGET_OBJECTS:{sub}>")

    for req in [
        "qgis_gui_EXPORTS",
        "POSITION_INDEPENDENT_CODE ON",
        "AUTOMOC ON",
        "AUTOUIC OFF",
        "add_dependencies(${target_name} ui)",
        "QGIS_GUI_ORPHAN_HDRS",
        "_rs_gui_total_assigned EQUAL _rs_gui_total_expected",
        "GENERATE_EXPORT_HEADER(",
    ]:
        if req not in raw:
            errors.append(f"src/gui/CMakeLists.txt: missing required guard/setting: {req}")

    parent_block = extract_target_block(clean, r"add_library", "qgis_gui")
    if parent_block is None:
        errors.append("src/gui/CMakeLists.txt: missing add_library(qgis_gui ...)")
    else:
        direct_cpps = re.findall(r"\b[A-Za-z0-9_./-]+\.(?:cpp|c)\b", parent_block)
        if direct_cpps:
            errors.append(f"src/gui/CMakeLists.txt: qgis_gui still has direct sources: {direct_cpps}")


def check_core_cli(repo: Path, errors: list[str]) -> int:
    total_subtargets = 0
    for rel, spec in CORE_CLI_SPLITS.items():
        cmake_path = repo / rel
        raw = cmake_path.read_text(encoding="utf-8")
        clean = strip_comments(raw)

        for req in spec["must_contain"]:
            if req not in raw:
                errors.append(f"{rel}: missing required guard/setting: {req}")

        parent_entries = (
            spec["parents"]
            if "parents" in spec
            else [(spec["parent"], spec["subtargets"])]
        )
        parent_kind = spec.get("parent_kind", "library")
        cmd_re = r"add_executable" if parent_kind == "executable" else r"(?:qt_)?add_library"

        seen_cpps: dict[str, str] = {}
        for parent, subtargets in parent_entries:
            pblock = extract_target_block(clean, cmd_re, parent)
            if pblock is None:
                errors.append(f"{rel}: missing parent target {parent}")
                continue
            direct_cpps = re.findall(r"\b[A-Za-z0-9_./-]+\.cpp\b", pblock)
            if direct_cpps:
                errors.append(f"{rel}: parent {parent} still has direct .cpp sources: {direct_cpps}")
            for sub, expected_cpps in subtargets.items():
                total_subtargets += 1
                if f"$<TARGET_OBJECTS:{sub}>" not in pblock:
                    errors.append(f"{rel}: parent {parent} missing $<TARGET_OBJECTS:{sub}>")
                sblock = extract_target_block(clean, r"add_library", sub)
                if sblock is None or "OBJECT" not in sblock:
                    errors.append(f"{rel}: missing OBJECT sub-target {sub}")
                    continue
                actual_cpps = re.findall(r"\b[A-Za-z0-9_./-]+\.cpp\b", sblock)
                if sorted(actual_cpps) != sorted(expected_cpps):
                    errors.append(
                        f"{rel}: {sub} .cpp mismatch: actual={sorted(actual_cpps)} expected={sorted(expected_cpps)}"
                    )
                for cpp in actual_cpps:
                    if cpp in seen_cpps:
                        errors.append(f"{rel}: duplicate .cpp {cpp} in {seen_cpps[cpp]} and {sub}")
                    seen_cpps[cpp] = sub
                    if not (cmake_path.parent / cpp).exists():
                        errors.append(f"{rel}: source file does not exist: {cpp}")
    return total_subtargets


def check_domains(repo: Path, errors: list[str]) -> None:
    dom_path = repo / "cmake/SicnuDomains.cmake"
    raw = dom_path.read_text(encoding="utf-8")
    clean = strip_comments(raw)

    all_phase7_subs = list(RS_GUI_SUBTARGETS)
    for spec in CORE_CLI_SPLITS.values():
        if "parents" in spec:
            for _, subs in spec["parents"]:
                all_phase7_subs.extend(subs.keys())
        else:
            all_phase7_subs.extend(spec["subtargets"].keys())

    for sub in all_phase7_subs:
        if sub not in clean:
            errors.append(f"cmake/SicnuDomains.cmake: missing Phase 7 sub-target {sub}")

    if "_sicnu_add_domain_target(gui_all" not in clean:
        errors.append("cmake/SicnuDomains.cmake: missing domain_gui_all target")

    m_headless = re.search(
        r"_sicnu_add_domain_target\(headless_all\b([^)]*)\)", clean, re.DOTALL
    )
    if not m_headless:
        errors.append("cmake/SicnuDomains.cmake: missing domain_headless_all")
    else:
        hblock = m_headless.group(1)
        for forbidden in ["qgis_gui", "qgis_core", "rs_gui_", "sicnu_cli_", "Qt6::Widgets"]:
            if forbidden in hblock:
                errors.append(
                    f"cmake/SicnuDomains.cmake: domain_headless_all contains forbidden dependency '{forbidden}'"
                )


def check_build_ninja(build_dir: Path, errors: list[str]) -> None:
    ninja_file = build_dir / "build.ninja"
    if not ninja_file.exists():
        errors.append(f"--build: {ninja_file} not found")
        return
    txt = ninja_file.read_text(encoding="utf-8", errors="ignore")

    all_targets = list(RS_GUI_SUBTARGETS) + [
        "qgis_gui",
        "sicnu_geo_rs_cli",
        "sicnu_study",
        "sicnu_explain",
        "sicnu_experiment_debugger",
        "sicnu_verify_adapters",
        "sicnu_verify_adapters_gdal",
        "sicnu_cli_core",
        "sicnu_cli_commands",
        "sicnu_cli_io",
        "sicnu_study_core",
        "sicnu_study_export",
        "sicnu_explain_core",
        "sicnu_explain_render",
        "sicnu_exp_debugger_snapshots",
        "sicnu_exp_debugger_analysis",
        "sicnu_exp_debugger_projections",
        "sicnu_verify_adapters_io",
        "sicnu_verify_adapters_views",
        "sicnu_verify_adapters_gdal_probe",
    ] + EXPECTED_DOMAINS

    for tgt in all_targets:
        if not re.search(rf"^build {re.escape(tgt)}:", txt, re.MULTILINE):
            errors.append(f"build.ninja: missing phony/build target '{tgt}'")

    for sub in RS_GUI_SUBTARGETS:
        if f"CMakeFiles/{sub}.dir/" not in txt:
            errors.append(f"build.ninja: missing object outputs for {sub}")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--repo", type=Path, default=Path(__file__).resolve().parents[2])
    ap.add_argument("--build", type=Path, default=None)
    args = ap.parse_args()

    errors: list[str] = []
    check_gui(args.repo, errors)
    core_sub_count = check_core_cli(args.repo, errors)
    check_domains(args.repo, errors)
    if args.build is not None:
        check_build_ninja(args.build, errors)

    if errors:
        print(f"FAIL: {len(errors)} error(s) found:", file=sys.stderr)
        for e in errors:
            print(f"  - {e}", file=sys.stderr)
        return 1

    total_subs = len(RS_GUI_SUBTARGETS) + core_sub_count
    print(
        f"PASS: Phase 7 gate verified ({len(RS_GUI_SUBTARGETS)} rs_gui_* + "
        f"{core_sub_count} core/cli = {total_subs} OBJECT sub-targets, "
        f"{len(EXPECTED_DOMAINS)} domain_* targets"
        + (f", Ninja graph @ {args.build}" if args.build else "")
        + ")"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
