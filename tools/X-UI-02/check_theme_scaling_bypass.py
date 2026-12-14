#!/usr/bin/env python3
"""check_theme_scaling_bypass.py — X-UI-02: theme & scaling bypasses (#2321)

Two bypass families freeze text at fixed sizes while the global QSS/font
scaling moves:

1. inline setStyleSheet blocks carrying font/font-size declarations —
   the global stylesheet and application font scaling cannot reach them
2. QFont setPixelSize/setPointSize with numeric literals — custom-painted
   text frozen at compile-time sizes

The scan is count-pinned against baseline.json: exact per-file counts in
both directions. Growth means a new bypass — refuse it or take explicit
debt; shrinkage means repaid debt — update the baseline in the same commit
so the ledger stays honest.
"""
import json
import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
BASELINE = REPO / "tools/X-UI-02/baseline.json"

PAT_SS = re.compile(r"setStyleSheet")
PAT_FONT_SS = re.compile(r"font(-size)?\s*:")
PAT_FONT_FIXED = re.compile(r"set(?:Pixel|Point)Size(?:F)?\(\s*\d")


def scan():
    hits = {}
    for path in sorted((REPO / "src").rglob("*.cpp")) + sorted((REPO / "src").rglob("*.h")):
        try:
            lines = path.read_text(encoding="utf-8", errors="ignore").splitlines()
        except OSError:
            continue
        ss_font = fixed_font = 0
        for i, line in enumerate(lines):
            if PAT_SS.search(line):
                window = "\n".join(lines[i:i + 6])
                if PAT_FONT_SS.search(window):
                    ss_font += 1
            if PAT_FONT_FIXED.search(line):
                fixed_font += 1
        if ss_font or fixed_font:
            hits[str(path.relative_to(REPO))] = {"stylesheet_font": ss_font, "fixed_font": fixed_font}
    return hits


def main() -> int:
    baseline = json.loads(BASELINE.read_text(encoding="utf-8"))["files"]
    current = scan()
    failures = []
    for path in sorted(set(baseline) | set(current)):
        base = baseline.get(path, {"stylesheet_font": 0, "fixed_font": 0})
        cur = current.get(path, {"stylesheet_font": 0, "fixed_font": 0})
        for key in ("stylesheet_font", "fixed_font"):
            if cur[key] > base[key]:
                failures.append(
                    f"{path}: {key} grew {base[key]} -> {cur[key]} — new theme/scaling bypass; "
                    f"route through the global stylesheet/tokens instead" )
            elif cur[key] < base[key]:
                failures.append(
                    f"{path}: {key} shrank {base[key]} -> {cur[key]} — debt repaid! "
                    f"update tools/X-UI-02/baseline.json in the same commit" )
    if failures:
        print(f"X-UI-02 FAIL — {len(failures)} drift(s):")
        for f in failures[:30]:
            print(f"  ✗ {f}")
        return 1
    total = sum(v["stylesheet_font"] + v["fixed_font"] for v in current.values())
    print(f"X-UI-02 PASS — {total} baseline bypasses pinned, zero drift")
    return 0


if __name__ == "__main__":
    sys.exit(main())
