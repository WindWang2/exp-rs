#!/usr/bin/env python3
"""generate_sicnu_icons.py — derive src/app/sicnu_icons.h from icons.qrc (#2321)

The qrc alias vocabulary is vowel-stripped and illegible (``r_ster_c_lc``),
and the repo carries no mapping table: bare ``:/icons/...`` literals in
source silently rot because nothing checks them at compile time. This
generator makes the qrc the single source of truth and the header a pure
derived artifact — X-UI-01 fails CI when the two drift apart.

Constant naming is mechanical, never curated: split the alias on ``_``,
capitalize each segment, join, prefix ``k``. Legibility lives in the
comment beside each constant, which quotes the alias verbatim so grepping
the qrc and the source yields the same token.
"""
import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
QRC = REPO / "docs/design/ui/svg-icons/icons.qrc"
OUT = REPO / "src/app/sicnu_icons.h"

HEADER = """// sicnu_icons.h — GENERATED from docs/design/ui/svg-icons/icons.qrc
// by tools/X-UI-01/generate_sicnu_icons.py — do not edit by hand (#2321).
//
// Every icon alias in the qrc exactly once, as a compile-time constant.
// Bare ":/icons/..." literals in source are forbidden (X-UI-01 enforces):
// an alias typo must be a compile error here, never a blank icon at runtime.
//
// Naming rule (mechanical): split the alias on '_', capitalize each
// segment, join, prefix 'k'. The trailing comment quotes the alias verbatim
// so grep finds the same token in qrc and source.
#pragma once

#include <QList>
#include <QPair>
#include <QString>

namespace SicnuIcons
{

"""


def camelize(alias: str) -> str:
    parts = [p for p in re.split(r"_", alias) if p]
    return "k" + "".join(p[:1].upper() + p[1:] for p in parts)


def main() -> int:
    qrc = QRC.read_text(encoding="utf-8")
    aliases = sorted(set(re.findall(r'alias="([^"]+)"', qrc)))
    names = {}
    for alias in aliases:
        name = camelize(alias)
        if name in names:
            print(f"error: alias {alias} collides with {names[name]} after camelizing", file=sys.stderr)
            return 1
        names[name] = alias
    lines = [HEADER]
    for name in sorted(names):
        alias = names[name]
        lines.append(f'inline const QString {name} = QStringLiteral( ":/icons/{alias}" ); // {alias}\n')
    # Registry so smoke tests iterate the full census with zero duplication —
    # the table cannot drift from the constants because both are generated here.
    lines.append("\n/// Every (alias, resource-path) pair in the qrc — the smoke-test census.\n")
    lines.append("inline const QList<QPair<QString, QString>> kAliasCensus = {\n")
    for name in sorted(names):
        alias = names[name]
        lines.append(f'    {{ QStringLiteral( "{alias}" ), {name} }},\n')
    lines.append("};\n")
    lines.append("\n} // namespace SicnuIcons\n")
    OUT.write_text("".join(lines), encoding="utf-8")
    print(f"generated {OUT.relative_to(REPO)}: {len(names)} constants")
    return 0


if __name__ == "__main__":
    sys.exit(main())
