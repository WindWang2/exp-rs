#!/usr/bin/env python3
"""ADR ledger checker: unique numbering, complete index, resolvable links.

Checks `docs/adr/` against `docs/adr/README.md`:
  1. duplicates   — no two numbered files share the same 4-digit number.
  2. index_missing — every numbered file appears in the README "Complete index"
                     section (backticked or linked filename).
  3. broken_links — every relative markdown link target in the README resolves
                     to an existing file (relative to `docs/adr/`).

Exit code 1 when any check fails. `--json` prints machine-readable details
(the human summary line `duplicates=N index_missing=N broken_links=N` is
printed first in both modes).

Stdlib only; run from anywhere: paths are resolved relative to this script.
"""

import argparse
import json
import re
import sys
from pathlib import Path

DOCS_ADR = Path(__file__).resolve().parent.parent.parent / "docs" / "adr"
README = DOCS_ADR / "README.md"
NUMBERED = re.compile(r"^(\d{4})-.+\.md$")
TOKEN = re.compile(r"\b(\d{4}-[A-Za-z0-9._-]+\.md)\b")
LINK = re.compile(r"\]\(([^)#\s]+)\)")


def complete_index_section(text: str) -> str:
    """Text between the '## Complete index' heading and the next '## '."""
    m = re.search(r"^## Complete index\s*$", text, re.M)
    if not m:
        return ""
    nxt = re.search(r"^## ", text[m.end():], re.M)
    return text[m.end(): m.end() + nxt.start()] if nxt else text[m.end():]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--json", action="store_true", help="print JSON details")
    args = parser.parse_args()

    files = sorted(p.name for p in DOCS_ADR.iterdir() if p.is_file())
    numbered = [f for f in files if NUMBERED.match(f)]

    # 1. duplicate numbers
    by_number: dict[str, list[str]] = {}
    for f in numbered:
        by_number.setdefault(f[:4], []).append(f)
    duplicates = [
        {"number": n, "files": fs} for n, fs in sorted(by_number.items()) if len(fs) > 1
    ]

    readme = README.read_text(encoding="utf-8")
    index_section = complete_index_section(readme)
    indexed = set(TOKEN.findall(index_section))

    # 2. numbered files missing from the Complete index section
    index_missing = [f for f in numbered if f not in indexed]

    # 3. relative markdown links that do not resolve
    broken_links = [
        {"link": target, "line": i}
        for i, line in enumerate(readme.splitlines(), 1)
        for target in LINK.findall(line)
        if not target.startswith(("http://", "https://", "mailto:", "#"))
        and not (DOCS_ADR / target).is_file()
    ]

    n_dup, n_miss, n_broken = len(duplicates), len(index_missing), len(broken_links)
    print(f"duplicates={n_dup} index_missing={n_miss} broken_links={n_broken}")
    if args.json:
        print(json.dumps(
            {
                "numbered_files": len(numbered),
                "duplicates": duplicates,
                "index_missing": index_missing,
                "broken_links": broken_links,
            },
            ensure_ascii=False,
            indent=2,
        ))
    else:
        for d in duplicates:
            print(f"duplicate {d['number']}: {', '.join(d['files'])}")
        for f in index_missing:
            print(f"not in Complete index: {f}")
        for b in broken_links:
            print(f"broken link line {b['line']}: {b['link']}")

    return 1 if (n_dup or n_miss or n_broken) else 0


if __name__ == "__main__":
    sys.exit(main())
