#!/usr/bin/env python3
"""Import the OCR deep-review P2/P3 test-increment list (issue #2859).

Parses the gist ``review-2026-12-23-p2p3-TE.md`` (191 findings, P2 122 / P3 69)
into a TSV disposition table used by the foundation-test-debt-p2p3-burn track.

Usage (run from the repository root)::

    python3 scripts/dev/import_review_list.py                 # import + write TSV
    python3 scripts/dev/import_review_list.py --check         # verify: exit 0 == 191 rows

Defaults read/write inside ``.planning/foundation-test-debt-p2p3-burn-202612b/``.
The gist markdown is committed next to the table so ``--check`` is self-contained.
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

TRACK_DIR = Path(".planning/foundation-test-debt-p2p3-burn-202612b")
DEFAULT_INPUT = TRACK_DIR / "review-2026-12-23-p2p3-TE.md"
DEFAULT_OUTPUT = TRACK_DIR / "review_list.tsv"

EXPECTED_TOTAL = 191
EXPECTED_P2 = 122
EXPECTED_P3 = 69

# e.g. tests/test_foo.cpp:143 | tests/test_foo.cpp:143-150 | tests/cli_x.py
LOCATION_RE = re.compile(
    r"^(?P<path>\S+\.(?:cpp|cc|h|hpp|py|cmake|txt|json|sh|qss|ui))(?::(?P<line>\d+(?:-\d+)?))?$"
)

TSV_HEADER = ["id", "level", "file", "line", "extra_locations", "summary", "suggestion"]


def parse_gist(text: str) -> list[dict[str, str]]:
    """Parse the gist markdown table into normalized row dicts."""
    rows: list[dict[str, str]] = []
    for raw in text.splitlines():
        line = raw.strip()
        if not line.startswith("| TE-"):
            continue
        cells = [c.strip() for c in line.strip("|").split("|")]
        if len(cells) < 4:
            raise ValueError(f"malformed row (expected >=4 columns): {line[:120]}")
        fid, level, location, summary = cells[0], cells[1], cells[2], cells[3]
        if level not in ("P2", "P3"):
            raise ValueError(f"{fid}: unexpected level {level!r}")
        path, lineno = split_location(fid, location)
        summary, suggestion, extra = split_summary(fid, summary, path, lineno)
        rows.append(
            {
                "id": fid,
                "level": level,
                "file": path,
                "line": lineno,
                # Compound rows echo their location list (possibly several
                # files, e.g. TE-16-F10 spans four) inside the summary cell;
                # keep it verbatim so secondary files are not lost.
                "extra_locations": extra,
                "summary": summary,
                "suggestion": suggestion,
            }
        )
    return rows


def split_location(fid: str, location: str) -> tuple[str, str]:
    """Take the primary file:line from the location column."""
    primary = location.split("；")[0].split(";")[0].strip()
    m = LOCATION_RE.match(primary)
    if not m:
        raise ValueError(f"{fid}: unparsable location {location!r}")
    return m.group("path"), m.group("line") or ""


def split_summary(fid: str, summary: str, path: str, lineno: str) -> tuple[str, str, str]:
    """Normalize compound rows (``ID / loc / problem / suggestion /``).

    Some gist rows repeat the id, location, then carry problem and suggested
    fix separated by `` / ``. Plain rows keep their summary verbatim.
    Returns (summary, suggestion, extra_locations).
    """
    if summary.startswith(fid + " / "):
        parts = [p.strip() for p in summary.split(" / ") if p.strip()]
        # parts[0] == id, parts[1] == location echo, rest == problem [+ fix]
        if len(parts) >= 3:
            problem = " / ".join(parts[2:-1]) if len(parts) > 3 else parts[2]
            fix = parts[-1] if len(parts) > 3 else ""
            echo = parts[1]
            primary = f"{path}:{lineno}" if lineno else path
            extra = echo if echo != primary else ""
            return problem, fix.rstrip(" /").rstrip(), extra
    return summary, "", ""


def validate(rows: list[dict[str, str]]) -> None:
    ids = [r["id"] for r in rows]
    if len(ids) != len(set(ids)):
        dupes = sorted({i for i in ids if ids.count(i) > 1})
        raise ValueError(f"duplicate ids: {dupes}")
    p2 = sum(1 for r in rows if r["level"] == "P2")
    p3 = sum(1 for r in rows if r["level"] == "P3")
    if len(rows) != EXPECTED_TOTAL or p2 != EXPECTED_P2 or p3 != EXPECTED_P3:
        raise ValueError(
            f"row counts {len(rows)}/{p2}/{p3} != expected "
            f"{EXPECTED_TOTAL}/{EXPECTED_P2}/{EXPECTED_P3}"
        )


def write_tsv(rows: list[dict[str, str]], out: Path) -> None:
    out.parent.mkdir(parents=True, exist_ok=True)
    lines = ["\t".join(TSV_HEADER)]
    for r in rows:
        cells = [r[c].replace("\t", " ") for c in TSV_HEADER]
        lines.append("\t".join(cells))
    out.write_text("\n".join(lines) + "\n", encoding="utf-8")


def read_tsv(path: Path) -> list[dict[str, str]]:
    lines = path.read_text(encoding="utf-8").splitlines()
    if not lines or lines[0].split("\t") != TSV_HEADER:
        raise ValueError(f"bad TSV header in {path}")
    return [dict(zip(TSV_HEADER, ln.split("\t"))) for ln in lines[1:] if ln]


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--input", type=Path, default=DEFAULT_INPUT, help="gist markdown path")
    ap.add_argument("--out", type=Path, default=DEFAULT_OUTPUT, help="output TSV path")
    ap.add_argument(
        "--check",
        action="store_true",
        help="verify parse + stored table instead of writing",
    )
    args = ap.parse_args(argv)

    if not args.input.is_file():
        print(f"ERROR: input not found: {args.input}", file=sys.stderr)
        return 2
    text = args.input.read_text(encoding="utf-8")  # decode raw bytes as UTF-8
    rows = parse_gist(text)
    validate(rows)

    if args.check:
        if not args.out.is_file():
            print(f"ERROR: stored table not found: {args.out}", file=sys.stderr)
            return 2
        stored = read_tsv(args.out)
        if stored != rows:
            print("ERROR: stored table differs from re-parsed gist", file=sys.stderr)
            return 2
    else:
        write_tsv(rows, args.out)

    p2 = sum(1 for r in rows if r["level"] == "P2")
    p3 = len(rows) - p2
    print(f"{len(rows)} 条（P2 {p2} / P3 {p3}）→ {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
