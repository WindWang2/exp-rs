#!/usr/bin/env python3
"""Apply authored enrichment JSON files to capability sidecars.

Merges authoring/c*.json into data/processing/algorithm_meta/capability/rs-*.json:
  - prerequisites/limitations: APPEND entries not already present (derived
    descriptor entries stay first; gen-meta merges authored after derived).
  - applicability/teaching_use: set only when currently empty.
Never touches derived keys. Run BEFORE `capability_knowledge_tool gen-meta`
so the tool's canonical re-render normalizes formatting.
"""
import glob, json, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CAP = ROOT / "data" / "processing" / "algorithm_meta" / "capability"
AUTH = ("prerequisites", "limitations")

def fname(oid):
    return oid.replace(":", "-").replace("_", "-") + ".json"

applied = 0
patterns = sys.argv[1:] or ["c*.json"]
files = sorted(set(f for p in patterns for f in glob.glob(str(ROOT / ".planning" / "processing-meta-r4" / "authoring" / p))))
pending = {}
conflicts = []
for path in files:
    with open(path, encoding="utf-8") as source:
        authored = json.load(source)
    for oid, entries in authored.items():
        fp = CAP / fname(oid)
        if fp not in pending:
            with open(fp, encoding="utf-8") as target:
                pending[fp] = json.load(target)
        doc = pending[fp]
        cap = doc["capability"]
        for key, value in entries.items():
            if key in AUTH:
                cur = cap.setdefault(key, [])
                for item in value:
                    if item not in cur:
                        cur.append(item)
            else:
                if cap.get(key):
                    conflicts.append(f"{oid}.{key}")
                else:
                    cap[key] = value
if conflicts:
    print("refusing to overwrite non-empty authored keys: " + ", ".join(sorted(conflicts)), file=sys.stderr)
    sys.exit(1)
for fp, doc in pending.items():
    with open(fp, "w", encoding="utf-8") as target:
        json.dump(doc, target, ensure_ascii=False, indent=2)
        target.write("\n")
    applied += 1
print("applied to", applied, "sidecars (raw JSON; run capability_knowledge_tool gen-meta to normalize)")
