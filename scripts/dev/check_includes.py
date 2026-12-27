#!/usr/bin/env python3
"""check_includes.py — cross-module header-privacy gate (ADR 0218, GOAL WP C).

`modules.py includes` checks include DIRECTION (a module may only include
modules in its declared `depends_on` closure). This tool checks VISIBILITY:
a module may only `#include` another module's headers when that module has
declared them public.

Both spellings are read. A quoted `#include "x.h"` resolves relative to the
including file and then against the include root `src/`; an angled
`#include <x.h>` resolves against `src/` only. Headers reached through a
per-target include directory (`src/core`, `external/`) are outside this gate.

Public surface
--------------
Each module in `cmake/modules.json` may declare `public_headers`: a list of
glob patterns. A pattern that starts with `src/` is matched against the
repo-relative header path; any other pattern is matched against the path
relative to the module's `directory`. `*` stays inside one path segment,
`**` crosses separators, `?` matches one character.

A module that declares nothing keeps the legacy default: the top-level
`*.h` files of its `directory`. The vendored upstream modules declare
everything public (`**`).

A header whose path says "private" (an `internal/`, `detail/` or `private/`
segment, or a `_impl.h` / `_internal.h` / `_p.h` suffix) is private regardless
of any glob UNLESS a module lists it explicitly — naming it public is then a
visible, reviewable line in the registry.

File ownership
--------------
A file belongs to the module whose target compiles it. For headers the owner
is derived from facts only, in this order (see build_file_module_map):
source-list membership (including the OBJECT sub-targets a registered target
composes through `$<TARGET_OBJECTS:…>`), stem pairing (`foo.h` follows
`foo.cpp`), exact-directory consensus, then an unambiguous declared
directory. Nothing is guessed: headers in a directory that several modules
compile into and no single module declares stay unmapped.

An unmapped header is still judged, so that "no owner" never means "free to
include":

  * included by a module that declares the header's directory or one of its
    ancestors — a shared-directory family such as src/app (ui, display,
    session, app_shell): an in-family include, not a cross-module one;
  * otherwise it must be covered by some module's declared surface (the
    top-level headers of a declared directory, or an explicit claim such as
    `operators: framework/runtime_paths.h`). When exactly one module claims
    it, that module is taken as the header's for the direction check.

Anything else is a site like any other private include, reported with the
owner `unowned` and listed under `unmapped_target_headers`.

Waivers
-------
`--deferred FILE` loads a JSON list of waived sites, each
`{"site": "<including file>", "header": "<included header>", "reason": "..."}`.
A site matches on both file and header and must carry a reason. Waived sites
are reported separately (`deferred`) and do not fail the gate; a waiver whose
site no longer exists is stale and does fail the gate. Without `--deferred`
the repository's standing file `cmake/include-deferred.json` is used when it
exists.

Direction
---------
On top of visibility the gate judges include DIRECTION from the registry's
`layers` (arch-debt-layer2): a module must not include a module in a HIGHER
layer, and a same-layer include pair is a violation when the reverse include
also exists (bidirectional). Downward and same-layer one-way includes stay
legal. Direction violations always count toward the exit code; `--direction`
prints the direction report in text mode and adds the `direction` section to
`--json` output.

Usage:
    python scripts/dev/check_includes.py [--json] [--direction] [--deferred FILE] [--registry FILE]

Exit codes (scripts/dev contract): 0 = no cross-module private include,
1 = sites found (or a stale / unreadable waiver file), 2 = refused (no registry).
Single run target: well under two minutes (text scan + one CMake text parse).
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import dev_common as dc  # noqa: E402
import narrow_targets as nt  # noqa: E402

REGISTRY_REL = Path("cmake") / "modules.json"
# The repository's standing waivers: loaded by default, so a bare invocation
# and the ctest lane judge the same thing.
DEFERRED_REL = Path("cmake") / "include-deferred.json"
UPSTREAM_ALL_PUBLIC = ("qgis_core", "qgis_gui", "qgis_native")
DEFAULT_PUBLIC = ["*.h"]
INC_RE = re.compile(r'^\s*#include\s*(?:"(?P<quoted>[^"]+)"|<(?P<angled>[^>]+)>)', re.M)
SRC_EXTS = (".cpp", ".h", ".hpp", ".cc", ".hh", ".cxx")
HEADER_EXTS = (".h", ".hpp", ".hh")
# Path shapes that declare "private" by naming convention.
PRIVATE_BY_NAME = re.compile(r"(^|/)(internal|detail|private)/|_impl\.h$|_internal\.h$|_p\.h$")

_GLOB_CACHE: dict[str, re.Pattern] = {}
# `$<TARGET_OBJECTS:name>` — how an aggregate library composes an OBJECT sub-target.
OBJECT_REF = re.compile(r"^\$<TARGET_OBJECTS:([A-Za-z0-9_.:-]+)>$")
VAR_REF = re.compile(r"^\$\{([A-Za-z_][A-Za-z0-9_]*)\}$")


def glob_regex(pattern: str) -> re.Pattern:
    """`*` stays inside one path segment, `**` crosses separators."""
    rx = _GLOB_CACHE.get(pattern)
    if rx is None:
        out: list[str] = []
        i = 0
        while i < len(pattern):
            ch = pattern[i]
            if pattern.startswith("**/", i):
                out.append("(?:.*/)?")  # `**/` also matches zero segments
                i += 3
            elif pattern.startswith("**", i):
                out.append(".*")
                i += 2
            elif ch == "*":
                out.append("[^/]*")
                i += 1
            elif ch == "?":
                out.append("[^/]")
                i += 1
            else:
                out.append(re.escape(ch))
                i += 1
        rx = re.compile("^" + "".join(out) + "$")
        _GLOB_CACHE[pattern] = rx
    return rx


def public_globs(module: dict) -> list[str]:
    """Effective public globs of one registry module."""
    if module.get("name") in UPSTREAM_ALL_PUBLIC:
        return ["**"]
    declared = module.get("public_headers")
    if isinstance(declared, list) and declared:
        return [str(g) for g in declared]
    return list(DEFAULT_PUBLIC)


def glob_matches(directory: str, pattern: str, header_rel: str) -> bool:
    if pattern.startswith("src/"):
        candidate = header_rel
    else:
        if not header_rel.startswith(directory + "/"):
            return False
        candidate = header_rel[len(directory) + 1:]
    return glob_regex(pattern).match(candidate) is not None


def _declared(module: dict) -> list[str]:
    declared = module.get("public_headers")
    return [str(g) for g in declared] if isinstance(declared, list) and declared else []


def validate_public_headers(registry: dict) -> None:
    """A declared surface is a non-empty list of relative glob strings: no
    absolute path, no `..` segment, no backslash. A malformed declaration is
    refused rather than read as a pattern that happens to match nothing."""
    for mod in registry.get("modules", []):
        declared = mod.get("public_headers")
        if declared is None:
            continue
        well_formed = isinstance(declared, list) and bool(declared) and all(
            isinstance(g, str) and g and g == g.strip() and "\\" not in g
            and not g.startswith("/") and ".." not in g.split("/") for g in declared)
        if not well_formed:
            raise dc.ToolError(f"module '{mod.get('name')}': public_headers must be a non-empty "
                               f"list of relative glob strings (got {declared!r})", dc.EXIT_REFUSED)


def surface_claimants(header_rel: str, modules: list[dict]) -> list[str]:
    """The modules among `modules` whose declared surface covers `header_rel`.
    An explicit declaration always counts; the default rule never makes a
    private-by-name header public."""
    names: list[str] = []
    for mod in modules:
        directory = (mod.get("directory") or "").rstrip("/")
        explicit = _declared(mod)
        for pattern in public_globs(mod):
            if not glob_matches(directory, pattern, header_rel):
                continue
            # An explicit list only vouches for what it names itself; the
            # implicit default still defers to the naming convention.
            named_explicitly = any(glob_matches(directory, g, header_rel) for g in explicit)
            if named_explicitly or not PRIVATE_BY_NAME.search(header_rel):
                names.append(mod["name"])
                break
    return names


def header_is_public(header_rel: str, owner: dict | None, modules: list[dict]) -> bool:
    """Public for its owning module. When the owner could not be derived
    (owner is None) the header is public only if some module's surface covers
    it (upstream trees, top-level headers of a declared directory)."""
    candidates = [owner] if owner is not None else modules
    return bool(surface_claimants(header_rel, candidates))


def composed_objects(wiring: nt.Wiring, target: str) -> set[str]:
    """The OBJECT sub-targets `target` composes through `$<TARGET_OBJECTS:name>`
    in its defining command. The wiring keeps expanded sources only, so the
    composition is read from the command text of the target's script; a
    `${VAR}` standing for the list is expanded from `set`/`list(APPEND)` in
    the same script (conditions are not evaluated — a sub-target that an
    `if()` did not define is simply absent from the wiring)."""
    entry = wiring.targets.get(target) or {}
    script = entry.get("script")
    if script is None:
        return set()
    text = nt.strip_comments(Path(script).read_text(encoding="utf-8", errors="replace"))
    lists: dict[str, list[str]] = {}
    commands = nt.scan_commands(text)
    for name, args in commands:
        toks = args.split()
        if name == "set" and len(toks) >= 2:
            lists[toks[0]] = toks[1:]
        elif name == "list" and len(toks) >= 3 and toks[0] == "APPEND":
            lists.setdefault(toks[1], []).extend(toks[2:])

    def expand(tokens: list[str], seen: set[str]) -> list[str]:
        out: list[str] = []
        for tok in tokens:
            m = VAR_REF.match(tok)
            if m and m.group(1) in lists and m.group(1) not in seen:
                out.extend(expand(lists[m.group(1)], seen | {m.group(1)}))
            else:
                out.append(tok)
        return out

    names: set[str] = set()
    for _, args in commands:
        toks = args.split()
        if not toks or toks[0] != target:
            continue
        for tok in expand(toks[1:], set()):
            m = OBJECT_REF.match(tok)
            if m:
                names.add(m.group(1))
    return names


def build_file_module_map(repo: Path, registry: dict, wiring: nt.Wiring) -> tuple[dict, int]:
    """file (repo-relative posix) -> module name, from facts only. A file
    belongs to the module whose target compiles it; headers follow their
    implementation or their compiled siblings. Priority order:

      1. exact membership in a registered target's source list, including the
         sources of the OBJECT sub-targets it composes ($<TARGET_OBJECTS:…>);
         a file two modules both compile stays unmapped;
      2. stem pairing — `foo.h` belongs to the (single) module whose target
         compiles `foo.cpp` in the same directory;
      3. exact-directory consensus — every source compiled directly in that
         directory belongs to one module;
      4. an unambiguous declared module directory (nearest ancestor).

    A directory whose compiled sources belong to several modules and that no
    single module declares (src/app, src/app/workbench, src/workflow,
    src/operators/framework, ...) leaves its unpaired headers UNMAPPED, and
    unmapped files are skipped — never guessed. Returns (map, unmapped_count)."""
    owner = {t: m["name"] for m in registry.get("modules", []) for t in m.get("targets", [])}
    dir_mods: dict[str, set[str]] = {}
    for m in registry.get("modules", []):
        dir_mods.setdefault((m.get("directory") or "").rstrip("/"), set()).add(m["name"])

    def sources_of(tgt: str, seen: set[str] | None = None) -> list[str]:
        seen = set() if seen is None else seen
        if tgt in seen or tgt not in wiring.targets:
            return []
        seen.add(tgt)
        rels = [str(src[0] if isinstance(src, (tuple, list)) else src)
                for src in wiring.targets[tgt].get("sources", [])]
        for sub in composed_objects(wiring, tgt):
            rels.extend(sources_of(sub, seen))
        return rels

    compiled_by: dict[str, set[str]] = {}
    for tgt in wiring.targets:
        m = owner.get(tgt)
        if not m:
            continue
        for rel in sources_of(tgt):
            if rel.startswith("$") or not rel.startswith("src/"):
                continue  # unexpanded generator expression or a path outside src/
            compiled_by.setdefault(rel, set()).add(m)
    file_mod: dict[str, str] = {rel: next(iter(ms)) for rel, ms in compiled_by.items() if len(ms) == 1}
    dir_compilers: dict[str, dict[str, int]] = {}             # directory -> module -> #sources
    stem_owners: dict[tuple[str, str], dict[str, int]] = {}   # (directory, stem) -> module -> #TUs
    for rel, m in file_mod.items():
        directory, _, base = rel.rpartition("/")
        stem = base.split(".", 1)[0]
        dir_compilers.setdefault(directory, {}).setdefault(m, 0)
        dir_compilers[directory][m] += 1
        stem_owners.setdefault((directory, stem), {}).setdefault(m, 0)
        stem_owners[(directory, stem)][m] += 1

    def single(counter: dict[str, int] | None) -> str | None:
        if counter and len(counter) == 1:
            return next(iter(counter))
        return None

    def module_of(rel: str) -> str | None:
        if rel in file_mod:
            return file_mod[rel]
        directory, _, base = rel.rpartition("/")
        if base.endswith(HEADER_EXTS):
            paired = single(stem_owners.get((directory, base.split(".", 1)[0])))
            if paired:
                return paired
        consensus = single(dir_compilers.get(directory))
        if consensus:
            return consensus
        parts = directory.split("/")
        for i in range(len(parts), 0, -1):
            names = dir_mods.get("/".join(parts[:i]))
            if names:
                return next(iter(names)) if len(names) == 1 else None
        return None

    unmapped = 0
    out: dict[str, str] = {}
    for f in (repo / "src").rglob("*"):
        if f.suffix not in SRC_EXTS or not f.is_file():
            continue
        rel = f.relative_to(repo).as_posix()
        m = module_of(rel)
        if m:
            out[rel] = m
        else:
            unmapped += 1
    return out, unmapped


def declared_family(directory: str, dir_mods: dict[str, set[str]]) -> set[str] | None:
    """The modules declaring `directory` itself or its nearest ancestor that
    any module declares; None when no ancestor is declared at all."""
    parts = directory.split("/")
    for i in range(len(parts), 0, -1):
        names = dir_mods.get("/".join(parts[:i]))
        if names:
            return names
    return None


def scan(repo: Path, registry: dict, file_mod: dict[str, str]) -> dict:
    """Evaluate every quoted and angled include in src/** that resolves to a
    file under src/. Returns the private-include sites plus the coverage
    counters."""
    by_name = {m["name"]: m for m in registry.get("modules", [])}
    modules = registry.get("modules", [])
    dir_mods: dict[str, set[str]] = {}
    for m in modules:
        dir_mods.setdefault((m.get("directory") or "").rstrip("/"), set()).add(m["name"])
    src_root = repo / "src"
    sites: list[dict] = []
    pair_counts: dict[tuple[str, str], int] = {}
    cross_records: list[dict] = []
    unmapped_targets: dict[str, int] = {}
    public_unknown = unmapped_includers = cross = family_internal = claimed = 0
    for f in sorted(src_root.rglob("*")):
        if f.suffix not in SRC_EXTS or not f.is_file():
            continue
        rel = f.relative_to(repo).as_posix()
        mf = file_mod.get(rel)
        text = f.read_text(encoding="utf-8", errors="replace")
        for match in INC_RE.finditer(text):
            if match.group("quoted") is not None:
                inc = match.group("quoted")
                cand = (f.parent / inc).resolve()
                if not cand.is_file():
                    cand = (src_root / inc).resolve()
            else:
                # An angle include never resolves relative to the includer;
                # the include root that reaches module headers is src/ itself.
                inc = match.group("angled")
                cand = (src_root / inc).resolve()
            if not cand.is_file():
                continue
            try:
                trel = cand.relative_to(repo).as_posix()
            except ValueError:
                continue  # outside the repository (system / build headers)
            if not trel.startswith("src/"):
                continue  # third-party / generated trees are not module surface
            mt = file_mod.get(trel)
            if mf is None:
                unmapped_includers += 1
                continue
            if mt is None:
                # No derivable owner. The includer's own module declaring the
                # header's directory (or an ancestor) makes it an in-family
                # include; past that, only a declared surface vouches for it.
                family = declared_family(trel.rpartition("/")[0], dir_mods)
                if family and mf in family:
                    family_internal += 1
                    continue
                claimants = surface_claimants(trel, modules)
                if claimants:
                    if len(claimants) == 1 and claimants[0] != mf:
                        # Claimed by exactly one module: that module is the
                        # header's for direction purposes, so a pair formed
                        # through claimed-but-unowned headers is seen too.
                        claimed += 1
                        pair_counts[(mf, claimants[0])] = pair_counts.get((mf, claimants[0]), 0) + 1
                        cross_records.append({"file": rel, "header": trel,
                                              "from_module": mf, "to_module": claimants[0]})
                    else:
                        public_unknown += 1  # own module, or ambiguous
                    continue
                unmapped_targets[trel] = unmapped_targets.get(trel, 0) + 1
                sites.append({"file": rel, "line": text.count("\n", 0, match.start()) + 1,
                              "header": trel, "from_module": mf, "to_module": "unowned"})
                continue
            if mt == mf:
                continue  # intra-module
            cross += 1
            pair_counts[(mf, mt)] = pair_counts.get((mf, mt), 0) + 1
            cross_records.append({"file": rel, "header": trel,
                                  "from_module": mf, "to_module": mt})
            if mt in UPSTREAM_ALL_PUBLIC:
                continue
            if header_is_public(trel, by_name[mt], modules):
                continue
            sites.append({"file": rel, "line": text.count("\n", 0, match.start()) + 1,
                          "header": trel, "from_module": mf, "to_module": mt})
    return {
        "sites": sites,
        "pair_counts": pair_counts,
        "cross_records": cross_records,
        "cross_module_includes": cross,
        "unmapped_includer_directives": unmapped_includers,
        "unowned_family_internal": family_internal,
        "unmapped_target_public": public_unknown,
        "claimed_target_includes": claimed,
        "unmapped_target_includes": sum(unmapped_targets.values()),
        "unmapped_target_headers": sorted(unmapped_targets),
    }


def direction_check(registry: dict, records: list[dict],
                    waiver_for=None) -> dict:
    """Judge include direction from the registry's `layers` (arch-debt-layer2
    autonomy default: a lower layer must not include a higher one, and a
    same-layer include is a violation when the reverse include also exists).
    Upstream vendored modules are skipped (no rank of their own). Each
    violating record may be waived by a `--deferred` entry matching on
    (site file, header) — the same instrument and staleness rules as the
    privacy gate, so deferred direction debt stays visible and self-expiring."""
    layers = {m["name"]: m["layer"] for m in registry.get("modules", [])}
    upward: list[dict] = []
    bidirectional: list[dict] = []
    waived: list[dict] = []
    for r in records:
        a, b = r["from_module"], r["to_module"]
        if a in UPSTREAM_ALL_PUBLIC or b in UPSTREAM_ALL_PUBLIC:
            continue
        if a not in layers or b not in layers:
            continue
        if layers[b] > layers[a]:
            kind = "upward"
        elif layers[a] == layers[b]:
            if r.get("reverse_exists"):
                kind = "bidirectional"
            else:
                continue
        else:
            continue
        item = {**r, "layer_from": layers[a], "layer_to": layers[b], "kind": kind}
        w = waiver_for(r) if waiver_for else None
        if w is not None and w.get("reason"):
            waived.append({**item, "reason": str(w["reason"])})
        else:
            (upward if kind == "upward" else bidirectional).append(item)
    return {
        "ok": not upward and not bidirectional,
        "upward_includes": len(upward),
        "bidirectional_includes": len(bidirectional),
        "waived_sites": len(waived),
        "upward": upward,
        "bidirectional": bidirectional,
        "waived": waived,
    }


def load_waivers(path: Path | None) -> list[dict]:
    if path is None:
        return []
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise dc.ToolError(f"unreadable deferred file {path}: {exc}", dc.EXIT_FAILURE)
    if not isinstance(data, list) or not all(isinstance(w, dict) for w in data):
        raise dc.ToolError(f"deferred file {path} must be a JSON list of objects",
                           dc.EXIT_FAILURE)
    return data


def evaluate(repo: Path, registry: dict, waivers: list[dict]) -> dict:
    """Run the scan and apply waivers. A waiver matches a site on both the
    including file and the included header and must carry a reason."""
    validate_public_headers(registry)
    wiring = nt.Wiring(repo)
    file_mod, unmapped = build_file_module_map(repo, registry, wiring)
    scanned = scan(repo, registry, file_mod)

    def waiver_for(site: dict) -> dict | None:
        for w in waivers:
            if w.get("site") == site["file"] and w.get("header") == site["header"]:
                return w
        return None

    active: list[dict] = []
    deferred: list[dict] = []
    for s in scanned["sites"]:
        w = waiver_for(s)
        if w is not None and w.get("reason"):
            deferred.append({**s, "reason": str(w["reason"])})
        else:
            active.append(s)
    # Same-layer records need to know whether the reverse include exists
    # (bidirectional pair rule) before direction judgement.
    pair_keys = scanned.get("pair_counts", {})
    records = []
    for r in scanned.get("cross_records", []):
        a, b = r["from_module"], r["to_module"]
        r = dict(r)
        r["reverse_exists"] = (b, a) in pair_keys
        records.append(r)
    direction = direction_check(registry, records, waiver_for)
    # A waiver that no longer covers a real site (privacy OR direction) is
    # stale: left in place it would silently cover a future regression at
    # the same spot.
    live = {(d["file"], d["header"]) for d in deferred}
    live |= {(d["file"], d["header"]) for d in direction["waived"]}
    stale = [w for w in waivers if (w.get("site"), w.get("header")) not in live]

    by_pair: dict[tuple[str, str], int] = {}
    for s in active:
        key = (s["from_module"], s["to_module"])
        by_pair[key] = by_pair.get(key, 0) + 1
    return {
        "ok": not active and not stale and direction["ok"],
        "cross_module_private_includes": len(active),
        "waived_sites": len(deferred),
        "stale_waivers": len(stale),
        "unmapped_files": unmapped,
        **{k: v for k, v in scanned.items() if k not in ("sites", "pair_counts", "cross_records")},
        "pairs": [{"from": a, "to": b, "directives": n}
                  for (a, b), n in sorted(by_pair.items(), key=lambda kv: (-kv[1], kv[0]))],
        "sites": active,
        "deferred": deferred,
        "stale": stale,
        "direction": direction,
    }


def _summary(result: dict) -> list[str]:
    text = [f"cross_module_private_includes={result['cross_module_private_includes']} "
            f"waived={result['waived_sites']} stale_waivers={result['stale_waivers']}",
            f"coverage: cross_module_includes={result['cross_module_includes']} "
            f"unmapped_files={result['unmapped_files']} "
            f"unmapped_target_includes={result['unmapped_target_includes']} "
            f"claimed_target_includes={result.get('claimed_target_includes', 0)} "
            f"unowned_family_internal={result['unowned_family_internal']}"]
    text += [f"  {p['from']} -> {p['to']}: {p['directives']} directive(s)"
             for p in result["pairs"][:25]]
    text += [f"  site: {s['file']}:{s['line']} includes {s['header']} ({s['to_module']} private)"
             for s in result["sites"][:40]]
    text += [f"  deferred: {d['file']} -> {d['header']}: {d['reason']}" for d in result["deferred"]]
    text += [f"  stale waiver (site no longer exists): {s.get('site')} -> {s.get('header')}"
             for s in result["stale"]]
    direction = result.get("direction") or {}
    if direction:
        text += [f"direction: upward={direction['upward_includes']} "
                 f"bidirectional={direction['bidirectional_includes']} "
                 f"waived={direction['waived_sites']} ok={direction['ok']}"]
        text += [f"  upward: {u['file']}:{u.get('line', '?')} {u['from_module']} (L{u['layer_from']}) -> "
                 f"{u['to_module']} (L{u['layer_to']}) via {u['header']}" for u in direction["upward"][:25]]
        text += [f"  bidirectional: {b['file']}:{b.get('line', '?')} {b['from_module']} <-> {b['to_module']} "
                 f"via {b['header']}" for b in direction["bidirectional"][:25]]
        text += [f"  direction deferred: {d['file']} -> {d['header']}: {d['reason']}"
                 for d in direction["waived"]]
    return text


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Cross-module header-privacy gate.")
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--direction", action="store_true",
                        help="print the include-direction report (the check itself "
                             "is always on and fails the gate)")
    parser.add_argument("--deferred", type=Path, default=None,
                        help="JSON list of waived sites (site + header + reason); "
                             "defaults to the repository's cmake/include-deferred.json "
                             "when that file exists")
    parser.add_argument("--registry", type=Path, default=REGISTRY_REL)
    args = parser.parse_args(argv)

    try:
        repo = dc.find_repo_root()
        registry_path = args.registry if args.registry.is_absolute() else repo / args.registry
        try:
            registry = json.loads(registry_path.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError) as exc:
            raise dc.ToolError(f"unreadable module registry {registry_path}: {exc}",
                               dc.EXIT_REFUSED)
        deferred_path = None
        if args.deferred is not None:
            deferred_path = args.deferred if args.deferred.is_absolute() else repo / args.deferred
        elif (repo / DEFERRED_REL).is_file():
            deferred_path = repo / DEFERRED_REL
        result = evaluate(repo, registry, load_waivers(deferred_path))
        result["deferred_file"] = deferred_path.relative_to(repo).as_posix() if deferred_path else None
        dc.emit(result, args.json, _summary(result))
        return dc.EXIT_OK if result["ok"] else dc.EXIT_FAILURE
    except dc.ToolError as exc:
        print(f"check_includes: {exc}", file=sys.stderr)
        return exc.exit_code


if __name__ == "__main__":
    sys.exit(main())
