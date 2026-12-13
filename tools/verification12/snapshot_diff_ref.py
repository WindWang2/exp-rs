#!/usr/bin/env python3
"""
snapshot_diff_ref.py — independent reference implementation of the drift
report defined in src/contracts/snapshot_diff.h.

Why this exists: src/contracts/snapshot_diff.cpp is *code I wrote*, so a test
that calls it and asserts against its own output proves nothing about whether
the classification rules are right. This reference is written from the
specification in the header (identity = (kind,id) for nodes, (kind,from,to)
for edges, operatorId for census entries; every non-identity member is
payload, flattened field-by-field), independently of the C++ control flow.
Agreement between the two is the evidence that the rules are implemented as
specified — and that agreement is no longer a hope: the regression suite
tests/test_buildci_swarm_w6b_06.cpp executes this script on synthetic drift
fixtures and pins its output byte-for-byte to the contract the C++
implementation is specified to produce, so the two cannot silently drift
apart again. (Pre-regression this file compared only the `origin` member,
missing every other semantic attribute the snapshots exist to gate.)

Also used to produce the attribution table for the PR body.
"""
from __future__ import annotations

import json
import sys

GRAPH_SCHEMA = "exp.contract.graph.v1"
CENSUS_SCHEMA = "exp.determinism_census.v1"

CHANGE_RANK = {"added": 0, "removed": 1, "changed": 2}


def _canonical(value):
    """Inline canonical JSON rendering, mirroring canonicalJsonInline() in the
    C++ implementation: compact separators, UTF-8 emitted directly. Arrays
    are ordered payloads and render as one value rather than pretending
    numeric positions are stable semantic field names."""
    return json.dumps(value, ensure_ascii=False, separators=(",", ":"))


def _s(obj, key):
    """Mirror stringOr(): a missing member (or non-object element) reads as
    ""; strings pass through; non-string payloads (e.g. a numeric attribute)
    render through the canonical writer so the report stays comparable
    across types."""
    if not isinstance(obj, dict) or key not in obj:
        return ""
    v = obj[key]
    if isinstance(v, str):
        return v
    return _canonical(v)


def _flatten(value, path, out):
    """Mirror flattenJsonValue(): non-empty objects recurse member by member
    in sorted-name order; arrays, scalars and empty objects render as one
    canonical inline value."""
    if isinstance(value, dict) and len(value) > 0:
        for name in sorted(value.keys()):
            _flatten(value[name], name if not path else path + "." + name, out)
        return
    out[path] = _canonical(value)


def _payload_fields(value, identity_members):
    """Mirror payloadFields(): identity members omitted, every other member
    flattened into field-path -> canonical rendering. Comparing only
    `origin` would miss every semantic attribute the snapshots exist to
    gate."""
    out = {}
    if not isinstance(value, dict):
        return out
    for name in sorted(value.keys()):
        if name in identity_members:
            continue
        _flatten(value[name], name, out)
    return out


def _index(elements, key_fn, kind_fn, id_fn, identity_members):
    """Mirror indexElements(): first occurrence wins, so a duplicate id
    cannot silently overwrite a real element (duplicate nodes are already
    a graph finding, reported elsewhere)."""
    out = {}
    for v in elements:
        key = key_fn(v)
        if key not in out:
            out[key] = (kind_fn(v), id_fn(v), _payload_fields(v, identity_members))
    return out


def _node_key(n):
    return (_s(n, "kind"), _s(n, "id"))


def _edge_key(e):
    return (_s(e, "kind"), _s(e, "from"), _s(e, "to"))


def _edge_id(e):
    return f"{_s(e, 'kind')} {_s(e, 'from')} -> {_s(e, 'to')}"


def _entry_key(e):
    return (_s(e, "operatorId"),)


def _diff_sets(rec, live, lines):
    """Mirror diffElementSets(). Iteration is sorted so the pre-sort line
    order is deterministic; the final ordering is pinned by the stable
    (change, kind, id) sort in diff()."""
    for key in sorted(rec.keys()):
        kind, rid, rec_fields = rec[key]
        cur = live.get(key)
        if cur is None:
            lines.append({"change": "removed", "kind": kind, "id": rid})
            continue
        live_fields = cur[2]
        for field in sorted(set(rec_fields) | set(live_fields)):
            before = rec_fields.get(field, "<absent>")
            after = live_fields.get(field, "<absent>")
            if before == after:
                continue
            lines.append({"change": "changed", "kind": kind, "id": rid,
                          "field": field, "before": before, "after": after})
    for key in sorted(live.keys()):
        if key not in rec:
            kind, rid, _fields = live[key]
            lines.append({"change": "added", "kind": kind, "id": rid})


def diff(recorded, live):
    """Return dict(schema, schemaMismatch, lines[]) — mirrors the C++ API."""
    rs, ls = _s(recorded, "schema"), _s(live, "schema")
    if not rs:
        raise ValueError("recorded document carries no `schema` member")
    if not ls:
        raise ValueError("live document carries no `schema` member")
    if rs != ls:
        return {"schema": rs, "schemaMismatch": True, "lines": []}

    lines = []
    if rs == GRAPH_SCHEMA:
        if not all(isinstance(recorded.get(k), list) for k in ("nodes", "edges")) or \
           not all(isinstance(live.get(k), list) for k in ("nodes", "edges")):
            raise ValueError(f"document does not match schema {rs}")
        node_identity = {"id", "kind"}
        _diff_sets(
            _index(recorded["nodes"], _node_key,
                   lambda n: _s(n, "kind"), lambda n: _s(n, "id"), node_identity),
            _index(live["nodes"], _node_key,
                   lambda n: _s(n, "kind"), lambda n: _s(n, "id"), node_identity),
            lines)
        edge_identity = {"kind", "from", "to"}
        _diff_sets(
            _index(recorded["edges"], _edge_key,
                   lambda e: "edge", _edge_id, edge_identity),
            _index(live["edges"], _edge_key,
                   lambda e: "edge", _edge_id, edge_identity),
            lines)
    elif rs == CENSUS_SCHEMA:
        if not isinstance(recorded.get("entries"), list) or \
           not isinstance(live.get("entries"), list):
            raise ValueError(f"document does not match schema {rs}")
        entry_identity = {"operatorId"}
        _diff_sets(
            _index(recorded["entries"], _entry_key,
                   lambda e: "entry", lambda e: _s(e, "operatorId"), entry_identity),
            _index(live["entries"], _entry_key,
                   lambda e: "entry", lambda e: _s(e, "operatorId"), entry_identity),
            lines)
    else:
        raise ValueError(f"unrecognized snapshot schema: {rs}")

    # Stable ordering by change class, then kind, then id — mirrors
    # sortLines() so the report does not depend on traversal order.
    lines.sort(key=lambda l: (CHANGE_RANK.get(l["change"], 9),
                              l.get("kind", ""), l.get("id", "")))
    return {"schema": rs, "schemaMismatch": False, "lines": lines}


def format_report(rep):
    """Mirror formatSnapshotDiff() byte for byte."""
    out = [f"snapshot schema: {rep['schema']}"]
    if rep["schemaMismatch"]:
        out.append("!! SCHEMA MISMATCH — the recorded and live documents do not")
        out.append("   describe the same contract surface. This is not a small")
        out.append("   drift; regenerate and review before proceeding.")
        return "\n".join(out)
    if not rep["lines"]:
        out.append("no element differences")
        return "\n".join(out)
    add = sum(1 for l in rep["lines"] if l["change"] == "added")
    rem = sum(1 for l in rep["lines"] if l["change"] == "removed")
    chg = sum(1 for l in rep["lines"] if l["change"] == "changed")
    out.append(f"differences: {len(rep['lines'])} (+{add} -{rem} ~{chg})")
    for l in rep["lines"]:
        if l["change"] == "added":
            out.append(f"  + {l['kind']} {l['id']}")
        elif l["change"] == "removed":
            out.append(f"  - {l['kind']} {l['id']}")
        else:
            out.append(f"  ~ {l['kind']} {l['id']} {l['field']}: "
                       f"`{l['before']}` -> `{l['after']}`")
    return "\n".join(out)


def main(argv):
    if len(argv) != 3:
        print("usage: snapshot_diff_ref.py <recorded.json> <live.json>")
        return 2
    with open(argv[1], encoding="utf-8") as f:
        recorded = json.load(f)
    with open(argv[2], encoding="utf-8") as f:
        live = json.load(f)
    rep = diff(recorded, live)
    print(format_report(rep))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
