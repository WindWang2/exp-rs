"""Generate one status comment per open umbrella issue from the sweep ledger.

Usage: python -I -X utf8 issue_comments.py <triage.jsonl> <prior.json> <clusters_dir> <ledgers_dir> <outdir>
Writes <outdir>/issue_<n>.md for every umbrella issue.
"""
import json
import os
import sys
from collections import Counter, defaultdict

tri_path, prior_path, cdir, ldir, outdir = sys.argv[1:6]
prior = json.load(open(prior_path, encoding="utf-8"))
rows = [json.loads(l) for l in open(tri_path, encoding="utf-8") if l.strip()]
index = json.load(open(os.path.join(cdir, "index.json"), encoding="utf-8"))
meta = {}
for i in index:
    c = json.load(open(os.path.join(cdir, "cluster_%s.json" % i["id"]), encoding="utf-8"))
    for r in c["findings"]:
        meta[r["fid"]] = {"issue": r["issue"], "sev": r["sev"]}
ledger = []
for fn in sorted(os.listdir(ldir)):
    if fn.endswith(".jsonl"):
        for ln in open(os.path.join(ldir, fn), encoding="utf-8"):
            if ln.strip():
                ledger.append(json.loads(ln))

issue_module = {}
open_sev = defaultdict(Counter)
for r in rows:
    issue_module.setdefault(r["issue"], r["module"])
    if r["fid"] in prior and prior[r["fid"]]["status"] != "pending":
        continue
    open_sev[r["issue"]][r["sev"]] += 1
done = defaultdict(list)
for d in ledger:
    done[meta[d["fid"]]["issue"]].append(d)

os.makedirs(outdir, exist_ok=True)
for iss in sorted(open_sev):
    o = open_sev[iss]
    ds = done.get(iss, [])
    fixed = [d for d in ds if d["action"] == "fixed"]
    already = [d for d in ds if d["verdict"] == "already-fixed"]
    deferred = [d for d in ds if d["action"] in ("deferred", "cross-file")]
    rest = sum(o.values()) - len(ds)
    lines = []
    lines.append("**2026-12-06 处置进度**（PR #2261，草稿）")
    lines.append("")
    lines.append("- 本 issue 队列：**%d** 条（P2 %d / P3 %d）。" % (
        sum(o.values()), o["P2"] + o["P1"], o["P3"]))
    if ds:
        lines.append("- 本轮已处置 **%d** 条：fixed **%d**、already-fixed **%d**、deferred **%d**。"
                     % (len(ds), len(fixed), len(already), len(deferred)))
        for d in ds:
            note = d["note"].replace(chr(10), " ")
            note = note[:170] + ("…" if len(note) > 170 else "")
            if d["action"] == "fixed":
                lines.append("  - `%s` fixed%s：%s" % (
                    d["fid"], "（`%s`）" % d["test_case"] if d.get("test_case") else "", note))
            elif d["verdict"] == "already-fixed":
                lines.append("  - `%s` already-fixed：%s" % (d["fid"], note))
            else:
                lines.append("  - `%s` deferred：%s" % (d["fid"], note))
    else:
        lines.append("- 本轮未处置本 issue 的发现（队列按 P2 优先推进）。")
    lines.append("- 剩余 **%d** 条仍待处置，issue 保持开放。" % rest)
    lines.append("- 处置台账与续跑入口：PR #2261 的 "
                 "`.planning/issues-sweep-20261206/LEDGER.md`（逐条判定 + 311 个文件不相交工作包）。")
    with open(os.path.join(outdir, "issue_%d.md" % iss), "w", encoding="utf-8") as fh:
        fh.write("\n".join(lines) + "\n")
print("wrote comments for", len(open_sev), "issues")
