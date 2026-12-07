"""Cut the open findings into file-disjoint work clusters, one brief per cluster.

Usage: python -I cluster.py <triage.jsonl> <prior.json> <outdir> <wave>:<cat>:<sev>:<target>[,<wave>...]

A file is OWNED by exactly one cluster: the one holding the findings whose
primary cited path is that file. Other clusters may only read it. Findings on
hub files (tests/CMakeLists.txt, root CMakeLists.txt, cmake/, .github/, ...) are
all routed to the cluster that owns that hub file.
"""
import json
import os
import re
import sys
from collections import Counter, defaultdict

tri_path, prior_path, outdir = sys.argv[1], sys.argv[2], sys.argv[3]
waves = []
for spec in sys.argv[4:]:
    w, cat, sev, target = spec.split(":")
    waves.append((w, set(cat.split("/")), set(sev.split("/")), int(target)))

rows = [json.loads(l) for l in open(tri_path, encoding="utf-8") if l.strip()]
prior = json.load(open(prior_path, encoding="utf-8"))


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


HUB = re.compile(r"^(tests/CMakeLists\.txt|CMakeLists\.txt|cmake/|\.github/|data/contracts/|"
                 r"scripts/|packaging/|packaging-|\.gitignore|\.gitattributes|CMakePresets\.json|"
                 r"vcpkg\.json|vcpkg-configuration\.json|cmake_templates/|mission-runtime-gate/|"
                 r"dist/|packaging/win|docs/|\.md$|.*\.md$)")
TESTFILE = re.compile(r"^(tests|benchmarks)/.*\.(cpp|h|hpp|py|ts|js)$")
SRC = re.compile(r"\.(cpp|cc|cxx|h|hpp|hxx|inl|py|ts|js|qml|ui|yml|yaml|json|txt|cmake|cmd|sh|ps1)$")


def cited(r):
    return [d for d in r["triage"]["refs"]]


def primary(r):
    for d in cited(r):
        if d["state"] != "unknown-path":
            return d["path"]
    return None


def dirkey(path):
    if path is None:
        return "zz-unparsed"
    if HUB.match(path):
        return "hub:" + path
    if path.startswith("tests/") or path.startswith("benchmarks/"):
        return path.rsplit("/", 1)[0]
    parts = path.split("/")
    return "/".join(parts[:3]) if len(parts) > 3 else "/".join(parts[:-1])


def bigrams(s):
    s = re.sub(r"[\s`*_，。、；:：()（）\[\]【】《》<>/\\'\"]+", "", s)
    return set(s[i:i + 2] for i in range(len(s) - 1))


all_clusters = []
for wname, cats, sevs, target in waves:
    sel = [r for r in rows if category(r) in cats and r["sev"] in sevs
           and not (r["fid"] in prior and prior[r["fid"]]["status"] != "pending")]
    groups = defaultdict(list)
    for r in sel:
        groups[dirkey(primary(r))].append(r)
    clusters = []
    cur, cur_key = [], None
    for key in sorted(groups, key=lambda k: (k.startswith("hub:"), k)):
        lst = sorted(groups[key], key=lambda r: (primary(r) or "", r["sev"], r["fid"]))
        i = 0
        while i < len(lst):
            take = min(len(lst) - i, target)
            chunk = lst[i:i + take]
            i += take
            # a hub or a huge directory group stands alone; small groups pack together
            if not key.startswith("hub:") and not key.startswith("tests/"):
                if cur and len(cur) + len(chunk) <= target and cur_key[:1] == key[:1]:
                    cur.extend(chunk)
                    continue
                if cur:
                    clusters.append(cur)
                cur, cur_key = list(chunk), key
                continue
            clusters.append(chunk)
    if cur:
        clusters.append(cur)
    for n, cl in enumerate(clusters, 1):
        mods = sorted(set(r["module"] for r in cl))
        cid = "%s-%02d" % (wname, n)
        all_clusters.append({"id": cid, "wave": wname, "cats": sorted(cats), "modules": mods,
                             "target": target, "findings": cl})

# ownership: file -> cluster with most primaries
owner_vote = defaultdict(Counter)
for c in all_clusters:
    for r in c["findings"]:
        p = primary(r)
        if p:
            owner_vote[p][c["id"]] += 1
owner = {p: v.most_common(1)[0][0] for p, v in owner_vote.items()}

os.makedirs(outdir, exist_ok=True)
index = []
by_id = {c["id"]: c for c in all_clusters}
for c in all_clusters:
    fid_rows = c["findings"]
    owned = sorted(set(primary(r) for r in fid_rows if primary(r)))
    related = Counter()
    for r in fid_rows:
        for d in cited(r):
            if d["state"] != "unknown-path" and d["path"] not in owned:
                related[d["path"]] += 1
    c["owned"] = owned
    c["related"] = [p for p, _ in related.most_common()]
    is_test_edit = all(p and TESTFILE.match(p) for p in owned) if owned else False
    c["edits_tests"] = is_test_edit
    mod = c["modules"][0] if len(c["modules"]) == 1 else "mixed"
    c["test_file"] = None if is_test_edit else "tests/test_%s_swarm_%s_%s.cpp" % (
        re.sub(r"[^a-z0-9]+", "", mod.lower()), c["wave"].lower(), c["id"].split("-")[1])

    # duplicate hints inside the cluster
    titles = [(r["fid"], bigrams(r["title"])) for r in fid_rows]
    dup = defaultdict(list)
    for i in range(len(titles)):
        for j in range(i + 1, len(titles)):
            a, b = titles[i][1], titles[j][1]
            if not a or not b:
                continue
            sim = len(a & b) / len(a | b)
            if sim >= 0.4:
                dup[titles[i][0]].append((titles[j][0], round(sim, 2)))
                dup[titles[j][0]].append((titles[i][0], round(sim, 2)))

    lines = ["# Cluster %s (wave %s, modules: %s)" % (c["id"], c["wave"], ", ".join(c["modules"])),
             "",
             "Findings: %d  (P1 %d / P2 %d / P3 %d)" % (
                 len(fid_rows), sum(r["sev"] == "P1" for r in fid_rows),
                 sum(r["sev"] == "P2" for r in fid_rows), sum(r["sev"] == "P3" for r in fid_rows)),
             "", "## Owned files (you may edit these, plus their same-basename headers)", ""]
    lines += ["- `%s`" % p for p in c["owned"]]
    lines += ["", "## Related files (READ-ONLY: owned by another cluster)", ""]
    lines += ["- `%s` (cited by %d)" % (p, n) for p, n in related.most_common(25)]
    if c["test_file"]:
        lines += ["", "## Regression test file you create: `%s`" % c["test_file"]]
    lines += ["", "## Findings", ""]
    for n, r in enumerate(fid_rows, 1):
        refs = cited(r)
        where = "; ".join("`%s`:%s%s" % (
            d["path"], d["state"],
            (" (head line ~%d)" % d["head_line"]) if d.get("head_line") else "") for d in refs)
        lines.append("### %d. `%s` [%s] (%s, issue #%d)" % (n, r["fid"], r["sev"], r["round"], r["issue"]))
        lines.append("- Title: %s" % r["title"])
        lines.append("- Cited location: %s" % r["loc"])
        lines.append("- Where it is now: %s" % where)
        if r.get("conf"):
            lines.append("- Reviewer confidence: %s" % r["conf"])
        if r.get("prov"):
            lines.append("- Provenance: %s" % r["prov"])
        lines.append("- Suggested fix: %s" % r["fix"])
        if r.get("detail"):
            lines.append("- Reviewer evidence (verbatim from the chunk report; line numbers are old):")
            lines.append("")
            lines.append("~~~~")
            lines.append(r["detail"])
            lines.append("~~~~")
        if r.get("chunk"):
            lines.append("- Evidence report: review/swarm-full-2026-11-10/reports/chunk_%03d.md (in the MAIN checkout %s, not this worktree)"
                         % (int(re.sub(r"\D", "", r["chunk"]) or 0), os.environ.get("EXP_RS_MAIN", "C:/Users/wangj.KEVIN/projects/exp-rs")))
        if dup.get(r["fid"]):
            lines.append("- Possibly the same defect as: %s" % ", ".join("`%s`" % d[0] for d in dup[r["fid"]]))
        lines.append("")
    with open(os.path.join(outdir, "brief_%s.md" % c["id"]), "w", encoding="utf-8") as fh:
        fh.write("\n".join(lines) + "\n")
    with open(os.path.join(outdir, "cluster_%s.json" % c["id"]), "w", encoding="utf-8") as fh:
        slim = {k: c[k] for k in ("id", "wave", "modules", "owned", "related", "test_file", "edits_tests")}
        slim["findings"] = [dict(r, triage=None) for r in fid_rows]
        json.dump(slim, fh, ensure_ascii=False, indent=1)
    index.append({"id": c["id"], "wave": c["wave"], "modules": c["modules"], "n": len(fid_rows),
                  "P2": sum(r["sev"] in ("P1", "P2") for r in fid_rows),
                  "P3": sum(r["sev"] == "P3" for r in fid_rows), "files": len(c["owned"]),
                  "test_file": c["test_file"], "edits_tests": c["edits_tests"]})

json.dump(index, open(os.path.join(outdir, "index.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=1)
for wname, cats, sevs, target in waves:
    sub = [i for i in index if i["wave"] == wname]
    print("wave %s: clusters=%d findings=%d (P1/P2=%d P3=%d) owned-files=%d" % (
        wname, len(sub), sum(i["n"] for i in sub), sum(i["P2"] for i in sub), sum(i["P3"] for i in sub),
        sum(i["files"] for i in sub)))
    sizes = Counter(i["n"] for i in sub)
    print("   sizes:", sorted(sizes.items()))
print("total clusters", len(index))
