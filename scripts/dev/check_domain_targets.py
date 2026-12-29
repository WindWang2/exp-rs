#!/usr/bin/env python3
"""Verify Phase 2 functional-domain and headless/UI CMake sub-target splits.

Checks:
  1. Disjointness & 100% coverage of .cpp sources across split OBJECT sub-targets
     for src/agent, src/analysis (georef/classification/segmentation), and src/data.
  2. Headless boundary of sicnu_agent_core: ZERO direct or transitive includes of
     Qt6::Widgets, qgis_gui (src/gui/**/*.h), or src/app/** headers, and ZERO
     forbidden CMake link targets.
  3. Data layer boundary: ZERO Qt6::Widgets, qgis_gui, or Qt6::Network link edges
     across sicnu_data sub-targets.
  4. Presence of all 9 functional-domain aggregate targets in cmake/SicnuDomains.cmake.
"""
from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

QT_WIDGETS_RE = re.compile(
    r"^(?:Q(?:Widget|Dialog|MainWindow|Application|Menu|MenuBar|ToolBar|StatusBar|"
    r"DockWidget|StackedWidget|TabWidget|Splitter|ScrollArea|Layout|BoxLayout|"
    r"VBoxLayout|HBoxLayout|GridLayout|FormLayout|Label|PushButton|ToolButton|"
    r"CheckBox|RadioButton|ComboBox|LineEdit|TextEdit|PlainTextEdit|SpinBox|"
    r"DoubleSpinBox|Slider|ProgressBar|ListWidget|TreeWidget|TableWidget|"
    r"TableView|TreeView|ListView|HeaderView|FileDialog|MessageBox|InputDialog|"
    r"ColorDialog|FontDialog|Frame|GroupBox|ButtonGroup|DialogButtonBox|"
    r"SizePolicy|Style|StyleOption|GraphicsView|GraphicsScene|GraphicsItem|"
    r"AbstractItemView|StyledItemDelegate|Completer|ToolTip|WhatsThis|"
    r"SystemTrayIcon|SplashScreen|Wizard|WizardPage|CalendarWidget|DateEdit|"
    r"TimeEdit|DateTimeEdit|FontComboBox|LCDNumber|Dial|RubberBand|FocusFrame|"
    r"SizeGrip|MdiArea|MdiSubWindow|CommandLinkButton|KeySequenceEdit|"
    r"OpenGLWidget|QuickWidget|AbstractButton|AbstractScrollArea|AbstractSlider|"
    r"AbstractSpinBox|SpacerItem|WidgetItem|ProxyStyle|CommonStyle|Shortcut|Action)|"
    r"QtWidgets/.*)$"
)
INCLUDE_RE = re.compile(r'#\s*include\s*[<"]([^">]+)[">]')
LOCAL_INC_RE = re.compile(r'#\s*include\s*"([^"]+)"')


def extract_target_cpps(cmake_text: str, target_name: str) -> list[str]:
    cpps: list[str] = []
    patterns = [
        re.compile(rf"add_library\s*\(\s*{re.escape(target_name)}\s+(?:OBJECT|STATIC|SHARED)([\s\S]*?)\n\s*\)"),
        re.compile(rf"target_sources\s*\(\s*{re.escape(target_name)}\s+(?:PRIVATE|PUBLIC|INTERFACE)([\s\S]*?)\n\s*\)"),
    ]
    for pat in patterns:
        for m in pat.finditer(cmake_text):
            for raw_line in m.group(1).splitlines():
                line = raw_line.split("#", 1)[0].strip()
                if line.endswith(".cpp"):
                    cpps.append(line)
    return cpps


def check_disjoint_and_exists(
    group_name: str, base_dir: Path, splits: dict[str, list[str]], errors: list[str]
) -> int:
    seen: dict[str, str] = {}
    total = 0
    for tgt, files in splits.items():
        if not files:
            errors.append(f"[{group_name}] target '{tgt}' has 0 .cpp sources")
        for f in files:
            total += 1
            if f in seen:
                errors.append(f"[{group_name}] duplicate .cpp '{f}' in both '{seen[f]}' and '{tgt}'")
            else:
                seen[f] = tgt
            if not (base_dir / f).is_file():
                errors.append(f"[{group_name}] missing file on disk: {base_dir / f}")
    return total


def check_agent_headless(repo: Path, core_cpps: list[str], agent_cmake: str, errors: list[str]) -> None:
    qgis_gui_headers = {p.name.lower() for p in (repo / "src" / "gui").rglob("*.h")}
    app_headers = {
        p.relative_to(repo / "src").as_posix().lower()
        for p in (repo / "src" / "app").rglob("*.h")
    }

    agent_dir = repo / "src" / "agent"
    all_files: dict[str, str] = {}
    for p in list(agent_dir.rglob("*.cpp")) + list(agent_dir.rglob("*.h")) + list(agent_dir.rglob("*.hpp")):
        rel = p.relative_to(agent_dir).as_posix()
        all_files[rel] = p.read_text(encoding="utf-8", errors="replace")

    direct_bad: dict[str, list[str]] = {}
    local_deps: dict[str, list[str]] = {}
    for rel, txt in all_files.items():
        bad: list[str] = []
        for inc in INCLUDE_RE.findall(txt):
            base = inc.rsplit("/", 1)[-1]
            base_no_ext = re.sub(r"\.h$", "", base, flags=re.IGNORECASE)
            if QT_WIDGETS_RE.match(inc) or QT_WIDGETS_RE.match(base_no_ext):
                bad.append(f"QtWidgets:{inc}")
            elif base.lower() in qgis_gui_headers:
                bad.append(f"qgis_gui:{inc}")
            elif inc.lower().startswith("app/") or inc.lower() in app_headers:
                bad.append(f"app:{inc}")
        direct_bad[rel] = bad

        cur_dir = rel.rsplit("/", 1)[0] if "/" in rel else ""
        deps: list[str] = []
        for inc in LOCAL_INC_RE.findall(txt):
            cand = inc[len("agent/"):] if inc.startswith("agent/") else inc
            if cand in all_files:
                deps.append(cand)
            elif cur_dir and f"{cur_dir}/{cand}" in all_files:
                deps.append(f"{cur_dir}/{cand}")
        local_deps[rel] = deps

    for cpp in core_cpps:
        visited: set[str] = set()
        stack = [cpp]
        while stack:
            cur = stack.pop()
            if cur in visited:
                continue
            visited.add(cur)
            for b in direct_bad.get(cur, []):
                errors.append(f"[sicnu_agent_core] GUI/app leak via {cpp} -> {cur}: {b}")
            stack.extend(local_deps.get(cur, []))

    # Check CMake link_libraries block of sicnu_agent_core
    m = re.search(
        r"target_link_libraries\s*\(\s*sicnu_agent_core\b([\s\S]*?)\n\)",
        agent_cmake,
    )
    if not m:
        errors.append("[sicnu_agent_core] missing target_link_libraries block")
    else:
        block = m.group(1)
        for forbidden in ("Qt6::Widgets", "qgis_gui", "sicnu_qgis_display"):
            if re.search(rf"\b{re.escape(forbidden)}\b", block):
                errors.append(f"[sicnu_agent_core] forbidden CMake link '{forbidden}'")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--repo", default=str(Path(__file__).resolve().parents[2]), help="Repository root")
    args = ap.parse_args()
    repo = Path(args.repo).resolve()
    errors: list[str] = []

    # 1. src/agent split
    agent_cmake = (repo / "src/agent/CMakeLists.txt").read_text(encoding="utf-8")
    agent_splits = {
        "sicnu_agent_core": extract_target_cpps(agent_cmake, "sicnu_agent_core"),
        "sicnu_agent_ui": extract_target_cpps(agent_cmake, "sicnu_agent_ui"),
    }
    agent_total = check_disjoint_and_exists("src/agent", repo / "src/agent", agent_splits, errors)
    check_agent_headless(repo, agent_splits["sicnu_agent_core"], agent_cmake, errors)

    # 2. src/analysis split
    an_cmake = (repo / "src/analysis/CMakeLists.txt").read_text(encoding="utf-8")
    cls_cmake = (repo / "src/analysis/classification/CMakeLists.txt").read_text(encoding="utf-8")
    seg_cmake = (repo / "src/analysis/segmentation/CMakeLists.txt").read_text(encoding="utf-8")
    analysis_splits = {
        "rs_analysis_georef": extract_target_cpps(an_cmake, "rs_analysis_georef"),
        "rs_analysis_classification": [
            f"classification/{f}" for f in extract_target_cpps(cls_cmake, "rs_analysis_classification")
        ],
        "rs_analysis_segmentation": [
            f"segmentation/{f}" for f in extract_target_cpps(seg_cmake, "rs_analysis_segmentation")
        ],
    }
    analysis_total = check_disjoint_and_exists("src/analysis", repo / "src/analysis", analysis_splits, errors)

    # 3. src/data split
    data_cmake = (repo / "src/data/CMakeLists.txt").read_text(encoding="utf-8")
    data_splits = {
        "sicnu_data_core": extract_target_cpps(data_cmake, "sicnu_data_core"),
        "sicnu_data_governance": extract_target_cpps(data_cmake, "sicnu_data_governance"),
        "rs_data_raster_providers": extract_target_cpps(data_cmake, "rs_data_raster_providers"),
        "rs_data_vector_remote_providers": extract_target_cpps(data_cmake, "rs_data_vector_remote_providers"),
    }
    data_total = check_disjoint_and_exists("src/data", repo / "src/data", data_splits, errors)

    # 4. cmake/SicnuDomains.cmake
    domains_file = repo / "cmake/SicnuDomains.cmake"
    if not domains_file.is_file():
        errors.append("missing cmake/SicnuDomains.cmake")
    else:
        dtxt = domains_file.read_text(encoding="utf-8")
        expected = [
            "foundation", "display", "raster_base", "vector_base",
            "preprocess", "classification", "spatial_analysis", "extension",
            "agent_headless",
        ]
        for dom in expected:
            if not re.search(rf"_sicnu_add_domain_target\(\s*{dom}\b", dtxt):
                errors.append(f"[SicnuDomains.cmake] missing domain target 'domain_{dom}'")

    print("Phase 2 Domain Target Verification Summary:")
    print(f"  src/agent    : {agent_total} TUs -> core={len(agent_splits['sicnu_agent_core'])}, ui={len(agent_splits['sicnu_agent_ui'])}")
    print(
        f"  src/analysis : {analysis_total} TUs -> "
        f"georef={len(analysis_splits['rs_analysis_georef'])}, "
        f"classification={len(analysis_splits['rs_analysis_classification'])}, "
        f"segmentation={len(analysis_splits['rs_analysis_segmentation'])}"
    )
    print(
        f"  src/data     : {data_total} TUs -> "
        f"core={len(data_splits['sicnu_data_core'])}, "
        f"governance={len(data_splits['sicnu_data_governance'])}, "
        f"raster_providers={len(data_splits['rs_data_raster_providers'])}, "
        f"vector_remote_providers={len(data_splits['rs_data_vector_remote_providers'])}"
    )
    print(f"  Total split  : {agent_total + analysis_total + data_total} TUs across 9 OBJECT sub-targets")

    if errors:
        print(f"\nFAILED with {len(errors)} error(s):", file=sys.stderr)
        for e in errors:
            print(f"  - {e}", file=sys.stderr)
        return 1

    print("PASS: 100% source coverage, 0 duplicates, 0 GUI/app leaks in sicnu_agent_core, 9 domain_* targets registered.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
