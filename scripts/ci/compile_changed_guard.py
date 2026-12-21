#!/usr/bin/env python3
"""compile_changed_guard.sh — GCC same-pattern scanner for test sources.

Catches the [-fpermissive] class that broke master CI (run 50308062127):
passing a `const double[6]` (or any const double buffer) to an API that
takes `double*`, e.g. GDALSetGeoTransform. MSVC accepts it; GCC refuses.

Scope: tests/**/*.cpp. A call site is a violation when its argument
resolves to a variable declared `const double <name>[...]` in the same
file, and the argument is not wrapped in const_cast<double *>.
"""

import re
import sys
from pathlib import Path

CALL_RE = re.compile(r"GDALSetGeoTransform\s*\(\s*[^,]+,\s*((?:[^()]|\([^()]*\))+)\s*\)")
# C++ member form (GDALDataset::SetGeoTransform takes double*, one argument):
# ds->SetGeoTransform( gt ) / ds.SetGeoTransform( gt )
MEMBER_CALL_RE = re.compile(r"(?:->|\.)\s*SetGeoTransform\s*\(\s*((?:[^()]|\([^()]*\))+)\s*\)")
CAST_RE = re.compile(r"^const_cast\s*<\s*double\s*\*?\s*>\s*\(\s*(.+?)\s*\)$")
CONST_DECL_RE = re.compile(r"const\s+double\s+(\w+)\s*\[|const\s+QVector<double>\s+(\w+)\b")
NONCONST_DECL_RE = re.compile(r"(?<!const )\bdouble\s+(\w+)\s*\[|std::array<double,\s*6>\s+(\w+)\b|(?<!const )QVector<double>\s+(\w+)\b")
IDENT_RE = re.compile(r"[A-Za-z_]\w*")


def violations(path: Path) -> tuple[list[tuple[int, str]], int]:
    text = path.read_text(encoding="utf-8", errors="replace")
    lines = text.split("\n")
    const_decls: dict[str, list[int]] = {}
    for i, line in enumerate(lines):
        for m in CONST_DECL_RE.finditer(line):
            name = m.group(1) or m.group(2)
            const_decls.setdefault(name, []).append(i + 1)
    nonconst_decls: dict[str, list[int]] = {}
    for i, line in enumerate(lines):
        for m in NONCONST_DECL_RE.finditer(line):
            name = m.group(1) or m.group(2) or m.group(3)
            if name:
                nonconst_decls.setdefault(name, []).append(i + 1)
    found = []
    casted = 0
    calls = list(CALL_RE.finditer(text)) + list(MEMBER_CALL_RE.finditer(text))
    for m in calls:
        call_line = text.count("\n", 0, m.start()) + 1
        arg = m.group(1).strip()
        if CAST_RE.match(arg):
            casted += 1  # const_cast is GCC-legal; not a violation
            continue
        if arg.endswith(".data()"):
            arg = arg[: -len(".data()")]
        for ident in IDENT_RE.findall(arg):
            # violation only if a const decl sits above the call and no
            # non-const re-declaration shadows it in between
            above = [ln for ln in const_decls.get(ident, []) if ln < call_line]
            if not above:
                continue
            last_const = max(above)
            shadowed = any(
                last_const < ln < call_line for ln in nonconst_decls.get(ident, [])
            )
            if not shadowed:
                found.append((call_line, ident))
    return found, casted


def main() -> int:
    root = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(".")
    bad = []
    total_casted = 0
    total_calls = 0
    for path in sorted((root / "tests").glob("**/*.cpp")):
        found, casted = violations(path)
        total_casted += casted
        content = path.read_text(encoding="utf-8", errors="replace")
        total_calls += len(CALL_RE.findall(content)) + len(MEMBER_CALL_RE.findall(content))
        for line, ident in found:
            bad.append(f"{path}:{line}: const double '{ident}' passed by pointer (GCC [-fpermissive])")
    for b in bad:
        print(b)
    print(f"scan: {total_calls} call site(s), {total_casted} const_cast-wrapped (legal), {len(bad)} violation(s)")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
