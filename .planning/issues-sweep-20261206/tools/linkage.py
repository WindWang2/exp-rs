"""Cluster linkage report: which findings cite files owned by more than one cluster of a wave.

Usage: python -I linkage.py <triage.jsonl> <clusters_dir> <wave>
"""
import json
import os
import sys
from collections import Counter, defaultdict

tri_path, cdir, wave = sys.argv[1], sys.argv[2], sys.argv[3]
refs = {}
for l in open(tri_path, encoding="utf-8"):
    r = json.loads(l)
    refs[r["fid"]] = [d["path"] for d in r["triage"]["refs"] if d["state"] != "unknown-path"]

idx = json.load(open(os.path.join(cdir, "index.json"), encoding="utf-8"))
owner = {}
clusters = {}
for i in idx:
    if i["wave"] != wave:
        continue
    c = json.load(open(os.path.join(cdir, "cluster_%s.json" % i["id"]), encoding="utf-8"))
    clusters[i["id"]] = c
    for p in c["owned"]:
        owner[p] = i["id"]

par = {cid: cid for cid in clusters}


def find(x):
    while par[x] != x:
        par[x] = par[par[x]]
        x = par[x]
    return x


multi = []
for cid, c in clusters.items():
    for r in c["findings"]:
        others = set(owner[p] for p in refs.get(r["fid"], []) if p in owner)
        others.discard(cid)
        if others:
            multi.append((cid, r["fid"], sorted(others)))
            for o in others:
                par[find(o)] = find(cid)
comp = defaultdict(list)
for cid in clusters:
    comp[find(cid)].append(cid)
sizes = Counter(len(v) for v in comp.values())
print("wave %s: clusters=%d findings citing another cluster's file=%d" % (wave, len(clusters), len(multi)))
print("component sizes:", sorted(sizes.items()))
hubc = Counter()
for cid, fid, others in multi:
    hubc[tuple(others)] += 1
for o, n in hubc.most_common(12):
    print("  %3d findings reach cluster(s) %s" % (n, list(o)))
