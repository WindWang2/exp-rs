"""Summaries + prior dispositions.

Usage: python -I summarize.py <triage.jsonl> <baseline.md> <prior_out.json>
"""
import json
import re
import sys
from collections import Counter, defaultdict

tri_path, baseline_path, prior_out = sys.argv[1], sys.argv[2], sys.argv[3]
rows = [json.loads(l) for l in open(tri_path, encoding="utf-8") if l.strip()]

# ---- prior dispositions from .planning/foundation-hardening-202612/BASELINE.md section 2
prior = {}
sec = None
for ln in open(baseline_path, encoding="utf-8"):
    if ln.startswith("## "):
        sec = ln
    if sec and sec.startswith("## 2.") and ln.startswith("| F-"):
        cells = [c.strip() for c in ln.strip().strip("|").split("|")]
        prior[cells[0]] = {"status": cells[-1], "module": cells[1], "issue": cells[2]}
json.dump(prior, open(prior_out, "w", encoding="utf-8"), ensure_ascii=False, indent=0)
print("prior dispositions:", Counter(v["status"] for v in prior.values()))


def category(r):
    if r["module"] == "tests":
        return "tests"
    if r["module"] in ("core", "gui"):
        return "qgis"
    if r["module"] == "vendored":
        return "vendored"
    if r["module"] in ("build-ci", "build-ci-tests"):
        return "build-ci"
    return "self"


cat = Counter()
catsev = Counter()
for r in rows:
    c = category(r)
    r["cat"] = c
    p = prior.get(r["fid"])
    if p and p["status"] != "pending":
        r["prior"] = p["status"]
        continue
    cat[c] += 1
    catsev[(c, r["sev"])] += 1
print("open (not previously disposed) by category:")
for c, n in cat.most_common():
    print("  %-10s %5d   P2=%d P3=%d %s" % (c, n, catsev[(c, "P2")], catsev[(c, "P3")],
          " ".join("%s=%d" % kv for kv in catsev.items() if kv[0] == c and kv[1] not in ("P2", "P3"))))

modsev = Counter()
for r in rows:
    if r.get("prior"):
        continue
    modsev[(r["cat"], r["module"], r["sev"])] += 1
print("\nby category/module/severity (open):")
for (c, m, s), n in sorted(modsev.items()):
    print("  %-10s %-16s %s %4d" % (c, m, s, n))

# first cited existing path distribution
paths = Counter()
for r in rows:
    if r.get("prior") or r["cat"] == "tests":
        continue
    refs = [d for d in r["triage"]["refs"] if d["state"] != "unknown-path"]
    if refs:
        paths[refs[0]["path"]] += 1
print("\ndistinct primary files (non-test, open):", len(paths))
for p, n in paths.most_common(25):
    print("  %3d %s" % (n, p))
