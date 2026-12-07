"""Validate and merge per-cluster ledgers.

Usage: python -I -X utf8 ledgers.py <ledgers_dir> <clusters_dir> <out.jsonl> [wave ...]
"""
import json
import os
import re
import sys
from collections import Counter, defaultdict

ldir, cdir, out_path = sys.argv[1], sys.argv[2], sys.argv[3]
waves = set(sys.argv[4:])

index = json.load(open(os.path.join(cdir, "index.json"), encoding="utf-8"))
expected = {}
for i in index:
    if waves and i["wave"] not in waves:
        continue
    c = json.load(open(os.path.join(cdir, "cluster_%s.json" % i["id"]), encoding="utf-8"))
    for r in c["findings"]:
        expected[r["fid"]] = i["id"]

rows = []
bad = []
seen = Counter()
for fn in sorted(os.listdir(ldir)):
    if not fn.endswith(".jsonl"):
        continue
    for n, ln in enumerate(open(os.path.join(ldir, fn), encoding="utf-8"), 1):
        ln = ln.strip()
        if not ln:
            continue
        try:
            # tolerate a trailing comma / smart quotes only by failing loudly otherwise
            d = json.loads(ln)
        except ValueError as e:
            bad.append((fn, n, str(e)[:80], ln[:100]))
            continue
        fid = d.get("fid")
        if fid not in expected:
            bad.append((fn, n, "unknown fid", fid))
            continue
        seen[fid] += 1
        d["cluster"] = expected[fid]
        rows.append(d)

print("ledgers: %d files, %d valid lines, %d bad lines" % (
    len([f for f in os.listdir(ldir) if f.endswith(".jsonl")]), len(rows), len(bad)))
for b in bad[:25]:
    print("  BAD", b)
dups = [f for f, n in seen.items() if n > 1]
if dups:
    print("duplicate fid lines:", len(dups), dups[:10])
missing = [f for f in expected if f not in seen]
print("expected %d findings in waves %s; covered %d; missing %d" % (
    len(expected), sorted(waves), len(seen), len(missing)))

per = defaultdict(Counter)
for d in rows:
    per[d["cluster"]]["%s/%s" % (d["verdict"], d["action"])] += 1
tot = Counter()
for cid in sorted(per, key=lambda x: (x.split("-")[0], int(x.split("-")[1]))):
    c = per[cid]
    tot.update(c)
    print("%-6s n=%-3d %s" % (cid, sum(c.values()), "  ".join("%s=%d" % kv for kv in sorted(c.items()))))
print("TOTAL", sum(tot.values()))
for k, v in sorted(tot.items(), key=lambda kv: -kv[1]):
    print("   %-28s %d" % (k, v))
mt = Counter(d.get("model_test") for d in rows if d.get("test_case"))
print("model tests:", mt.most_common(40))

with open(out_path, "w", encoding="utf-8") as out:
    for d in rows:
        out.write(json.dumps(d, ensure_ascii=False) + "\n")
