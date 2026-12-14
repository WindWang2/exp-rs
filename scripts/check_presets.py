#!/usr/bin/env python3
"""check_presets.py — CMakePresets.json hygiene assertions (WP2, ds41-build-portability).

Asserts, without running a configure:
  * schema basics (version 6, cmake minimum, names unique);
  * inheritance chains resolve (inherits) before any field is asserted;
  * every build/test preset references an existing configure preset;
  * build presets pin a job count within the project's parallel cap
    (default 1, cap 2 — ADR 0147 / D7 resource discipline);
  * test presets pin -j1 and QT_QPA_PLATFORM=offscreen;
  * a dev, a CI and an offline-lab profile exist and are distinguishable;
  * no preset hardwires an absolute path in binaryDir (must be ${sourceDir}-relative)
    so the file is usable from a fresh clone on any machine;
  * all binaryDirs live under the unified ${sourceDir}/.build/<presetName>
    layout (multi-worktree ccache sharing, no scattered build-* trees);
  * the canonical cross-platform dev pair (linux-dev / win-dev) exists with
    host-system conditions.

Exit 0 iff every assertion holds; each check prints ok/FAIL with its evidence.
"""
from __future__ import annotations

import json
import sys

JOBS_CAP = 2  # hard cap; -j3+ is refused everywhere in this repo


def main() -> int:
    path = sys.argv[1] if len(sys.argv) > 1 else "CMakePresets.json"
    try:
        with open(path, encoding="utf-8") as fh:
            data = json.load(fh)
    except (OSError, json.JSONDecodeError) as exc:
        print(f"check_presets: FAIL: cannot read {path}: {exc}")
        return 1

    failures = 0

    def check(ok: bool, what: str, detail: str = "") -> None:
        nonlocal failures
        if ok:
            print(f"  ok: {what}")
        else:
            failures += 1
            print(f"  FAIL: {what}" + (f" — {detail}" if detail else ""))

    print(f"check_presets: {path}")

    check(data.get("version") == 6, "presets version is 6", str(data.get("version")))
    cmr = data.get("cmakeMinimumRequired", {})
    check(bool(cmr.get("major")), "cmakeMinimumRequired declared", str(cmr))

    conf = data.get("configurePresets", [])
    names = [p.get("name") for p in conf]
    check(len(names) == len(set(names)), "configure preset names unique", str(names))

    # Resolve inheritance chains: child presets inherit fields they do not
    # override, exactly like CMake does. Macros ${presetName} in inherited
    # fields expand to the FINAL preset's name, so binaryDir uniqueness must
    # be judged on the expanded result, not the raw template string.
    by_name = {p.get("name"): p for p in conf}

    def resolve(preset):
        merged = {}
        chain = []

        def walk(p):
            for parent in p.get("inherits", []) if isinstance(p.get("inherits"), list) else ([p["inherits"]] if p.get("inherits") else []):
                if parent in by_name and parent not in chain:
                    chain.append(parent)
                    walk(by_name[parent])
            for key, value in p.items():
                if key == "inherits":
                    continue
                if key == "cacheVariables" and isinstance(value, dict):
                    merged.setdefault("cacheVariables", {}).update(value)
                else:
                    merged[key] = value

        walk(preset)
        return merged

    resolved = [resolve(p) for p in conf]
    visible = [p for p in resolved if not p.get("hidden")]

    def expanded_binary_dir(p):
        return str(p.get("binaryDir", "")).replace("${presetName}", str(p.get("name")))
    check(all(p.get("binaryDir") for p in visible), "every visible configure preset resolves a binaryDir")
    check(
        all(p.get("description") or p.get("displayName") for p in visible),
        "every visible configure preset is described",
    )
    check(
        all(str(p.get("binaryDir", "")).startswith("${sourceDir}/.build/") for p in visible),
        "binaryDir lives under the unified ${sourceDir}/.build/ layout",
        str([p.get("binaryDir") for p in visible]),
    )
    canonical = [p for p in conf if p.get("name") in ("linux-dev", "win-dev")]
    check(len(canonical) == 2, "canonical linux-dev/win-dev pair exists")
    check(
        all(p.get("condition") for p in canonical),
        "linux-dev/win-dev carry host-system conditions",
    )
    # Two configure presets sharing a binaryDir silently clobber each other's
    # CMakeCache (the second configure rewrites the first's generator/flags),
    # so uniqueness is asserted, not just presence.
    bdirs = [expanded_binary_dir(p) for p in visible]
    check(len(bdirs) == len(set(bdirs)), "configure preset binaryDirs unique after ${presetName} expansion",
          str(bdirs))

    # profile coverage: a dev lane, a CI lane, an offline/lab lane
    lab = [p for p in resolved if str(p.get("cacheVariables", {}).get("SICNU_LAB_PROFILE")) == "ON"]
    check(len(lab) >= 1, "an offline/lab profile preset exists (SICNU_LAB_PROFILE=ON)")
    dev = [p for p in resolved if str(p.get("cacheVariables", {}).get("CMAKE_BUILD_TYPE")) == "Debug"]
    check(len(dev) >= 1, "a Debug dev profile exists")
    rel = [p for p in resolved if str(p.get("cacheVariables", {}).get("CMAKE_BUILD_TYPE")) == "Release"]
    check(len(rel) >= 1, "a Release CI profile exists")

    builds = data.get("buildPresets", [])
    check(len(builds) >= 1, "build presets exist")
    for bp in builds:
        ref = bp.get("configurePreset")
        check(ref in names, f"build preset '{bp.get('name')}' references an existing configure preset", str(ref))
        jobs = bp.get("jobs")
        check(
            isinstance(jobs, int) and 1 <= jobs <= JOBS_CAP,
            f"build preset '{bp.get('name')}' pins jobs within 1..{JOBS_CAP}",
            str(jobs),
        )

    tests = data.get("testPresets", [])
    check(len(tests) >= 1, "test presets exist")
    for tp in tests:
        ref = tp.get("configurePreset")
        check(ref in names, f"test preset '{tp.get('name')}' references an existing configure preset", str(ref))
        # CMake <3.28 has no testPreset "jobs" field; ctest parallelism is pinned
        # through the environment instead (CTEST_PARALLEL_LEVEL=1, offscreen Qt).
        env = tp.get("environment", {})
        check(
            str(env.get("CTEST_PARALLEL_LEVEL")) == "1",
            f"test preset '{tp.get('name')}' pins ctest -j1 (CTEST_PARALLEL_LEVEL)",
            str(env),
        )
        check(
            env.get("QT_QPA_PLATFORM") == "offscreen",
            f"test preset '{tp.get('name')}' runs offscreen",
            str(env),
        )
        out = tp.get("output", {})
        check(
            bool(out.get("outputOnFailure")),
            f"test preset '{tp.get('name')}' reports failures verbatim",
        )

    if failures == 0:
        print("check_presets: ALL PASS")
        return 0
    print(f"check_presets: FAILED ({failures})")
    return 1


if __name__ == "__main__":
    sys.exit(main())
