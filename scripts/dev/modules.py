#!/usr/bin/env python3
"""modules.py — the project's module registry: validation, queries, graph.

The module partition is declared in `cmake/modules.json` (the single machine-
readable truth shared with CMake's configure-time check `cmake/SicnuModules.cmake`
and `scripts/dev/build_module.py`):

    schema   "sicnu.modules/1"
    layers   [{rank:int, name:str, description:str}]
    modules  [{name, layer:int, directory:str, targets:[...], depends_on:[...],
               description:str}]
    excluded_targets [{target, reason}]   # library targets that are not modules

Rules enforced by `check`:
  * schema shape; unique module names / target ownership; every depends_on
    names an existing module; no self-dependency; the dependency graph is
    acyclic and every edge points to the same or a lower layer;
  * coverage: every library target declared under `src/**/CMakeLists.txt` is
    either owned by exactly one module or listed in excluded_targets with a
    reason (and every registered target exists in the CMake wiring);
  * actual link edges: when the configured build tree wrote
    `sicnu-module-graph.json` (cmake/SicnuModules.cmake), every cross-module
    `target_link_libraries` edge must be a declared `depends_on` edge of the
    linking module. Without a configured tree the same check runs on the
    CMake wiring text (best effort; `--no-text-links` skips it).

Usage:
    python scripts/dev/modules.py check [--build-dir DIR] [--json]
    python scripts/dev/modules.py list [--json]
    python scripts/dev/modules.py show <module> [--json]
    python scripts/dev/modules.py closure <module> [--json]
    python scripts/dev/modules.py graph [--format mermaid|markdown]

Exit codes (scripts/dev contract): 0 ok, 1 violations, 2 refused (no registry
/ not a repo), 75 busy.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import dev_common as dc  # noqa: E402

REGISTRY_REL = Path("cmake") / "modules.json"
NAME_RE = re.compile(r"^[a-z][a-z0-9_]*$")


def registry_path(repo: Path) -> Path:
    return repo / REGISTRY_REL


def load_registry(repo: Path) -> dict:
    path = registry_path(repo)
    if not path.is_file():
        raise dc.ToolError(f"module registry not found: {path}", dc.EXIT_REFUSED)
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise dc.ToolError(f"unreadable module registry {path}: {exc}", dc.EXIT_REFUSED)
    return data


def build_dir_default(repo: Path, preset: str = "linux-dev") -> Path:
    presets = repo / "CMakePresets.json"
    try:
        data = json.loads(presets.read_text(encoding="utf-8"))
        for p in data.get("configurePresets", []):
            if p.get("name") == preset:
                raw = p.get("binaryDir", "${sourceDir}/.build/${presetName}")
                return Path(raw.replace("${sourceDir}", str(repo)).replace("${presetName}", preset))
    except (OSError, json.JSONDecodeError):
        pass
    return repo / ".build" / preset


def modules_by_name(data: dict) -> dict[str, dict]:
    return {m["name"]: m for m in data.get("modules", [])}


def closure(data: dict, name: str) -> list[str]:
    """Dependency-first topological closure of module names."""
    mods = modules_by_name(data)
    if name not in mods:
        raise dc.ToolError(f"unknown module '{name}'", dc.EXIT_REFUSED)
    order: list[str] = []
    state: dict[str, int] = {}

    def visit(n: str) -> None:
        if state.get(n) == 2:
            return
        if state.get(n) == 1:
            raise dc.ToolError(f"module dependency cycle at '{n}'", dc.EXIT_REFUSED)
        state[n] = 1
        for dep in mods[n].get("depends_on", []):
            if dep not in mods:
                raise dc.ToolError(f"module '{n}' depends on unknown module '{dep}'", dc.EXIT_REFUSED)
            visit(dep)
        state[n] = 2
        order.append(n)

    visit(name)
    return order


def validate_manifest(data: dict) -> list[str]:
    """Structural validation of cmake/modules.json (no repo access)."""
    problems: list[str] = []
    if data.get("schema") != "sicnu.modules/1":
        problems.append(f"schema must be 'sicnu.modules/1' (got {data.get('schema')!r})")
    layers = data.get("layers")
    if not isinstance(layers, list) or not layers:
        problems.append("'layers' must be a non-empty list")
        return problems
    ranks: dict[int, str] = {}
    for i, layer in enumerate(layers):
        if not isinstance(layer, dict):
            problems.append(f"layers[{i}] is not an object")
            continue
        rank, name = layer.get("rank"), layer.get("name")
        if not isinstance(rank, int) or isinstance(rank, bool):
            problems.append(f"layers[{i}].rank must be an integer")
            continue
        if not isinstance(name, str) or not NAME_RE.match(name):
            problems.append(f"layers[{i}].name invalid: {name!r}")
            continue
        if rank in ranks:
            problems.append(f"duplicate layer rank {rank}")
        ranks[rank] = name
    modules = data.get("modules")
    if not isinstance(modules, list) or not modules:
        problems.append("'modules' must be a non-empty list")
        return problems
    names: dict[str, dict] = {}
    target_owner: dict[str, str] = {}
    for i, mod in enumerate(modules):
        if not isinstance(mod, dict):
            problems.append(f"modules[{i}] is not an object")
            continue
        name = mod.get("name")
        if not isinstance(name, str) or not NAME_RE.match(name):
            problems.append(f"modules[{i}].name invalid: {name!r}")
            continue
        if name in names:
            problems.append(f"duplicate module name '{name}'")
        names[name] = mod
        layer = mod.get("layer")
        if not isinstance(layer, int) or isinstance(layer, bool) or layer not in ranks:
            problems.append(f"module '{name}': layer {layer!r} is not a declared layer rank")
        directory = mod.get("directory")
        if not isinstance(directory, str) or not directory.startswith("src/"):
            problems.append(f"module '{name}': directory must be a 'src/...' path (got {directory!r})")
        targets = mod.get("targets")
        if not isinstance(targets, list) or not targets or not all(isinstance(t, str) and t for t in targets):
            problems.append(f"module '{name}': targets must be a non-empty list of target names")
        else:
            for t in targets:
                if t in target_owner:
                    problems.append(f"target '{t}' owned by both '{target_owner[t]}' and '{name}'")
                target_owner[t] = name
        deps = mod.get("depends_on")
        if not isinstance(deps, list) or not all(isinstance(d, str) for d in deps):
            problems.append(f"module '{name}': depends_on must be a list of module names")
    for name, mod in names.items():
        deps = mod.get("depends_on", [])
        if not isinstance(deps, list):
            continue
        for dep in deps:
            if dep == name:
                problems.append(f"module '{name}' depends on itself")
            elif dep not in names:
                problems.append(f"module '{name}' depends on unknown module '{dep}'")
            else:
                ml, dl = mod.get("layer"), names[dep].get("layer")
                if isinstance(ml, int) and isinstance(dl, int) and dl > ml:
                    problems.append(
                        f"module '{name}' (layer {ml}) depends on '{dep}' (layer {dl}): "
                        "dependencies must point to the same or a lower layer")
    # cycle detection (independent of layer ranks)
    state: dict[str, int] = {}
    stack: list[str] = []

    def dfs(n: str) -> None:
        state[n] = 1
        stack.append(n)
        for dep in names.get(n, {}).get("depends_on", []):
            if dep not in names:
                continue
            if state.get(dep) == 1:
                cyc = stack[stack.index(dep):] + [dep]
                problems.append("dependency cycle: " + " -> ".join(cyc))
            elif state.get(dep) is None:
                dfs(dep)
        stack.pop()
        state[n] = 2

    for n in names:
        if state.get(n) is None:
            dfs(n)
    return problems


def src_library_targets(repo: Path) -> dict[str, Path]:
    """Library targets declared under src/**/CMakeLists.txt -> defining script."""
    import narrow_targets as nt
    wiring = nt.Wiring(repo)
    out: dict[str, Path] = {}
    src_root = (repo / "src").resolve()
    for t, entry in wiring.targets.items():
        script = Path(entry.get("script", ""))
        try:
            script_res = script.resolve()
        except OSError:
            continue
        if entry.get("kind") != "library":
            continue
        if src_root in script_res.parents:
            out[t] = script_res
    return out


def check(repo: Path, build_dir: Path | None, text_links: bool = True) -> dict:
    data = load_registry(repo)
    problems = validate_manifest(data)
    mods = modules_by_name(data)
    owner = {t: m["name"] for m in data.get("modules", []) for t in m.get("targets", [])}
    excluded = {e["target"]: e.get("reason", "") for e in data.get("excluded_targets", [])}
    for t in excluded:
        if t in owner:
            problems.append(f"target '{t}' is both owned by '{owner[t]}' and excluded")
    for m in data.get("modules", []):
        d = m.get("directory")
        if isinstance(d, str) and not (repo / d).is_dir():
            problems.append(f"module '{m.get('name')}': directory does not exist: {d}")

    # coverage against the CMake wiring text
    libs = src_library_targets(repo)
    missing = sorted(set(libs) - set(owner) - set(excluded))
    for t in missing:
        problems.append(f"library target '{t}' ({libs[t].relative_to(repo)}) is not in any module")
    # Excluded targets are exempt from the text-wiring existence check: e.g.
    # _sicnu_operators is created by pybind11_add_module, which the text
    # parser does not expand (the configure-time check sees the real target).
    extra = sorted(set(owner) - set(libs))
    for t in extra:
        problems.append(f"registered target '{t}' is not a library target under src/")

    # link edges
    link_edges: list[dict] = []
    graph_path = (build_dir / "sicnu-module-graph.json") if build_dir else None
    source = "none"
    if graph_path and graph_path.is_file():
        try:
            graph = json.loads(graph_path.read_text(encoding="utf-8"))
            source = str(graph_path)
            for edge in graph.get("edges", []):
                a, b = edge.get("from"), edge.get("to")
                if a in mods and b in mods and a != b:
                    link_edges.append(edge)
                    if b not in mods[a].get("depends_on", []):
                        problems.append(
                            f"undeclared link edge: {edge.get('target')} ({a}) -> "
                            f"{edge.get('dep')} ({b}) [{graph_path.name}]")
        except (OSError, json.JSONDecodeError) as exc:
            problems.append(f"unreadable module graph {graph_path}: {exc}")
    if text_links and source == "none":
        import narrow_targets as nt
        wiring = nt.Wiring(repo)
        source = "cmake text (narrow_targets.Wiring)"
        for t, m in owner.items():
            for dep, _kind in wiring.links.get(t, []):
                resolved = wiring.alias_of.get(dep, dep)
                for cand in (dep, resolved):
                    if cand in owner and owner[cand] != m:
                        b = owner[cand]
                        link_edges.append({"from": m, "to": b, "target": t, "dep": cand})
                        if b not in mods[m].get("depends_on", []):
                            problems.append(
                                f"undeclared link edge (text): {t} ({m}) -> {cand} ({b})")
                        break
    return {"problems": problems, "modules": len(mods), "layers": len(data.get("layers", [])),
            "library_targets": len(libs), "link_edges": len(link_edges), "edge_source": source}


def include_report(repo: Path, data: dict) -> dict:
    """Cross-module #include direction report (informational debt report).

    Maps each src/** file to its module (target source lists first, then an
    unambiguous module directory), resolves quoted includes to src/ files and
    reports includes whose target module is not a declared depends_on of the
    including module. This is a burn-down report, not a gate: the include
    graph still has legacy violations (REVIEW.md section 2).
    """
    import narrow_targets as nt
    wiring = nt.Wiring(repo)
    owner = {t: m["name"] for m in data.get("modules", []) for t in m.get("targets", [])}
    closure: dict[str, set[str]] = {}
    mods = modules_by_name(data)
    for name in mods:
        seen: set[str] = set()
        stack = [name]
        while stack:
            cur = stack.pop()
            for dep in mods[cur].get("depends_on", []):
                if dep not in seen:
                    seen.add(dep)
                    stack.append(dep)
        closure[name] = seen
    file_mod: dict[str, str] = {}
    for tgt, entry in wiring.targets.items():
        if tgt not in owner:
            continue
        for src in entry.get("sources", []):
            rel = src[0] if isinstance(src, (tuple, list)) else src
            file_mod.setdefault(str(rel), owner[tgt])
    dir_mods: dict[str, set[str]] = {}
    for m in data.get("modules", []):
        dir_mods.setdefault(m.get("directory", "").rstrip("/"), set()).add(m["name"])

    def module_of(rel: str) -> str | None:
        if rel in file_mod:
            return file_mod[rel]
        for dm in sorted(dir_mods, key=len, reverse=True):
            if dm and (rel == dm or rel.startswith(dm + "/")):
                names = dir_mods[dm]
                return next(iter(names)) if len(names) == 1 else None
        return None

    inc_re = re.compile(r'^\s*#include\s+"([^"]+)"', re.M)
    src_root = repo / "src"
    pairs: dict[tuple[str, str], int] = {}
    total = 0
    for f in sorted(src_root.rglob("*")):
        if f.suffix not in (".cpp", ".h", ".hpp", ".cc") or not f.is_file():
            continue
        rel = f.relative_to(repo).as_posix()
        mf = module_of(rel)
        if not mf:
            continue
        try:
            text = f.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        for match in inc_re.finditer(text):
            inc = match.group(1)
            cand = (f.parent / inc).resolve()
            if not cand.is_file():
                cand = (src_root / inc).resolve()
                if not cand.is_file():
                    continue
            if cand.parent == f.parent:
                continue  # same-directory include (e.g. a .cpp compiled into another module's target)
            try:
                trel = cand.relative_to(repo).as_posix()
            except ValueError:
                continue
            mt = module_of(trel)
            if not mt or mt == mf:
                continue
            total += 1
            if mt not in closure[mf]:
                pairs[(mf, mt)] = pairs.get((mf, mt), 0) + 1
    viol = [{"from": a, "to": b, "directives": n} for (a, b), n in
            sorted(pairs.items(), key=lambda kv: (-kv[1], kv[0]))]
    return {"cross_module_includes": total, "violating_directives": sum(pairs.values()),
            "violating_pairs": len(viol), "pairs": viol}


def graph_markdown(data: dict) -> str:
    lines: list[str] = []
    layers = sorted(data.get("layers", []), key=lambda x: x.get("rank", 0))
    mods = data.get("modules", [])
    lines.append("```mermaid")
    lines.append("graph LR")
    for layer in layers:
        rank = layer.get("rank")
        lines.append(f"  subgraph L{rank}[{rank} · {layer.get('name')}]")
        for m in mods:
            if m.get("layer") == rank:
                lines.append(f"    {m['name']}")
        lines.append("  end")
    for m in mods:
        for dep in m.get("depends_on", []):
            lines.append(f"  {m['name']} --> {dep}")
    lines.append("```")
    return "\n".join(lines)


def module_map_markdown(data: dict) -> str:
    """Full docs/architecture/module-map.md content generated from the registry."""
    mods = sorted(data.get("modules", []), key=lambda m: (m.get("layer", 0), m["name"]))
    excluded = data.get("excluded_targets", [])
    excl_names = ", ".join(f"`{e['target']}`" for e in excluded)
    lines: list[str] = [
        "# Module map — SICNU GEO RS",
        "",
        "The module partition is declared in [`cmake/modules.json`](../../cmake/modules.json) — the single",
        "machine-readable truth shared by CMake (`cmake/SicnuModules.cmake`, configure-time validation and",
        "the `module_<name>` aggregate targets), [`scripts/dev/modules.py`](../../scripts/dev/modules.py)",
        "(`check`/`list`/`show`/`closure`/`graph`) and [`scripts/dev/build_module.py`](../../scripts/dev/build_module.py).",
        "",
        "This file is generated from the registry — do not edit the tables by hand; regenerate with",
        "`python3 scripts/dev/modules.py graph --format markdown > docs/architecture/module-map.md`",
        "after changing `cmake/modules.json`.",
        "",
        "## Rules",
        "",
        "- A **module** owns a set of CMake library targets under `src/` (one directory or a small group of",
        "  related directories). `exprs_sdk` (INTERFACE) and the dlopen plugins (`layer_tree_plugin`,",
        "  `processing_plugin`) are listed in `excluded_targets` with a reason.",
        "- **Layers**: a module may only depend on modules in the **same or a lower layer**; the module",
        "  dependency graph must be **acyclic**. Both are enforced at configure time by",
        "  `cmake/SicnuModules.cmake` (configure fails on drift) and by `scripts/dev/modules.py check`.",
        "- **Link edges**: every `target_link_libraries` edge between two modules must be a declared",
        "  `depends_on` edge of the linking module; the configure step writes the actual edges to",
        "  `<build>/sicnu-module-graph.json` and validates them.",
        "- **Includes**: `scripts/dev/modules.py includes` reports cross-module `#include` edges whose",
        "  target module is not in the including module's declared `depends_on` closure (burn-down report,",
        "  not a configure gate). Header-only includes such as `platform/jsonio.h` are declared in",
        "  `depends_on` without adding a link edge.",
        "",
        "## Building a module",
        "",
        "```bash",
        "cmake --preset linux-dev                                # configure once",
        "python3 scripts/dev/build_module.py platform            # one module's targets only",
        "python3 scripts/dev/build_module.py processing --with-deps   # + declared depends_on closure",
        "python3 scripts/dev/build_module.py --list              # all modules",
        "cmake --build --preset linux-dev --target module_engine # aggregate CMake target per module",
        "python3 scripts/dev/modules.py check                    # validate registry vs build graph",
        "python3 scripts/dev/modules.py closure engine           # dependency-first closure",
        "```",
        "",
        "Each module also has an aggregate CMake target `module_<name>` (e.g. `module_processing`);",
        "`cmake --build --preset linux-dev --target module_<name>` builds exactly the targets the module owns",
        "(CMake resolves their dependencies).",
        "",
        "## Layers",
        "",
        "| Rank | Layer | Modules |",
        "| ---: | --- | --- |",
    ]
    for layer in sorted(data.get("layers", []), key=lambda x: x.get("rank", 0)):
        rank = layer.get("rank")
        names = ", ".join(m["name"] for m in mods if m.get("layer") == rank)
        lines.append(f"| {rank} | **{layer.get('name')}** | {names} |")
    lines += [
        "",
        "## Modules",
        "",
        "| Module | Layer | Directory | Targets | Depends on | Description |",
        "| --- | ---: | --- | --- | --- | --- |",
    ]
    for m in mods:
        tgts = ", ".join(f"`{t}`" for t in m.get("targets", [])) or "—"
        deps = ", ".join(f"`{d}`" for d in m.get("depends_on", [])) or "—"
        desc = str(m.get("description", "")).replace("|", "\\|")
        lines.append(
            f"| `{m['name']}` | {m.get('layer')} | `{m.get('directory')}` | {tgts} | {deps} | {desc} |"
        )
    if excluded:
        lines += ["", f"Excluded targets (not modules): {excl_names}."]
    lines += ["", "## Dependency graph", "", graph_markdown(data), ""]
    return "\n".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Module registry queries and validation.")
    parser.add_argument("command", choices=["check", "list", "show", "closure", "graph", "includes"])
    parser.add_argument("module", nargs="?")
    parser.add_argument("--build-dir", type=Path, default=None)
    parser.add_argument("--preset", default="linux-dev")
    parser.add_argument("--no-text-links", action="store_true")
    parser.add_argument("--format", choices=["mermaid", "markdown"], default="mermaid")
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args(argv)

    try:
        repo = dc.find_repo_root()
        data = load_registry(repo)
        mods = modules_by_name(data)
        if args.command == "check":
            bdir = args.build_dir or build_dir_default(repo, args.preset)
            result = check(repo, bdir, text_links=not args.no_text_links)
            ok = not result["problems"]
            text = [f"modules={result['modules']} layers={result['layers']} "
                    f"library_targets={result['library_targets']} "
                    f"link_edges={result['link_edges']} edge_source={result['edge_source']}",
                    "OK" if ok else f"{len(result['problems'])} problem(s):"]
            text += [f"  - {p}" for p in result["problems"]]
            dc.emit({"ok": ok, **result}, args.json, text)
            return dc.EXIT_OK if ok else dc.EXIT_FAILURE
        if args.command == "list":
            rows = [{"name": m["name"], "layer": m.get("layer"), "directory": m.get("directory"),
                     "targets": m.get("targets", []), "depends_on": m.get("depends_on", []),
                     "description": m.get("description", "")} for m in data["modules"]]
            dc.emit({"modules": rows}, args.json,
                    [f"{r['name']:<26} L{r['layer']}  {r['directory']:<26} "
                     f"{','.join(r['targets'])}  <- {','.join(r['depends_on'])}" for r in rows])
            return dc.EXIT_OK
        if args.command == "show":
            if not args.module or args.module not in mods:
                raise dc.ToolError(f"unknown module {args.module!r}", dc.EXIT_REFUSED)
            dc.emit(mods[args.module], args.json, [json.dumps(mods[args.module], indent=2)])
            return dc.EXIT_OK
        if args.command == "closure":
            if not args.module:
                raise dc.ToolError("closure needs a module name", dc.EXIT_REFUSED)
            order = closure(data, args.module)
            dc.emit({"module": args.module, "closure": order}, args.json,
                    [" -> ".join(order)])
            return dc.EXIT_OK
        if args.command == "graph":
            print(module_map_markdown(data) if args.format == "markdown" else graph_markdown(data))
            return dc.EXIT_OK
        if args.command == "includes":
            result = include_report(repo, data)
            text = [f"cross_module_includes={result['cross_module_includes']} "
                    f"violating_directives={result['violating_directives']} "
                    f"violating_pairs={result['violating_pairs']}"]
            text += [f"  {p['from']} -> {p['to']}: {p['directives']} directive(s)"
                     for p in result["pairs"][:20]]
            dc.emit(result, args.json, text)
            return dc.EXIT_OK
    except dc.ToolError as exc:
        print(f"modules: {exc}", file=sys.stderr)
        return exc.exit_code
    return dc.EXIT_OK


if __name__ == "__main__":
    sys.exit(main())
