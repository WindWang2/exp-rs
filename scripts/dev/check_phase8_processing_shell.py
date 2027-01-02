#!/usr/bin/env python3
"""Phase 8 processing-framework & main-shell split gate.

Dependency-free Python 3 verifier for the Phase 8 componentization track:
  1. 2 heavyweight library splits (21 OBJECT sub-targets; 505 TUs counted in
     add_library blocks — the app parent carries one additional unconditional
     TU via target_sources (durable_file_write.cpp), checked in (2)):
       - src/processing/CMakeLists.txt (sicnu_processing: 260 TU -> 10 OBJECT)
       - src/app/CMakeLists.txt        (sicnu_geo_rs_shell: 245 TU -> 11 OBJECT)
  2. 100% source coverage (0 missing, 0 duplicated .cpp), 0 direct .cpp left on
     split parent libraries, POSITION_INDEPENDENT_CODE ON, configure-time
     isolation guards (processing stays GUI-free; shell sub-targets stay GUI),
     no residual `target_sources(<parent> ...)` on split parents, and
     TU-environment parity with the pre-split parents (compile_commands.json
     was diffed against origin/master): the conditional target_sources, the
     parent's CONDITIONAL links/defines looping over every shell sub-target
     (teaching / classify / obia / SICNU_EMBED_PYTHON), and the SHARED
     parent's `sicnu_processing_EXPORTS` define in the processing helper.
  3. cmake/SicnuDomains.cmake registration of the two new aggregate domain
     targets (domain_processing / domain_app_shell) alongside the 11 existing
     functional-domain targets.
  4. tests/components wiring of the Phase 8 assembly smoke test.
  5. Optional --build <dir> Ninja build-graph completeness check.

Style follows scripts/dev/check_phase6_heavy_domains.py (Phase 6 gate).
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
        "cmake": "src/processing/CMakeLists.txt",
        "parent": "sicnu_processing",
        # 260->258, framework 31->29: 0ea2d21528 (#3002) moved
        # contracts/scientific_contracts.cpp out of rs_processing_framework
        # (expectations frozen by #3015 before that landed), and the
        # standing-gates-green track moved src/platform/digest.cpp out of the
        # same sub-target (it now rides the shared sicnu_digest target).
        "expected_tu_count": 258,
        "subtargets": {
            "rs_processing_framework": 29,
            "rs_processing_algorithms": 75,
            "rs_processing_algorithms_sar": 23,
            "rs_processing_algorithms_temporal": 18,
            "rs_processing_algorithms_registration": 7,
            "rs_processing_gdal": 7,
            "rs_processing_providers_gdal": 28,
            "rs_processing_providers_otb": 32,
            "rs_processing_providers_qgis": 37,
            "rs_processing_providers_cli": 2,
        },
        # Processing must stay GUI-free: the split must not smuggle GUI links
        # into any sub-target (configure-time guard mirrors the parent facts).
        "required_guards": [
            "Qt6::Widgets",
            "qgis_gui",
            "Sicnu::app",
        ],
        "configure_helper": "_sicnu_processing_configure_subtarget",
        # TU-environment parity with the pre-split SHARED parent (verified by
        # diffing compile_commands.json against origin/master): CMake defines
        # <name>_EXPORTS for a SHARED library's own sources only; an OBJECT
        # sub-target must carry it explicitly or framework/
        # sicnu_processing_export.h compiles the API as dllimport (MSVC only).
        "required_helper_facts": [
            "sicnu_processing_EXPORTS",
        ],
    },
    {
        "cmake": "src/app/CMakeLists.txt",
        "parent": "sicnu_geo_rs_shell",
        # 245->246, core 19->20: c5e19aad9d (2026-12-29, MCP HTTP transport)
        # added src/agent/mcp_http_auth.cpp (+2 headers) to rs_app_shell_core.
        # 246->247, maptools 32->33: teaching-magic-wand-and-background-export-
        # 202612 added src/app/map_tools/rs_magic_wand_tool.cpp (UI3-03-F04).
        # 247->248, shell_core 20->21: autosave-background-write-202701 added
        # src/app/session/autosave_writer.cpp (ADR 0226 background publish).
        "expected_tu_count": 248,
        "subtargets": {
            "rs_app_shell_core": 21,
            "rs_app_shell_workbench": 34,
            "rs_app_shell_dialogs": 41,
            "rs_app_shell_maptools": 33,
            "rs_app_shell_widgets": 24,
            "rs_app_shell_shell": 20,
            "rs_app_shell_editing": 44,
            "rs_app_shell_workflow": 7,
            "rs_app_shell_pipeline": 7,
            "rs_app_shell_studio": 12,
            "rs_app_shell_teaching": 5,
        },
        # Every shell sub-target must keep the GUI stack it was compiled with.
        "required_guards": [
            "Qt6::Widgets",
            "qgis_gui",
        ],
        "configure_helper": "_sicnu_app_shell_configure_subtarget",
        # Conditional source migration points: each needle must appear in the
        # comment-stripped CMakeLists.
        "required_conditionals": [
            # unconditional anchor TU on core (durable-write authority)
            "target_sources(rs_app_shell_core PRIVATE durable_file_write.cpp",
            # SICNU_EMBED_PYTHON: sources moved with the split
            "target_sources(rs_app_shell_core PRIVATE ${CMAKE_SOURCE_DIR}/src/python/sicnu_python_console.cpp",
            "target_sources(rs_app_shell_widgets PRIVATE widgets/python_script_editor.cpp",
            # classify adapters inside the guarded block
            "target_sources(rs_app_shell_workbench PRIVATE workbench/session_adapters.cpp",
        ],
        # TU-environment parity (verified by diffing compile_commands.json
        # against origin/master): the parent's CONDITIONAL links/defines
        # (teaching, classify, obia, SICNU_EMBED_PYTHON) reached every shell TU
        # before the split. The helper only carries the unconditional list, so
        # each conditional block must loop over the single sub-target list —
        # a conditional include dir lost on the way (src/app/obia via
        # qgis_app_obia) failed the first closing build. Every call below must
        # sit inside a `foreach(_sub IN LISTS <list var>)` body.
        "subtarget_list_var": "SICNU_RS_APP_SHELL_SUBTARGETS",
        "subtarget_foreach_header": "foreach(_sub IN LISTS SICNU_RS_APP_SHELL_SUBTARGETS)",
        "required_subtarget_calls": [
            "target_link_libraries(${_sub} PRIVATE Sicnu::teaching)",
            "target_compile_definitions(${_sub} PRIVATE SICNU_EMBED_PYTHON=1)",
            "target_link_libraries(${_sub} PRIVATE qgis_app_classify)",
            "target_compile_definitions(${_sub} PRIVATE SICNU_HAS_CLASSIFY=1)",
            "target_link_libraries(${_sub} PRIVATE qgis_app_obia)",
            "target_compile_definitions(${_sub} PRIVATE SICNU_HAS_OBIA=1)",
        ],
    },
]

EXPECTED_DOMAIN_TARGETS = [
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
    "domain_processing",
    "domain_app_shell",
]


def strip_comments(text: str) -> str:
    return "\n".join(line.split("#", 1)[0] for line in text.splitlines())


def extract_block(text: str, pattern: str) -> str | None:
    m = re.search(pattern, text, flags=re.DOTALL)
    return m.group(1) if m else None


def extract_cpps_from_text(text: str) -> List[str]:
    # ${CMAKE_SOURCE_DIR}/... external TUs are captured too ($ and {} allowed).
    return [tok for tok in re.findall(r"[A-Za-z0-9_./$}{-]+\.cpp", text)]


def resolve_var_cpps(clean_text: str, var_name: str) -> List[str]:
    cpps: List[str] = []
    for m in re.finditer(
        rf"(?:set|list\s*\(\s*APPEND)\s*\(?\s*{re.escape(var_name)}\b(.*?)\)",
        clean_text,
        flags=re.DOTALL,
    ):
        cpps.extend(extract_cpps_from_text(m.group(1)))
    return cpps


def cpp_file_exists(repo: pathlib.Path, lib_dir: pathlib.Path, cpp: str) -> bool:
    path = cpp
    if path.startswith("${CMAKE_SOURCE_DIR}/"):
        return (repo / path.removeprefix("${CMAKE_SOURCE_DIR}/")).is_file()
    return (lib_dir / path).is_file()


def check_split_library(spec: Dict[str, object], errors: List[str]) -> Tuple[int, int]:
    cmake_rel = str(spec["cmake"])
    parent = str(spec["parent"])
    expected_total = int(spec["expected_tu_count"])
    subtargets: Dict[str, int] = spec["subtargets"]  # type: ignore[assignment]
    required_guards: List[str] = spec["required_guards"]  # type: ignore[assignment]
    helper = str(spec["configure_helper"])

    cmake_path = REPO_ROOT / cmake_rel
    if not cmake_path.is_file():
        errors.append(f"Missing CMake file: {cmake_rel}")
        return 0, 0

    raw = cmake_path.read_text(encoding="utf-8")
    clean = strip_comments(raw)
    lib_dir = cmake_path.parent

    if "POSITION_INDEPENDENT_CODE ON" not in clean:
        errors.append(f"{cmake_rel}: missing POSITION_INDEPENDENT_CODE ON")

    # Orphan-rule guard (RV-B1): AUTOMOC scans $<TARGET_OBJECTS:> sources, so
    # an aggregate parent with AUTOMOC ON re-mocs every sub-target Q_OBJECT
    # header (duplicate qt_metacast symbols at link time). The zero-source
    # parents must carry AUTOMOC OFF; the sub-target helpers carry AUTOMOC ON.
    parent_text = extract_block(
        clean,
        rf"(?:qt_)?add_library\s*\(\s*{re.escape(parent)}\s+(?:STATIC|SHARED)\b(.*?)\)",
    )
    tail_after_parent = clean
    if parent_text is not None:
        tail_after_parent = clean[clean.find(parent_text):]
    if "AUTOMOC OFF" not in tail_after_parent:
        errors.append(
            f"{cmake_rel}: parent {parent} must set AUTOMOC OFF "
            "(AUTOMOC ON on an aggregate parent duplicates sub-target mocs)"
        )

    if helper not in clean:
        errors.append(f"{cmake_rel}: missing sub-target configure helper {helper}")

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

        if f"{helper}({sub})" not in clean.replace(" ", ""):
            errors.append(f"{cmake_rel}: {sub} not wired through {helper}")

        for cpp in cpps:
            if not cpp_file_exists(REPO_ROOT, lib_dir, cpp):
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

    # Split parents must not regain conditional .cpp via target_sources.
    if re.search(rf"target_sources\s*\(\s*{re.escape(parent)}\b", clean):
        errors.append(
            f"{cmake_rel}: parent {parent} must not carry target_sources after the split"
        )

    # Conditional source migration points: the gate only parsed add_library
    # blocks before, which missed exactly the block class these bugs lived in.
    flat = " ".join(clean.split())
    for needle in spec.get("required_conditionals", []):  # type: ignore[union-attr]
        if " ".join(needle.split()) not in flat:
            errors.append(f"{cmake_rel}: missing conditional wiring: {needle[:70]}...")

    # TU-environment parity with the pre-split parent (compile_commands.json
    # diff against origin/master found every item below).
    # (a) helper-level facts, e.g. the SHARED parent's <name>_EXPORTS define.
    helper_name = str(spec["configure_helper"])
    hm = re.search(rf"function\(\s*{re.escape(helper_name)}\s+(\w+)\s*\)(.*?)\nendfunction\(\)", clean, flags=re.DOTALL)
    for fact in spec.get("required_helper_facts", []):  # type: ignore[union-attr]
        if hm is None or fact not in hm.group(2):
            errors.append(f"{cmake_rel}: {helper_name} must carry `{fact}` (parent TU-environment parity)")
    # (b) the parent's CONDITIONAL links/defines must reach every sub-target
    # through one foreach over the single sub-target list.
    list_var = spec.get("subtarget_list_var")  # type: ignore[union-attr]
    if list_var:
        lm = re.search(rf"set\(\s*{re.escape(str(list_var))}\s+(.*?)\)", clean, flags=re.DOTALL)
        if lm is None:
            errors.append(f"{cmake_rel}: missing sub-target list set({list_var} ...)")
        else:
            listed = lm.group(1).split()
            if sorted(listed) != sorted(subtargets):
                errors.append(
                    f"{cmake_rel}: set({list_var}) must list exactly the OBJECT sub-targets, got {listed}"
                )
        header = " ".join(str(spec["subtarget_foreach_header"]).split())  # type: ignore[union-attr]
        segments = flat.split(header)[1:]  # text after each foreach header
        for call in spec.get("required_subtarget_calls", []):  # type: ignore[union-attr]
            if not any(call in seg for seg in segments):
                errors.append(
                    f"{cmake_rel}: `{call}` must sit inside a `{header}` body "
                    "(conditional usage requirements reach every sub-target)"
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
                errors.append(f"cmake/SicnuDomains.cmake: Phase 8 sub-target {sub} not wired")


def check_phase8_test_wiring(errors: List[str]) -> None:
    test_cpp = REPO_ROOT / "tests/components/test_phase8_assembly.cpp"
    if not test_cpp.is_file():
        errors.append("Missing tests/components/test_phase8_assembly.cpp")

    tc_cmake = strip_comments(
        (REPO_ROOT / "tests/components/CMakeLists.txt").read_text(encoding="utf-8")
    )
    for needle in (
        "test_phase8_assembly",
        "$<TARGET_OBJECTS:sicnu_domain_assembly>",
        "$<TARGET_OBJECTS:sicnu_app_component_bootstrap>",
    ):
        if needle not in tc_cmake:
            errors.append(f"tests/components/CMakeLists.txt: missing {needle}")

    # Both parents must consume every sub-target via the configure helpers so
    # the cropped-profile domain targets stay the single source of truth.
    modules_json = REPO_ROOT / "cmake/modules.json"
    if not modules_json.is_file():
        errors.append("Missing cmake/modules.json")
        return
    modules_text = modules_json.read_text(encoding="utf-8")
    for spec in SPLIT_SPECS:
        for sub in spec["subtargets"]:  # type: ignore[union-attr]
            if f'"{sub}"' not in modules_text:
                errors.append(f"cmake/modules.json: Phase 8 sub-target {sub} not registered")


def check_ninja_build(build_dir: pathlib.Path, errors: List[str]) -> None:
    ninja_file = build_dir / "build.ninja"
    if not ninja_file.is_file():
        errors.append(f"--build specified but {ninja_file} does not exist")
        return
    ninja_text = ninja_file.read_text(encoding="utf-8", errors="ignore")

    required_targets: List[str] = [
        "sicnu_app_component_bootstrap",
        "test_shell_component_bootstrap",
        "test_phase8_assembly",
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
    parser = argparse.ArgumentParser(
        description="Verify Phase 8 processing-framework & main-shell splits"
    )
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
    check_phase8_test_wiring(errors)

    if args.build is not None:
        check_ninja_build(args.build, errors)

    duplicates = sum(
        1 for e in errors for _ in [0] if "duplicate TU" in e
    )
    missing = sum(
        1 for e in errors for _ in [0] if "missing OBJECT sub-target" in e
    )

    if errors:
        print("Phase 8 gate FAILED:")
        for e in errors:
            print(f"  - {e}")
        print(
            f"Phase 8 gate summary: subtargets={total_subtargets} tus={total_tus} "
            f"duplicates={duplicates} missing={missing}"
        )
        return 1

    mode = f" + Ninja graph ({args.build})" if args.build else ""
    print(
        f"Phase 8 gate PASSED: {len(SPLIT_SPECS)} parents / "
        f"{total_subtargets} OBJECT sub-targets / tus={total_tus} duplicates=0 missing=0 + "
        f"{len(EXPECTED_DOMAIN_TARGETS)} domain_* targets + test_phase8_assembly{mode}"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
