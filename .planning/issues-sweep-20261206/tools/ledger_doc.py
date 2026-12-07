"""Render the disposition ledger markdown for the PR from the per-cluster ledgers.

Usage: python -I -X utf8 ledger_doc.py <triage.jsonl> <prior.json> <clusters_dir> <ledgers_dir> <out.md>
"""
import json
import os
import sys
from collections import Counter, defaultdict

tri_path, prior_path, cdir, ldir, out_path = sys.argv[1:6]
prior = json.load(open(prior_path, encoding="utf-8"))
rows = [json.loads(l) for l in open(tri_path, encoding="utf-8") if l.strip()]
index = json.load(open(os.path.join(cdir, "index.json"), encoding="utf-8"))
cluster_meta = {}
for i in index:
    c = json.load(open(os.path.join(cdir, "cluster_%s.json" % i["id"]), encoding="utf-8"))
    for r in c["findings"]:
        cluster_meta[r["fid"]] = {"cluster": i["id"], "wave": i["wave"], "issue": r["issue"],
                                  "sev": r["sev"], "title": r["title"], "loc": r["loc"]}
ledger = []
for fn in sorted(os.listdir(ldir)):
    if fn.endswith(".jsonl"):
        for ln in open(os.path.join(ldir, fn), encoding="utf-8"):
            if ln.strip():
                ledger.append(json.loads(ln))

# issue -> module name
issue_module = {}
for r in rows:
    issue_module.setdefault(r["issue"], r["module"])
issue_sev = defaultdict(Counter)
for r in rows:
    if r["fid"] in prior and prior[r["fid"]]["status"] != "pending":
        continue
    issue_sev[r["issue"]][r["sev"]] += 1

processed = defaultdict(Counter)
for d in ledger:
    processed[cluster_meta[d["fid"]]["issue"]][d["verdict"] + "/" + d["action"]] += 1

issues = sorted(set(issue_module) | set(processed))
lines = []
lines.append("# Issue sweep 2026-12-06 — disposition ledger")
lines.append("")
lines.append("Source: 34 open swarm-review umbrella issues (#1930–#1954, #2159–#2172) and")
lines.append("the three plain issues (#1682, #1751, #1800). Findings were triaged against")
lines.append("HEAD `e1808321`; the 65 findings already disposed by PR #2257 are out of scope.")
lines.append("")
lines.append("## Triage baseline")
lines.append("")
lines.append("| State of the cited code at HEAD | Findings |")
lines.append("|---|---|")
lines.append("| file byte-identical to the review base | 4,088 |")
lines.append("| file changed, cited lines still present | 1,114 |")
lines.append("| file changed, some cited lines gone | 127 |")
lines.append("| file changed, all cited lines gone | 62 |")
lines.append("| path could not be parsed / not in tree | 87 |")
lines.append("| **total** | **5,478** |")
lines.append("")
lines.append("## Per-issue status")
lines.append("")
lines.append("| issue | module | open findings (P2/P3) | processed | fixed | already fixed | deferred | remaining |")
lines.append("|---|---|---|---|---|---|---|---|")
tot = Counter()
for iss in issues:
    o = issue_sev[iss]
    p = processed[iss]
    fixed = p["confirmed/fixed"]
    already = p["already-fixed/none"] + p["intended/none"] + p["false-positive/none"]
    deferred = sum(v for k, v in p.items() if k.endswith("/deferred") or k.endswith("/cross-file"))
    done = sum(p.values())
    rem = sum(o.values()) - done
    tot["open"] += sum(o.values()); tot["done"] += done; tot["fixed"] += fixed
    tot["already"] += already; tot["deferred"] += deferred; tot["rem"] += rem
    lines.append("| #%d | %s | %d (%d/%d) | %d | %d | %d | %d | %d |" % (
        iss, issue_module.get(iss, "?"), sum(o.values()), o["P2"] + o["P1"], o["P3"],
        done, fixed, already, deferred, rem))
lines.append("| **total** | | **%d** | **%d** | **%d** | **%d** | **%d** | **%d** |" % (
    tot["open"], tot["done"], tot["fixed"], tot["already"], tot["deferred"], tot["rem"]))
lines.append("")
lines.append("`remaining` counts every finding not dispositioned in this PR; the issue stays")
lines.append("open with that count. The resumable work packets are the 311 file-disjoint")
lines.append("cluster briefs described in `STATE.md` of the sweep scratch directory.")
lines.append("")
lines.append("## Dispositions in this PR")
lines.append("")
lines.append("| finding | issue | severity | verdict | action | test | note |")
lines.append("|---|---|---|---|---|---|---|")
order = {"fixed": 0, "deferred": 1, "cross-file": 2}
for d in sorted(ledger, key=lambda d: (order.get(d["action"], 3), d["fid"])):
    m = cluster_meta[d["fid"]]
    note = d["note"].replace("|", "\\|")
    lines.append("| `%s` | #%d | %s | %s | %s | %s | %s |" % (
        d["fid"], m["issue"], m["sev"], d["verdict"], d["action"],
        ("`%s`" % d["test_case"]) if d.get("test_case") else "—", note))
lines.append("")
lines.append("## Plain issues")
lines.append("")
lines.append("- #1682 — verified fixed at HEAD: Windows (`ci.yml:526/540/569`) and macOS")
lines.append("  (`ci.yml:755/775/792`) configure with `ENABLE_TESTS=ON`, run the")
lines.append("  platform-sensitive ctest subset and an install + CLI `--help` smoke; a")
lines.append("  dispatch-only Windows test tier and the macOS opt-in lane exist.")
lines.append("- #1800 — every checklist item verified fixed at HEAD: BCT-14 (leak detection")
lines.append("  on, ODR off with a written reason), BCT-15 (#798 case has real assertions),")
lines.append("  BCT-18 (dead download code gone, SHA256, commit pin), BCT-19 (manifest after")
lines.append("  linuxdeploy + CI job), BCT-21 (tier 2 sets the strict SHA flag), UIR-11")
lines.append("  (RAII palette/font scopes, sizeHint-based scroll oracle, root-permission note).")
lines.append("- #1751 — sleep-then-assert sites 171 → 128 (scanner `--window 2`); the")
lines.append("  remaining sites need per-site judgement (survival / negative waits keep a")
lines.append("  bounded fixed window) and stay tracked on the issue.")
lines.append("")
open(out_path, "w", encoding="utf-8").write("\n".join(lines) + "\n")
print("wrote", out_path, len(lines), "lines;", tot["done"], "dispositions")
