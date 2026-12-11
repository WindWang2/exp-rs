"""Normalize both swarm-review rounds into one JSONL stream.

R1 = 2026-11-11 round (local review/swarm-full-2026-11-10/p23_modules/*.md tables)
R2 = 2026-11-23 round (14 umbrella gists downloaded as markdown)

Usage: python -I normalize.py <r23_dir> <r1_modules_dir> <out.jsonl>
"""
import json
import os
import re
import sys

r23_dir, r1_dir, out_path = sys.argv[1], sys.argv[2], sys.argv[3]

# R2: module -> issue number
R2 = {
    "operators": 2159, "processing": 2160, "analysis": 2161, "geospatial": 2162,
    "agent": 2163, "app": 2164, "data": 2165, "experiment": 2166, "sdk": 2167,
    "workflow": 2168, "longtail": 2169, "tests": 2170, "build-ci": 2171, "vendored": 2172,
}

# R1: module file stem -> issue number (only the umbrellas still open)
R1 = {
    "_longtail": 1930, "agent": 1931, "analysis": 1933, "app": 1934, "build-ci-tests": 1935,
    "cli": 1936, "core": 1937, "data": 1938, "experiment": 1940, "geospatial": 1941,
    "gui": 1942, "operators": 1944, "plugins": 1945, "processing": 1946, "python": 1947,
    "scripts": 1951, "sdk": 1952, "tests": 1954,
}

rows = []

find_re = re.compile(r"^### (F-[A-Z]+-\S+) · (.*)$")
for mod, issue in R2.items():
    path = os.path.join(r23_dir, mod + ".md")
    with open(path, encoding="utf-8") as fh:
        text = fh.read().replace("\r\n", "\n")
    blocks = re.split(r"^### ", text, flags=re.M)[1:]
    n = 0
    for blk in blocks:
        lines = blk.split("\n")
        head = lines[0]
        m = find_re.match("### " + head)
        if not m:
            raise SystemExit("unparsed R2 head in %s: %r" % (mod, head[:120]))
        fid, title = m.group(1), m.group(2).strip()
        sev = loc = fix = conf = ""
        for ln in lines[1:]:
            if ln.startswith("## "):
                break
            if ln.startswith("- 严重度:"):
                mm = re.match(r"- 严重度: `?(P\d)`?；置信: `?(\w+)`?", ln)
                sev, conf = mm.group(1), mm.group(2)
            elif ln.startswith("- 位置:"):
                loc = ln[len("- 位置:"):].strip()
            elif ln.startswith("- 修复建议:"):
                fix = ln[len("- 修复建议:"):].strip()
        n += 1
        rows.append({
            "round": "R2", "issue": issue, "module": mod, "fid": fid, "sev": sev,
            "conf": conf, "loc": loc, "title": title, "fix": fix,
        })
    print("R2 %-12s issue=%d findings=%d" % (mod, issue, n))

cell_re = re.compile(r"\s*\|\s*")
for stem, issue in R1.items():
    path = os.path.join(r1_dir, stem + ".md")
    with open(path, encoding="utf-8") as fh:
        text = fh.read().replace("\r\n", "\n")
    counters = {}
    n = 0
    for ln in text.split("\n"):
        if not ln.startswith("| ") or ln.startswith("| # |") or ln.startswith("|---"):
            continue
        cells = [c.strip() for c in re.split(r"(?<!\\)\|", ln)[1:-1]]
        if len(cells) < 7:
            raise SystemExit("R1 %s bad row (%d cells): %r" % (stem, len(cells), ln[:160]))
        num, sev, loc, title, prov, fix, chunk = cells[:7]
        loc = loc.strip("`")
        counters[sev] = counters.get(sev, 0) + 1
        fid = "R1-%s-%s-%02d" % (stem, sev, counters[sev])
        n += 1
        rows.append({
            "round": "R1", "issue": issue, "module": stem, "fid": fid, "sev": sev,
            "conf": "", "loc": loc, "title": title, "prov": prov, "fix": fix, "chunk": chunk,
        })
    print("R1 %-16s issue=%d findings=%d" % (stem, issue, n))

with open(out_path, "w", encoding="utf-8") as out:
    for r in rows:
        out.write(json.dumps(r, ensure_ascii=False) + "\n")
print("total", len(rows))
