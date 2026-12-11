"""Enrich R1 findings with the real fix suggestion (all.tsv) and the chunk-report evidence.

The module tables lost their fix column to a shell-expansion bug (`$6`), and
carry only a one-line title. The chunk reports hold 证据 / 问题 / 建议 per finding.

Usage: python -I enrich.py <findings.jsonl> <review_dir> <out.jsonl>
"""
import json
import os
import re
import sys
from collections import defaultdict

findings_path, review_dir, out_path = sys.argv[1], sys.argv[2], sys.argv[3]
rows = [json.loads(l) for l in open(findings_path, encoding="utf-8") if l.strip()]

# ---- all.tsv: real fix suggestions
alltsv = []
with open(os.path.join(review_dir, "p23_data", "all.tsv"), encoding="utf-8") as fh:
    for ln in fh:
        c = ln.rstrip("\n").split("\t")
        if len(c) >= 6:
            alltsv.append(c)
by_key = defaultdict(list)
for c in alltsv:
    by_key[(c[0], c[1].strip(), c[2].strip())].append(c)


def bigrams(s):
    s = re.sub(r"[\s`*_，。、；:：()（）\[\]【】《》<>/\\'\"]+", "", s)
    return set(s[i:i + 2] for i in range(len(s) - 1))


def norm_path(p):
    p = p.strip().strip("`")
    return p


PATH_RE = re.compile(r"((?:[A-Za-z0-9_.\-@+]+/)*[A-Za-z0-9_.\-@+]+\.[A-Za-z0-9]{1,6})[:：]\s*(\d+)(?:\s*[-–~]\s*(\d+))?")


def first_path_line(loc):
    m = PATH_RE.search(loc)
    if not m:
        return None, None, None
    return m.group(1), int(m.group(2)), int(m.group(3)) if m.group(3) else int(m.group(2))


# ---- chunk reports
ITEM_RE = re.compile(r"^### (\S+) \[(P\d)\]\[([^\]]*)\] (.*)$")
items_by_chunk = defaultdict(list)
reports = os.path.join(review_dir, "reports")
for fn in os.listdir(reports):
    m = re.match(r"chunk_(\d+)\.md$", fn)
    if not m:
        continue
    text = open(os.path.join(reports, fn), encoding="utf-8").read()
    cur = None
    for ln in text.split("\n"):
        hm = ITEM_RE.match(ln)
        if hm:
            cur = {"id": hm.group(1), "sev": hm.group(2), "kind": hm.group(3), "head": hm.group(4),
                   "lines": []}
            items_by_chunk["C%03d" % int(m.group(1))].append(cur)
            items_by_chunk["%03d" % int(m.group(1))].append(cur)
        elif cur is not None:
            if ln.startswith("## ") or ln.startswith("# "):
                cur = None
            elif ln.startswith("- ") or cur["lines"]:
                cur["lines"].append(ln)
for lst in items_by_chunk.values():
    for it in lst:
        body = "\n".join(it["lines"]).strip()
        it["text"] = "### %s [%s][%s] %s\n%s" % (it["id"], it["sev"], it["kind"], it["head"], body)
        p, a, b = first_path_line(it["head"])
        it["path"], it["a"], it["b"] = p, a, b
        it["big"] = bigrams(it["head"] + " " + body[:400])
print("chunk items:", len(items_by_chunk.get("C001", [])) and sum(len(v) for k, v in items_by_chunk.items() if k.startswith("C")),
      "chunks:", sum(1 for k in items_by_chunk if k.startswith("C")))


def chunk_key(c):
    c = c.strip()
    m = re.match(r"[Cc](\d+)", c)
    if m:
        return "C%03d" % int(m.group(1))
    m = re.match(r"chunk_(\d+)", c)
    if m:
        return "C%03d" % int(m.group(1))
    if c.isdigit():
        return "C%03d" % int(c)
    return c


n_fix = n_detail = 0
for r in rows:
    if r["round"] != "R1":
        continue
    # real fix suggestion
    for c in by_key.get((r["sev"], r["chunk"], r["loc"]), []):
        if c[3] == r["title"]:
            r["fix"] = c[5]
            n_fix += 1
            break
    # chunk evidence
    ck = chunk_key(r["chunk"])
    p, a, b = first_path_line(r["loc"])
    tb = bigrams(r["title"])
    best, best_score = None, -1.0
    for it in items_by_chunk.get(ck, []):
        if it["sev"] != r["sev"]:
            continue
        score = 0.0
        if p and it["path"] == p:
            score += 1.0
            if a is not None and it["a"] is not None and not (b < it["a"] or a > it["b"]):
                score += 1.0
        if tb and it["big"]:
            score += 1.5 * len(tb & it["big"]) / len(tb | it["big"])
        if score > best_score:
            best, best_score = it, score
    if best is not None and best_score >= 1.2:
        r["detail"] = best["text"][:2200]
        r["evidence_id"] = best["id"]
        n_detail += 1

print("R1 rows %d: real fix %d, chunk detail %d" % (sum(r["round"] == "R1" for r in rows), n_fix, n_detail))
with open(out_path, "w", encoding="utf-8") as out:
    for r in rows:
        out.write(json.dumps(r, ensure_ascii=False) + "\n")
