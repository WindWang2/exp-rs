# JSON I/O boundaries — parsing discipline for `sicnu`

Track: `foundation-jsonio-defense-in-depth-202612` · issue [#2862](https://github.com/WindWang2/exp-rs/issues/2862) · baseline `8de0c23f4`

Every JSON document that enters this process through a parser is a potential
recursion bomb. jsoncpp recurses on nesting; a document nested past the
parser's stack limit can exhaust the thread stack, and jsoncpp signals an
exceeded limit by **throwing** (`Json::Exception`) — not by returning false.
jsoncpp's stack overflow is not a catchable exception and terminates the
process, and its *default* stack limit is version-dependent (1000 on
1.9.5/1.9.6, 256 on 1.9.8), so an unpinned builder is unbounded in effect.

## The shared helper

`src/agent/harness/jsonio.h` (header-only, no Qt, no extra link edge) is the
one deep seam for bounded parsing:

- `sicnu::jsonio::parseBounded(bytes, out, &error, stackLimit = 128, maxBytes = 256 * 1024)`
  — byte-bound first, then `collectComments=false` + pinned `stackLimit`,
  parse and `std::exception` both caught into a typed `false` + `error`.
- `sicnu::jsonio::readFileBounded(path, out, &error, maxBytes = 256 * 1024)`
  — missing / unreadable / oversized files are typed failures; the read cap
  is what makes the parse cap meaningful for on-disk input.
- `copyString/copyInt/copyBool/copyDouble`, `stringOr/intOr/boolOr/doubleOr`
  — typed extraction that never throws on missing or wrong-typed values.

A site may keep its own `Json::CharReaderBuilder` **only** when it pins
`builder["stackLimit"]` and needs strictness options `parseBounded` cannot
replicate (`failIfExtra`, `rejectDupKeys`, `allowComments=false`, a locale
pin). Everything else routes through the helper.

## Trust levels and the decision rule

| Trust | Inputs | Required handling |
| --- | --- | --- |
| **Untrusted** | network payloads, user-typed documents, IPC frames, plugin-provided files, files written by external processes, model-controlled strings | migrate to `parseBounded`; failure is a typed error, never a throw or a crash |
| **Semi-trusted** | on-disk state/journal/manifest/sidecar files the process wrote (disk damage, hand edits, cross-version drift) | same as untrusted |
| **Trusted** | strings this process just serialized (`QJsonDocument::toJson` re-reads, canonical re-parses) | at minimum pin `builder["stackLimit"] = 128`; catch only if the boundary must stay typed |

Byte caps: 256 KiB default; 1 MiB for metadata/glossary/sidecar/registry
documents whose committed corpora reach ~100–500 KB; 16 MiB for parameter-grade
payloads, pack/index documents and any document that scales with user data;
256 MiB for `agentbench` traces only (the parser's 100000-step budget has no
per-step size bound — a tighter cap would re-class budget-scale documents as
malformed before the typed budget check, DECISIONS D-013/D-017). Any cap
larger than the default needs a recorded justification and a measured
legitimate-load size.

**A migrated site's byte cap is never stricter than the bound the code
already enforced.** Before choosing a cap, read what master did on that path
(a read cap, a size check, a framing quota — or nothing):

- an input a framing layer already admits against a negotiated cap gets *no*
  decoder cap — the negotiated cap is the bound, and a decoder cap below it
  refuses legal traffic;
- a cap master enforced is kept at master's value;
- where master had none and the document scales with user data (stored
  descriptors, state/passport files, generated snapshots, pasted operator
  params), take the parameter-grade class (16 MiB) — a too-small cap is a
  silent data-loading failure, not a defense.

Protocol-facing decoders: `ipc_envelope` carries no byte cap at all — the
framing layer admits each payload against the negotiated per-direction cap
(`IpcFrameLimits`, read and write side); an earlier 1 MiB decoder cap refused
the ~1 MiB plugin response that `test_plugin_host_process` "protocol 1.2
directional caps" sends under a 4 MiB quota. `worker_protocol` frames have no
framing bound upstream, so the decoder is the only byte bound and sits at the
repo's frame hard ceiling (`kMaxFrameBytes`, 32 MiB — a value mirror of
`IpcFrameLimits::maxFrameBytes`, because the runtime layer does not include the
sdk header; raise both together if the ceiling ever changes). On-disk reads
that may hold non-ASCII user paths must open through
`sicnu::portable::pathFromUtf8` (jsonio.h's `readFileBounded` opens the narrow
string path, which does not resolve wide paths on Windows).

## Adding or changing a parse site

1. Classify the input by the table above (trace one or two callers; write the
   classification into the review note).
2. If the site can use `parseBounded`: replace the builder + parse block,
   keep the site's existing error contract (return value, typed error, or
   fallback) and its existing pin depth if one existed.
3. If the site must keep its own builder: pin `stackLimit` explicitly (never
   inherit jsoncpp defaults), add a byte cap on the read, and keep the catch.
4. Add the two per-site cases (equivalence against the committed corpus or
   round-trip, and a depth-bomb typed rejection) to the module's
   `tests/test_<module>_jsonio_sites.cpp`; register in `tests/CMakeLists.txt`.
5. Run the scanner (below) — the site must not appear.

## Scanner

`scripts/dev/scan_json_reader_sites.py` walks `--root` (default `src`),
strips comments and neutralizes `/` inside string literals, and reports every
`Json::CharReaderBuilder` construction whose region (up to the next
construction, capped at 60 lines) lacks a `stackLimit` assignment.

```
python scripts/dev/scan_json_reader_sites.py --root src            # strict
python scripts/dev/scan_json_reader_sites.py --root src --exclude-owned-by-open-prs
```

Exit code 1 while any unbounded site remains. `--exclude-owned-by-open-prs`
skips the files owned by open PRs at the baseline snapshot and counts them
separately (`excluded_unbounded_sites=`); remove an entry from the
`OPEN_PR_OWNED` set in the script as each PR lands and bounds its files.

## Post-merge recheck list (33 files owned by open PRs at baseline 2026-12-25)

The following CharReaderBuilder-bearing files were being modified by open PRs
(#2863 #2864 #2866 #2867 #2868 #2869 #2870 #2871) and were **out of scope** for
the #2862 track. After those PRs merge, each must satisfy this document:
`stackLimit` pinned (or `parseBounded`), byte caps on reads, typed failures —
then delete its entry from the scanner's `OPEN_PR_OWNED` set.

`src/agent/data_platform_tools.cpp` · `src/agent/harness/jsonio.h` ·
`src/agent/spatial_tools/governance_tools.cpp` · `src/app/diagnostics_bundle.cpp` ·
`src/app/session/autosave_store.cpp` · `src/app/session/crash_record.cpp` ·
`src/app/session/recent_projects.cpp` · `src/app/session/safe_mode.cpp` ·
`src/app/shell/rs_job_panel.cpp` · `src/app/shell/schema_form_builder.cpp` ·
`src/cli/cli_batch_runner.cpp` · `src/cli/cli_commands.cpp` ·
`src/cli/cli_project_ops.cpp` · `src/geospatial/fabric/catalog_service.cpp` ·
`src/geospatial/fabric/mirror.cpp` · `src/geospatial/io/finalize_manifest.cpp` ·
`src/geospatial/io/stage_ledger.cpp` · `src/geospatial/products/sensor_profile.cpp` ·
`src/geospatial/remote/http_fetch.cpp` · `src/geospatial/stac/stac_mapper.cpp` ·
`src/geospatial/util/atomic_fs.cpp` · `src/operators/rs/rs_obia_common.cpp` ·
`src/operators/rs/rs_recode_operator.cpp` ·
`src/operators/rs/rs_temporal_extract_regions_operator.cpp` ·
`src/operators/rs/rs_temporal_region_features_operator.cpp` ·
`src/operators/runtime/provenance_verify.cpp` ·
`src/operators/runtime/python_environment.cpp` ·
`src/processing/algorithms/temporal/temporal_collection.cpp` ·
`src/processing/algorithms/temporal/temporal_workspace.cpp` ·
`src/processing/features/feature_cube.cpp` ·
`src/processing/framework/task_center.cpp` · `src/sdk/exprs/plugin_registry.cpp` ·
`src/workflow/workflow_run_coordinator.cpp`

Also still outside this track: `src/processing/framework/run_record_store.cpp`
uses the deprecated `Json::Reader` (3 sites, owned by #2863); migrate it to
`parseBounded` when that PR's file frees up. `worker_protocol.h` parses
peer-controlled frames behind a bounded reader, but the line reader upstream
(`worker_process_io.h`) has no explicit line-length cap — that gap is owned by
the worker-transport owners, not the parser.
