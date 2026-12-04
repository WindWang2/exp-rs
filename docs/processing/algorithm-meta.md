# Algorithm meta sidecars — layout, coverage and validation (track 02, WP E)

`data/processing/algorithm_meta/` holds three distinct layers with different
owners and different guards. This document is the map.

## Layer 1 — top-level descriptor sidecars (`*.json`, generated)

Generated artifacts (#707): every field is authored in code on the
operator's `metadata()` and exported with
`sicnu_geo_rs_cli --export-catalog data/processing/algorithm_meta`.
`tests/test_algorithm_meta_drift.cpp` pins this directory to the exact
descriptor-generated set (59 files today): exact bidirectional membership,
byte-for-byte reproducibility, and every id resolving through
`AtomicAlgorithmRegistry` / `RSOperatorRegistry` adapters. **Do not
hand-edit or add files here.**

## Layer 2 — `capability/` (rs: capability catalog)

One richer sidecar per registered `rs:` operator plus the relation graph
(`capability_relations.json`); schema, query API and budgets in
`src/agent/harness/capability_catalog.h`, pinned by its own guard test to
the live registry.

## Layer 3 — `toolbox/` (toolbox_manifest coverage — this track)

`toolbox_manifest.json` (`data/processing/toolbox_manifest.json`,
READ-ONLY denominator) declares the toolbox surface: 42 required ids across
the five categories plus a `handcrafted_required` list (18 ids, 10 of them
inside categories, 8 only there) → **50 unique ids**, none of which are in
the descriptor catalog of layer 1 (they are `gdal_tools:*` / `otb_tools:*` /
`qgis_algorithms:*` provider algorithms).

`data/processing/algorithm_meta/toolbox/*.json` holds one sidecar per unique
manifest id, named by the `AlgorithmMetaStore::idToFileName` rule
(`:` and `_` → `-`). Fields follow the `algorithm_meta_store` parsing rules
(`src/processing/framework/algorithm_meta_store.{h,cpp}`):

```jsonc
{
  "id": "gdal_tools:gdal_calc",   // required, non-empty
  "task": "raster-algebra",        // task family
  "input": "raster",               // primary input contract
  "output": "raster",              // primary output contract
  "gpu": false,                    // GPU preferred/required
  "notes": "selection guidance",   // agent-facing guidance
  "tags": ["calc", "algebra"],
  "authoring": "handcrafted"       // track-02 marker: present iff the id is
                                   // in manifest handcrafted_required
}
```

All 50 sidecars carry their parameter definitions from the in-repo provider
sources (`src/processing/providers/{gdal_tools,otb_tools,qgis_algorithms}/algorithms/`),
so no sidecar carries the `"coverage": "partial"` marker (that marker is the
declared, validated way to flag an algorithm whose parameter definition
could not be located in-repo).

## Gates

| Gate | Command | Expected |
| --- | --- | --- |
| coverage | `python3 scripts/algorithm_meta/coverage.py --root . --json` | `"missing": []`, exit 0 |
| schema + handcrafted | `python3 scripts/algorithm_meta/validate.py --root . --require-handcrafted` | exit 0 |
| C++ suite | `ctest -R test_algorithm_meta_coverage -j1` | 100% passed |

The scripts use the Python standard library only. Coverage matches manifest
ids against sidecars in all three layers (id field or canonical filename);
validation enforces the store's field rules plus the two marker-field
invariants (`authoring` only ever `"handcrafted"`, `coverage` only ever
`"partial"`).

The C++ suite (`tests/processing/test_algorithm_meta_coverage.cpp`) pins the
same facts from inside the build: manifest ids ↔ sidecar files bidirectionally,
marker discipline, and that the layer-1 descriptor set stays untouched
(the drift test remains the authority there; this test only asserts the
count it already pins, as a tripwire).
