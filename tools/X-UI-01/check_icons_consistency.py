#!/usr/bin/env python3
"""check_icons_consistency.py — X-UI-01: resources/forms <-> code consistency (#2321)

Three checks, all cheap, all deterministic:

1. every qrc alias target file exists on disk (a dangling alias is a blank
   icon that no compiler will ever catch)
2. src/app/sicnu_icons.h is in sync with the qrc — every alias has exactly
   one constant, no extra constants, correct paths
3. no bare ":/icons/..." string literals in src/ outside the generated
   header — icon references go through SicnuIcons so typos are compile errors

Exits nonzero and prints every violation when any check fails.
"""
import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
QRC = REPO / "docs/design/ui/svg-icons/icons.qrc"
HEADER = REPO / "src/app/sicnu_icons.h"
SCAN_ROOTS = [REPO / "src"]


def camelize(alias: str) -> str:
    parts = [p for p in re.split(r"_", alias) if p]
    return "k" + "".join(p[:1].upper() + p[1:] for p in parts)


def main() -> int:
    failures = []
    qrc = QRC.read_text(encoding="utf-8")
    entries = re.findall(r'<file alias="([^"]+)">([^<]+)</file>', qrc)
    aliases = {a for a, _ in entries}

    # 1. alias target files exist
    for alias, target in entries:
        if not (QRC.parent / target).is_file():
            failures.append(f"alias '{alias}' targets missing file {target}")

    # 2. generated header in sync
    if not HEADER.is_file():
        failures.append(f"{HEADER.relative_to(REPO)} missing — run tools/X-UI-01/generate_sicnu_icons.py")
    else:
        header = HEADER.read_text(encoding="utf-8")
        constants = dict(re.findall(r"inline const QString (\w+) = QStringLiteral\( \"(:/icons/[^\"]+)\" \)", header))
        for alias in sorted(aliases):
            expected = camelize(alias)
            if expected not in constants:
                failures.append(f"alias '{alias}' has no constant {expected} — regenerate sicnu_icons.h")
            elif constants[expected] != f":/icons/{alias}":
                failures.append(f"constant {expected} path drifted: {constants[expected]} != :/icons/{alias}")
        for name in constants:
            if name not in {camelize(a) for a in aliases}:
                failures.append(f"constant {name} has no qrc alias — regenerate sicnu_icons.h")

    # 3. no bare :/icons/ literals outside the generated header
    literal = re.compile(r'":/icons/[^"]+"')
    for root in SCAN_ROOTS:
        for path in sorted(root.rglob("*")):
            if path.suffix not in (".cpp", ".h", ".hpp", ".cc"):
                continue
            if path.samefile(HEADER) if path.name == "sicnu_icons.h" else False:
                continue
            if path.name == "sicnu_icons.h":
                continue
            try:
                text = path.read_text(encoding="utf-8", errors="ignore")
            except OSError:
                continue
            for i, line in enumerate(text.splitlines(), 1):
                if literal.search(line):
                    failures.append(f"{path.relative_to(REPO)}:{i}: bare :/icons literal — use SicnuIcons constants")

    if failures:
        print(f"X-UI-01 FAIL — {len(failures)} violation(s):")
        for f in failures[:40]:
            print(f"  ✗ {f}")
        return 1
    print(f"X-UI-01 PASS — {len(aliases)} aliases consistent, no bare literals")
    return 0


if __name__ == "__main__":
    sys.exit(main())
