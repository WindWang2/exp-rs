#!/usr/bin/env python3
"""build_module.py — build ONE module (and optionally its declared deps).

The module partition lives in `cmake/modules.json` (the single machine-readable
truth read by CMake at configure time, `scripts/dev/modules.py` and this CLI).
A module owns a set of CMake targets; building a module builds those targets
through the configured preset:

    cmake --build --preset <preset> --target <targets...>

so only the module (and whatever CMake itself resolves for it) is compiled —
no full `all` build, no test targets unless the module owns them.

Usage:
    python scripts/dev/build_module.py <module>            # module targets only
    python scripts/dev/build_module.py <module> --with-deps  # + depends_on closure
    python scripts/dev/build_module.py --list [--json]
    python scripts/dev/build_module.py <module> --dry-run    # print the command
    python scripts/dev/build_module.py <module> --preset linux-dev

Exit codes (scripts/dev contract): 0 built, 1 build failure, 2 refused
(unknown module / missing registry / missing configured build tree), 75 busy.
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import dev_common as dc  # noqa: E402

DEFAULT_PRESET = "linux-dev"


def load_registry(repo: Path) -> dict:
    path = repo / "cmake" / "modules.json"
    if not path.is_file():
        raise dc.ToolError(f"module registry not found: {path}", dc.EXIT_REFUSED)
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise dc.ToolError(f"unreadable module registry {path}: {exc}", dc.EXIT_REFUSED)
    modules = data.get("modules")
    if not isinstance(modules, list) or not modules:
        raise dc.ToolError("module registry has no 'modules' list", dc.EXIT_REFUSED)
    return data


def module_map(data: dict) -> dict[str, dict]:
    return {m["name"]: m for m in data["modules"]}


def closure(data: dict, name: str) -> list[str]:
    """Deterministic dependency-first closure of module names (deps before users)."""
    mods = module_map(data)
    if name not in mods:
        known = ", ".join(sorted(mods))
        raise dc.ToolError(f"unknown module '{name}' (known: {known})", dc.EXIT_REFUSED)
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
                raise dc.ToolError(
                    f"module '{n}' depends on unknown module '{dep}'", dc.EXIT_REFUSED)
            visit(dep)
        state[n] = 2
        order.append(n)

    visit(name)
    return order


def targets_for(data: dict, name: str, with_deps: bool) -> list[str]:
    mods = module_map(data)
    if name not in mods:
        known = ", ".join(sorted(mods))
        raise dc.ToolError(f"unknown module '{name}' (known: {known})", dc.EXIT_REFUSED)
    names = closure(data, name) if with_deps else [name]
    targets: list[str] = []
    for n in names:
        for t in mods[n].get("targets", []):
            if t not in targets:
                targets.append(t)
    return targets


def build_dir_for(repo: Path, preset: str) -> Path:
    """Resolve the preset binaryDir from CMakePresets.json (fallback .build/<preset>)."""
    presets = repo / "CMakePresets.json"
    try:
        data = json.loads(presets.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return repo / ".build" / preset
    for p in data.get("configurePresets", []):
        if p.get("name") == preset:
            raw = p.get("binaryDir", "${sourceDir}/.build/${presetName}")
            return Path(raw.replace("${sourceDir}", str(repo)).replace("${presetName}", preset))
    return repo / ".build" / preset


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build one module by name (cmake/modules.json).")
    parser.add_argument("module", nargs="?", help="module name (see --list)")
    parser.add_argument("--with-deps", action="store_true",
                        help="also build the module's declared depends_on closure")
    parser.add_argument("--preset", default=DEFAULT_PRESET,
                        help=f"CMake build preset (default: {DEFAULT_PRESET})")
    parser.add_argument("--list", action="store_true", help="list modules and exit")
    parser.add_argument("--dry-run", action="store_true", help="print the command, build nothing")
    parser.add_argument("--json", action="store_true", help="machine-readable output")
    parser.add_argument("--configure", action="store_true",
                        help="run `cmake --preset <preset>` when the build tree is not configured")
    args = parser.parse_args(argv)

    try:
        repo = dc.find_repo_root()
        data = load_registry(repo)
        mods = module_map(data)

        if args.list or not args.module:
            rows = [{"name": m["name"], "layer": m.get("layer"),
                     "targets": m.get("targets", []),
                     "depends_on": m.get("depends_on", []),
                     "description": m.get("description", "")}
                    for m in data["modules"]]
            text = [f"{r['name']:<28} layer={r['layer']}  targets={','.join(r['targets'])}" for r in rows]
            dc.emit({"schema": data.get("schema"), "modules": rows}, args.json, text)
            return dc.EXIT_OK if args.list else dc.EXIT_REFUSED

        targets = targets_for(data, args.module, args.with_deps)
        bdir = build_dir_for(repo, args.preset)
        if not (bdir / "build.ninja").is_file() and not (bdir / "CTestTestfile.cmake").is_file():
            if not args.configure and not args.dry_run:
                raise dc.ToolError(
                    f"build tree {bdir} is not configured for preset '{args.preset}' "
                    f"(run `cmake --preset {args.preset}` or pass --configure)", dc.EXIT_REFUSED)
        if args.configure and not args.dry_run:
            rc = dc.run_streamed(["cmake", "--preset", args.preset], cwd=repo)
            if rc.returncode != 0:
                return dc.EXIT_FAILURE

        cmd = ["cmake", "--build", "--preset", args.preset, "--target", *targets]
        if args.dry_run:
            payload = {"module": args.module, "preset": args.preset, "targets": targets,
                       "command": cmd, "dry_run": True}
            dc.emit(payload, args.json, [" ".join(cmd)])
            return dc.EXIT_OK

        proc = dc.run_streamed(cmd, cwd=repo)
        payload = {"module": args.module, "preset": args.preset, "targets": targets,
                   "command": cmd, "exit_code": proc.returncode}
        dc.emit(payload, args.json,
                [f"built module {args.module}: {', '.join(targets)} (exit {proc.returncode})"])
        return dc.EXIT_OK if proc.returncode == 0 else dc.EXIT_FAILURE
    except dc.ToolError as exc:
        print(f"build_module: {exc}", file=sys.stderr)
        return exc.exit_code


if __name__ == "__main__":
    sys.exit(main())
