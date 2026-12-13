import json
from pathlib import Path

SCRATCH = Path(__file__).resolve().parent
INPUT = SCRATCH / 'issue_snapshot_t0.json'
OUTPUT = SCRATCH / 'odd_issues_full.md'

with open(INPUT, encoding='utf-8') as f:
    issues = json.load(f)

odd_issues = [i for i in issues if i.get('number', 0) % 2 == 1]
odd_issues = sorted(odd_issues, key=lambda x: x.get('number', 0))

with open(OUTPUT, 'w', encoding='utf-8') as out:
    out.write(f"# AGY-1 Snapshot T0 Odd Issues ({len(odd_issues)} issues)\n\n")
    for i in odd_issues:
        out.write(f"## Issue #{i.get('number', '')}: {i.get('title', '')}\n")
        out.write(f"- URL: {i.get('url', '')}\n")
        out.write(f"- Labels: {', '.join([l.get('name', '') for l in i.get('labels', [])])}\n\n")
        out.write("### Body:\n```\n")
        out.write(i.get('body') or '')
        out.write("\n```\n\n---\n\n")

print(f"Wrote {len(odd_issues)} issues to {OUTPUT}")
