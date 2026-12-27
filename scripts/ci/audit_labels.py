#!/usr/bin/env python3
"""audit_labels.py — tier=platform label coverage audit (GOAL-06 WP-D).

The tier=platform lane (#1682) only works if five independent membership
sources agree:

  1. registration — sicnu_add_platform_tier_alias(...) calls in
     tests/CMakeLists.txt (what `ctest -L tier=platform` can select);
  2. driver default — scripts/ci/run_test_tier.ps1 $Targets default;
  3. driver default — scripts/ci/run_test_tier.sh TARGETS default;
  4. workflow default — platform-tests-optin.yml targets input default;
  5. macOS CI build — the test targets on ci.yml's build-mac command.

A target present in any driver but missing from registration can never be
selected by the lane (gap class "missing"); an alias whose binary is never
defined cannot even build ("dangling"); an alias no driver exercises is
dead weight ("unexercised").

Usage:
  python scripts/ci/audit_labels.py [--json] [--strict] [--root .]
Exit codes: 0 audit ran (gaps are data, not failure); 1 audit-tool error;
with --strict: 2 when any missing/dangling/unexercised gap exists.
"""

import argparse
import json
import re
import sys
from pathlib import Path

ALIAS_RE = re.compile(r"sicnu_add_platform_tier_alias\(\s*([A-Za-z0-9_]+)\s*\)")
PS1_TARGETS_RE = re.compile(r"\$Targets\s*=\s*'([^']+)'")
SH_TARGETS_RE = re.compile(r'^TARGETS="([^"]+)"', re.MULTILINE)
YAML_DEFAULT_RE = re.compile(r"targets:.*?default:\s*'([^']+)'", re.DOTALL)
MAC_BUILD_RE = re.compile(
    r"cmake\s+--build\s+build-mac\s+--parallel\s+2\s+--target\s+([^\n]+)")
BINARY_RE_TMPL = r"(?:add_executable|sicnu_add_\w*[Tt]est\w*)\(\s*{}\b"


def read(path):
    try:
        return path.read_text(encoding="utf-8")
    except OSError:
        return ""


def split_names(blob):
    return sorted(n for n in re.split(r"\s+", blob.strip()) if n)


def audit(root):
    findings = {"errors": []}
    cmakelists = read(root / "tests/CMakeLists.txt")
    if not cmakelists:
        findings["errors"].append("tests/CMakeLists.txt unreadable")
        return findings

    aliases = sorted(set(ALIAS_RE.findall(cmakelists)))

    drivers = {}
    # A driver file that exists but yields no names means the regex silently
    # stopped matching (reformat, rename) — that must be a loud audit error,
    # not a quiet drop-out that turns --strict falsely green.
    driver_specs = [
        ("run_test_tier.ps1", root / "scripts/ci/run_test_tier.ps1", PS1_TARGETS_RE),
        ("run_test_tier.sh", root / "scripts/ci/run_test_tier.sh", SH_TARGETS_RE),
        ("platform-tests-optin.yml", root / ".github/workflows/platform-tests-optin.yml", YAML_DEFAULT_RE),
        ("ci.yml macos-build", root / ".github/workflows/ci.yml", MAC_BUILD_RE),
    ]
    for name, path, rx in driver_specs:
        text = read(path)
        if not text:
            findings["errors"].append(f"driver file unreadable: {name}")
            continue
        m = rx.search(text)
        if not m:
            findings["errors"].append(f"driver default no longer matches in {name} — update audit regex")
            continue
        names = split_names(m.group(1))
        if name == "ci.yml macos-build":
            # The macOS seam builds the install closure in the same command;
            # only its test executables participate in tier membership.
            names = [n for n in names if n.startswith("test_")]
        drivers[name] = names

    expected = {}
    for source, names in drivers.items():
        for n in names:
            expected.setdefault(n, []).append(source)

    missing = sorted(n for n in expected if n not in aliases)
    unexercised = sorted(a for a in aliases if a not in expected)
    # The union check above is not enough: the lane only works if the
    # membership channels AGREE. A registered target dropped from one
    # driver's default but kept in another passes the union check while
    # that channel silently skips it (run drivers) or never builds the
    # binary the lane then selects (macOS build list).
    inconsistent = []
    for a in aliases:
        absent = [name for name, names in drivers.items() if a not in names]
        if absent and a in expected:
            inconsistent.append({"target": a, "missing_from": sorted(absent)})
    dangling = []
    for a in aliases:
        if not re.search(BINARY_RE_TMPL.format(re.escape(a)), cmakelists):
            dangling.append(a)

    findings.update({
        "labeled": len(aliases),
        "missing": len(missing),
        "aliases": aliases,
        "expected_union": sorted(expected),
        "gaps": {
            "missing": [{"target": n, "required_by": expected[n]} for n in missing],
            "dangling": dangling,
            "unexercised": unexercised,
            "inconsistent": inconsistent,
        },
        "drivers": drivers,
    })
    return findings


def main():
    ap = argparse.ArgumentParser(description="tier=platform label coverage audit")
    ap.add_argument("--json", action="store_true")
    ap.add_argument("--strict", action="store_true",
                    help="exit 2 when missing/dangling gaps exist")
    ap.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    args = ap.parse_args()

    findings = audit(args.root.resolve())
    if findings["errors"]:
        for e in findings["errors"]:
            print(f"error: {e}", file=sys.stderr)
        return 1

    if args.json:
        # compact machine form first: the gate greps labeled=/missing=
        slim = {
            "labeled": findings["labeled"],
            "missing": findings["missing"],
            "aliases": findings["aliases"],
            "gaps": findings["gaps"],
            "drivers": findings["drivers"],
        }
        print(json.dumps(slim, indent=1, ensure_ascii=False))
    else:
        print(f"labeled={findings['labeled']} missing={findings['missing']}")
        print(f"aliases: {', '.join(findings['aliases'])}")
        for gap in findings["gaps"]["missing"]:
            print(f"MISSING: {gap['target']} required by {', '.join(gap['required_by'])}")
        for d in findings["gaps"]["dangling"]:
            print(f"DANGLING: {d} aliased but binary never defined")
        for u in findings["gaps"]["unexercised"]:
            print(f"unexercised: {u} aliased but in no driver default")
        for gap in findings["gaps"]["inconsistent"]:
            print(f"INCONSISTENT: {gap['target']} missing from "
                  f"{', '.join(gap['missing_from'])}")
        if not any(findings["gaps"][key] for key in ("missing", "dangling", "unexercised", "inconsistent")):
            print("tier=platform label coverage: no gaps")

    print(f"labeled={findings['labeled']} missing={findings['missing']}", file=sys.stderr)
    if args.strict and any(findings["gaps"][key] for key in ("missing", "dangling", "unexercised", "inconsistent")):
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
