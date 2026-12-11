"""Mechanical staleness triage of swarm-review findings against a HEAD worktree.

For every finding, parse the cited `path:lines` tokens and classify each cited
path against HEAD:

  intact         file byte-identical between the review base and HEAD
  lines-present  file changed, but every meaningful cited base line is still in HEAD
  partial        file changed, some cited lines still present
  lines-gone     file changed, none of the meaningful cited lines still present
  gone           file deleted at HEAD
  moved          file renamed at HEAD (line analysis runs on the new path)
  unknown-path   path not in the base tree (typo / directory / generated file)

Usage: python -I triage.py <findings.jsonl> <worktree> <out.jsonl> R1=<base> R2=<base>
"""
import json
import os
import re
import subprocess
import sys
from collections import Counter, defaultdict

findings_path, worktree, out_path = sys.argv[1], sys.argv[2], sys.argv[3]
bases = {}
for a in sys.argv[4:]:
    k, v = a.split("=", 1)
    bases[k] = v

EXT = ("cpp|c|cc|cxx|h|hpp|hxx|inl|py|pyi|ts|js|mjs|cjs|json|yml|yaml|txt|cmake|cmd|bat|sh|ps1|"
       "xml|qss|ui|md|qrc|in|def|cfg|toml|pro|pri|java|kt|qml|tsv|csv|html|css|scss|proto|f90|"
       "sql|ini|conf|y|l|patch|diff|gd|spec|plist|gradle|mm|m|rst|ipynb|tsx|jsx|snap|jsonl|lua|vim")
PATH_RE = re.compile(
    r"(?<![A-Za-z0-9_/.\-])((?:[A-Za-z]:)?[A-Za-z0-9_.\-@+]+(?:/[A-Za-z0-9_.\-@+]+)*\.(?:%s))"
    r"(?P<lines>[:：]\s*\d+(?:\s*[-–~]\s*\d+)?(?:\s*[,，、]\s*\d+(?:\s*[-–~]\s*\d+)?)*)" % EXT)
LINES_RE = re.compile(r"(\d+)(?:\s*[-–~]\s*(\d+))?")
NOEXT = ("Makefile", "Dockerfile", ".gitignore", ".gitattributes", "CODEOWNERS", ".clang-tidy",
         ".editorconfig", ".cmake-format", "CMakePresets")


def git(*args, check=True):
    r = subprocess.run(["git", "-C", worktree] + list(args), capture_output=True)
    if check and r.returncode != 0:
        raise RuntimeError("git %s failed: %s" % (" ".join(args), r.stderr.decode("utf-8", "replace")[:300]))
    return r.stdout


class Base(object):
    """Per review base: tree listing, diff status vs HEAD, base blobs."""

    def __init__(self, rev):
        self.rev = git("rev-parse", rev).decode().strip()
        self.tree = set(git("ls-tree", "-r", "--name-only", "-z", self.rev).decode("utf-8").split("\0"))
        status = defaultdict(list)  # old path -> [(code, new path)]
        raw = git("diff", "--name-status", "-M", self.rev, "HEAD").decode("utf-8", "replace")
        for ln in raw.splitlines():
            parts = ln.split("\t")
            code = parts[0]
            if code.startswith("R") or code.startswith("C"):
                status[parts[1]].append((code[0], parts[2]))
            else:
                status[parts[1]].append((code[0], None))
        self.status = status
        self.blobs = {}
        self.moved_by_name = {}
        for old, entries in status.items():
            for code, new in entries:
                if new:
                    self.moved_by_name.setdefault(os.path.basename(old), []).append(new)

    def blob(self, path):
        if path not in self.blobs:
            r = subprocess.run(["git", "-C", worktree, "show", "%s:%s" % (self.rev, path)],
                               capture_output=True)
            self.blobs[path] = r.stdout.decode("utf-8", "replace") if r.returncode == 0 else None
        return self.blobs[path]


TRIVIAL = re.compile(r"^[\s{}();\[\]]*$|^(//|#|/\*|\*|import |from |#include|#pragma|#if|#endif|#else|#elif)")


def meaningful(line):
    s = line.strip()
    return len(s) >= 10 and not TRIVIAL.match(s)


def parse_ranges(lines_spec):
    out = []
    for m in LINES_RE.finditer(lines_spec):
        a = int(m.group(1))
        b = int(m.group(2)) if m.group(2) else a
        if b < a:
            a, b = b, a
        out.append((a, b))
    return out


def line_state(base_lines, head_set, head_index, ranges):
    """Return (state, present, total, head_line_of_first_present)."""
    base_idx = {i + 1 for i in range(len(base_lines))}
    want = []
    for a, b in ranges:
        for n in range(a, min(b, a + 60) + 1):
            if n in base_idx:
                want.append(n)
    ev = [(n, base_lines[n - 1].strip()) for n in want]
    ev = [(n, t) for n, t in ev if meaningful(t)]
    if not ev:
        return ("no-evidence", 0, 0, None)
    present = 0
    first = None
    for n, t in ev:
        if t in head_set:
            present += 1
            if first is None:
                first = head_index.get(t)
    if present == len(ev):
        return ("lines-present", present, len(ev), first)
    if present == 0:
        return ("lines-gone", 0, len(ev), None)
    return ("partial", present, len(ev), first)


bases = {k: Base(v) for k, v in bases.items()}
head_cache = {}


def head_lines(path):
    if path not in head_cache:
        full = os.path.join(worktree, path.replace("/", os.sep))
        try:
            with open(full, "rb") as fh:
                text = fh.read().decode("utf-8", "replace")
        except OSError:
            head_cache[path] = None
        else:
            head_cache[path] = text.split("\n")
    return head_cache[path]


ORDER = ["intact", "lines-present", "partial", "lines-gone", "moved", "gone", "unknown-path", "no-evidence"]
out_rows = []
unparsed = []
with open(findings_path, encoding="utf-8") as fh:
    rows = [json.loads(l) for l in fh if l.strip()]

for r in rows:
    b = bases[r["round"]]
    loc = r["loc"]
    refs = []
    for m in PATH_RE.finditer(loc):
        path = m.group(1)
        ranges = parse_ranges(m.group("lines")) if m.group("lines") else []
        refs.append((path, ranges, m.start()))
    # paths without extension
    for name in NOEXT:
        for m in re.finditer(r"(?<![A-Za-z0-9_/.\-])((?:[A-Za-z0-9_.\-@+]+/)*%s)([:：]\s*\d+(?:\s*[-–~]\s*\d+)?"
                             r"(?:\s*[,，、]\s*\d+(?:\s*[-–~]\s*\d+)?)*)?" % re.escape(name), loc):
            if not any(p == m.group(1) for p, _, _ in refs):
                refs.append((m.group(1), parse_ranges(m.group(2)) if m.group(2) else [], m.start()))
    # Any token that looks like path:NNN but was not parsed (diagnostics only)
    for m in re.finditer(r"([A-Za-z0-9_./\-@]+\.[A-Za-z0-9]{1,6})[:：]", loc):
        if not any(p == m.group(1) for p, _, _ in refs):
            unparsed.append((r["round"], r["fid"], m.group(1), loc[:160]))

    states = []
    detail = []
    for path, ranges, _ in refs:
        if path not in b.tree:
            states.append("unknown-path")
            detail.append({"path": path, "state": "unknown-path"})
            continue
        st = b.status.get(path)
        if not st:
            states.append("intact")
            hl = head_lines(path)
            ln = None
            if hl and ranges:
                ln = ranges[0][0] if ranges[0][0] <= len(hl) else None
            detail.append({"path": path, "state": "intact", "head_line": ln})
            continue
        code, new = st[0]
        target = new or path
        base_text = b.blob(path)
        hl = head_lines(target)
        if base_text is None or hl is None:
            states.append("gone" if code == "D" else "unknown-path")
            detail.append({"path": path, "state": states[-1], "new": new})
            continue
        head_set = set(x.strip() for x in hl)
        head_index = {}
        for i, x in enumerate(hl):
            head_index.setdefault(x.strip(), i + 1)
        state, present, total, first = line_state(base_text.split("\n"), head_set, head_index, ranges)
        final = "moved" if new else state
        states.append(final)
        d = {"path": path, "state": final, "new": new, "present": present, "total": total,
             "head_line": first}
        detail.append(d)
    if not refs:
        state = "unparsed"
    else:
        state = min(states, key=ORDER.index)
    r["triage"] = {"state": state, "states": states, "refs": detail}
    out_rows.append(r)

with open(out_path, "w", encoding="utf-8") as out:
    for r in out_rows:
        out.write(json.dumps(r, ensure_ascii=False) + "\n")

print("unparsed path-like tokens:", len(unparsed))
for u in unparsed[:40]:
    print("  ", u)
print()
per_issue = defaultdict(Counter)
for r in out_rows:
    per_issue[(r["round"], r["issue"], r["module"])][r["triage"]["state"]] += 1
print("%-3s %-6s %-16s %6s %8s %10s %8s %9s %6s %6s %8s" % (
    "rnd", "issue", "module", "total", "intact", "lines-pres", "partial", "lines-gone", "moved", "gone", "unknown"))
tot = Counter()
for (rnd, issue, mod), c in sorted(per_issue.items(), key=lambda kv: (kv[0][0], kv[0][1])):
    n = sum(c.values())
    tot.update(c)
    print("%-3s %-6d %-16s %6d %8d %10d %8d %9d %6d %6d %8d" % (
        rnd, issue, mod, n, c["intact"], c["lines-present"], c["partial"], c["lines-gone"],
        c["moved"], c["gone"], c["unknown-path"] + c["unparsed"] + c["no-evidence"]))
n = sum(tot.values())
print("%-3s %-6s %-16s %6d %8d %10d %8d %9d %6d %6d %8d" % (
    "ALL", 0, "", n, tot["intact"], tot["lines-present"], tot["partial"], tot["lines-gone"],
    tot["moved"], tot["gone"], tot["unknown-path"] + tot["unparsed"] + tot["no-evidence"]))
