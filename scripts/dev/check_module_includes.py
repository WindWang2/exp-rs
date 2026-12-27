#!/usr/bin/env python3
"""check_module_includes.py — Phase 0 modularization hygiene gate.

Verifies two structural invariants against cmake/modules.json:
  1. No upward cross-layer #include leaks (from_layer < to_layer) between
     registered modules under src/.
  2. No src/ translation unit compiled directly into multiple registered
     library targets (when --build <dir> with compile_commands.json is given).

Standalone, stdlib-only, read-only against the tree.

Usage:
    python3 scripts/dev/check_module_includes.py [--build BUILD_DIR] [--json] [--report-only]
"""

from __future__ import annotations

import argparse
import json
import os
import re
import sys
from collections import Counter, defaultdict
from pathlib import Path

EXTS_H = {".h", ".hpp", ".hh", ".hxx", ".inl"}
EXTS_C = {".cpp", ".cc", ".cxx", ".c", ".mm", ".m"}
EXTS_ALL = EXTS_H | EXTS_C
INCLUDE_RE = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]')
DIR_RE = re.compile(r"CMakeFiles/([^/]+)\.dir/")
INC_FLAG_RE = re.compile(r"(?:-I|-isystem\s+)([^\s]+)")


def tarjan_scc(nodes: set[str], adj: dict[str, set[str]]) -> list[list[str]]:
    index_counter = [0]
    stack: list[str] = []
    lowlink: dict[str, int] = {}
    index: dict[str, int] = {}
    on_stack: set[str] = set()
    sccs: list[list[str]] = []
    sys.setrecursionlimit(max(10000, len(nodes) * 5))

    def strongconnect(v: str) -> None:
        index[v] = index_counter[0]
        lowlink[v] = index_counter[0]
        index_counter[0] += 1
        stack.append(v)
        on_stack.add(v)
        for w in adj.get(v, ()):
            if w not in nodes:
                continue
            if w not in index:
                strongconnect(w)
                lowlink[v] = min(lowlink[v], lowlink[w])
            elif w in on_stack:
                lowlink[v] = min(lowlink[v], index[w])
        if lowlink[v] == index[v]:
            comp: list[str] = []
            while True:
                w = stack.pop()
                on_stack.remove(w)
                comp.append(w)
                if w == v:
                    break
            sccs.append(sorted(comp))

    for n in sorted(nodes):
        if n not in index:
            strongconnect(n)
    return sccs


def analyze(repo: Path, build_dir: Path | None) -> dict:
    src_dir = repo / "src"
    modules_json = json.loads((repo / "cmake" / "modules.json").read_text(encoding="utf-8"))

    mj_mods = {m["name"]: m for m in modules_json["modules"]}
    target_to_module: dict[str, str] = {}
    dir_to_mods: dict[str, list[str]] = defaultdict(list)
    for m in modules_json["modules"]:
        for t in m["targets"]:
            target_to_module[t] = m["name"]
        d = m.get("directory", "")
        if d.startswith("src/"):
            dir_to_mods[d[len("src/"):].rstrip("/")].append(m["name"])

    file_to_targets: dict[str, set[str]] = defaultdict(set)
    target_inc_dirs: dict[str, set[str]] = defaultdict(set)
    duplicate_reg_files: list[dict] = []

    if build_dir is not None and (build_dir / "compile_commands.json").is_file():
        cc_data = json.loads((build_dir / "compile_commands.json").read_text(encoding="utf-8"))
        src_resolved = src_dir.resolve()
        for entry in cc_data:
            out = entry.get("output", "") or entry.get("command", "")
            cmd = entry.get("command", "")
            m = DIR_RE.search(out)
            tname = m.group(1) if m else "<unknown>"
            fpath = entry.get("file", "")
            if not target_inc_dirs[tname]:
                for im in INC_FLAG_RE.finditer(cmd):
                    idir = im.group(1).strip('"')
                    if str(src_resolved) in idir or str(src_dir) in idir:
                        target_inc_dirs[tname].add(idir)
            try:
                rel = Path(fpath).resolve().relative_to(src_resolved).as_posix()
                file_to_targets[rel].add(tname)
            except Exception:
                pass

        for rel, tset in file_to_targets.items():
            reg_ts = sorted(t for t in tset if t in target_to_module)
            if len(reg_ts) > 1:
                duplicate_reg_files.append({
                    "file": rel,
                    "reg_target_count": len(reg_ts),
                    "reg_targets": reg_ts,
                    "reg_modules": sorted({target_to_module[t] for t in reg_ts}),
                })
        duplicate_reg_files.sort(key=lambda x: (-x["reg_target_count"], x["file"]))

    def pick_canonical(rel: str, candidates: set[str]) -> str:
        top = rel.split("/")[0]
        if top in candidates:
            return top
        return sorted(candidates, key=lambda name: (mj_mods[name]["layer"], name))[0]

    stem_to_mods: dict[str, set[str]] = defaultdict(set)
    dir_to_votes: dict[str, Counter] = defaultdict(Counter)
    for rel, tset in file_to_targets.items():
        reg_mods = {target_to_module[t] for t in tset if t in target_to_module}
        if reg_mods:
            canon = pick_canonical(rel, reg_mods)
            p = Path(rel)
            stem_key = (p.parent.as_posix() + "/" + p.stem) if p.parent.as_posix() != "." else p.stem
            stem_to_mods[stem_key].add(canon)
            parts = rel.split("/")
            for k in range(1, len(parts)):
                dir_to_votes["/".join(parts[:k])][canon] += 1

    def file_to_module(rel: str) -> str:
        tset = file_to_targets.get(rel)
        if tset:
            reg_mods = {target_to_module[t] for t in tset if t in target_to_module}
            if reg_mods:
                return pick_canonical(rel, reg_mods)
            return "<unregistered>"
        p = Path(rel)
        stem_key = (p.parent.as_posix() + "/" + p.stem) if p.parent.as_posix() != "." else p.stem
        if stem_key in stem_to_mods:
            return pick_canonical(rel, stem_to_mods[stem_key])
        parts = rel.split("/")
        for k in range(len(parts) - 1, 0, -1):
            pref = "/".join(parts[:k])
            if pref in dir_to_votes:
                return dir_to_votes[pref].most_common(1)[0][0]
            if pref in dir_to_mods and len(dir_to_mods[pref]) == 1:
                return dir_to_mods[pref][0]
        return "<unmapped>"

    all_files: list[Path] = []
    rel_src_set: set[str] = set()
    sub_rel_map: dict[str, list[str]] = defaultdict(list)
    for root, dirs, files in os.walk(src_dir):
        dirs[:] = [d for d in dirs if not d.startswith(".")]
        for fname in files:
            p = Path(root) / fname
            if p.suffix.lower() not in EXTS_ALL:
                continue
            rel = p.relative_to(src_dir).as_posix()
            all_files.append(p)
            rel_src_set.add(rel)
            parts = rel.split("/")
            if len(parts) > 1:
                sub_rel_map["/".join(parts[1:])].append(rel)

    mod_edges: Counter = Counter()
    mod_edge_examples: dict[tuple[str, str], list[str]] = defaultdict(list)
    src_resolved = src_dir.resolve()

    for p in all_files:
        rel = p.relative_to(src_dir).as_posix()
        src_top = rel.split("/")[0]
        src_mod = file_to_module(rel)
        if src_mod not in mj_mods:
            continue
        inc_search_dirs = [Path(d) for t in file_to_targets.get(rel, ()) for d in target_inc_dirs.get(t, ())]
        try:
            lines = p.read_text(encoding="utf-8", errors="replace").splitlines()
        except OSError:
            continue
        for lineno, line in enumerate(lines, 1):
            m = INCLUDE_RE.match(line)
            if not m:
                continue
            inc = m.group(2).replace("\\", "/")
            target_rel: str | None = None
            cand_local = p.parent / inc
            if cand_local.is_file():
                try:
                    target_rel = cand_local.resolve().relative_to(src_resolved).as_posix()
                except Exception:
                    target_rel = None
            if target_rel is None:
                for idir in inc_search_dirs:
                    cand = idir / inc
                    if cand.is_file():
                        try:
                            target_rel = cand.resolve().relative_to(src_resolved).as_posix()
                            break
                        except Exception:
                            pass
            if target_rel is None and inc in rel_src_set:
                target_rel = inc
            if target_rel is None and inc in sub_rel_map:
                cands = sub_rel_map[inc]
                if len(cands) == 1:
                    target_rel = cands[0]
                else:
                    same_top = [c for c in cands if c.startswith(src_top + "/")]
                    if len(same_top) == 1:
                        target_rel = same_top[0]
            if target_rel is None:
                continue
            dst_mod = file_to_module(target_rel)
            if dst_mod not in mj_mods or dst_mod == src_mod:
                continue
            mod_edges[(src_mod, dst_mod)] += 1
            if len(mod_edge_examples[(src_mod, dst_mod)]) < 10:
                mod_edge_examples[(src_mod, dst_mod)].append(f"src/{rel}:{lineno} -> {target_rel}")

    upward_leaks: list[dict] = []
    mod_adj: dict[str, set[str]] = defaultdict(set)
    for (u, v), cnt in mod_edges.items():
        mod_adj[u].add(v)
        lu = mj_mods[u]["layer"]
        lv = mj_mods[v]["layer"]
        if lu < lv:
            upward_leaks.append({
                "from": u,
                "from_layer": lu,
                "to": v,
                "to_layer": lv,
                "include_count": cnt,
                "examples": mod_edge_examples[(u, v)],
            })
    upward_leaks.sort(key=lambda x: (-x["include_count"], x["from"], x["to"]))

    sccs = [c for c in tarjan_scc(set(mj_mods.keys()), mod_adj) if len(c) > 1]
    sccs.sort(key=lambda c: (-len(c), c))

    return {
        "upward_layer_leak_count": len(upward_leaks),
        "upward_layer_leaks": upward_leaks,
        "header_scc_count": len(sccs),
        "header_scc_sizes": [len(c) for c in sccs],
        "header_sccs": sccs,
        "duplicate_compiled_reg_files_count": len(duplicate_reg_files),
        "duplicate_compiled_reg_files": duplicate_reg_files,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description="Check exp-rs upward module #include leaks and duplicate source ownership.")
    parser.add_argument("--repo", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--build", type=Path, default=None, help="Build directory containing compile_commands.json")
    parser.add_argument("--json", action="store_true", help="Emit JSON report")
    parser.add_argument("--report-only", action="store_true", help="Always exit 0 (report metrics only)")
    args = parser.parse_args()

    res = analyze(args.repo.resolve(), args.build.resolve() if args.build else None)
    if args.json:
        print(json.dumps(res, indent=2))
    else:
        print(f"Upward cross-layer #include leaks: {res['upward_layer_leak_count']}")
        for leak in res["upward_layer_leaks"]:
            print(f"  - {leak['from']} (L{leak['from_layer']}) -> {leak['to']} (L{leak['to_layer']}): {leak['include_count']} sites")
            for ex in leak["examples"]:
                print(f"      {ex}")
        print(f"Header SCC cycles (>1 module): {res['header_scc_count']} (sizes={res['header_scc_sizes']})")
        if args.build:
            print(f"Duplicate-compiled registered src/ files: {res['duplicate_compiled_reg_files_count']}")
            for d in res["duplicate_compiled_reg_files"]:
                print(f"  - {d['file']}: {d['reg_target_count']} targets {d['reg_targets']}")

    if args.report_only:
        return 0
    return 1 if (res["upward_layer_leak_count"] > 0 or res["duplicate_compiled_reg_files_count"] > 0) else 0


if __name__ == "__main__":
    raise SystemExit(main())
