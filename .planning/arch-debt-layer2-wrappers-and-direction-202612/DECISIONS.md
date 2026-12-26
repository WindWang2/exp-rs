# DECISIONS — arch-debt-layer2-wrappers-and-direction-202612

## D-001 · Dev preset is `linux-dev`, not `build-dev`

The GOAL's Build entry names preset `build-dev`; it does not exist in `CMakePresets.json` (configure presets: base, linux-dev, win-dev, dev-default, offline-lab, ci-fast, ci-full, sanitizer-debug, release-package). Same finding as layer1 D-001. Taken: configure/build/test via `linux-dev` presets inside the worktree. Alternatives: (a) hand-run cmake with `-B .build/linux-dev` (duplicates the preset), (b) add a `build-dev` alias preset (out of write scope — CMakePresets.json not in it). Recorded per GOAL precedence over AGENTS.md.

## D-002 · Completion-gate glob is broader than the write scope; the three out-of-scope wrappers stay

Completion gate 1 asserts `git ls-files 'src/*/sha256.*' 'src/*/grader_sha256.*'` is empty. Measured at baseline the glob matches five files: the two in-scope single-level wrappers (`src/lab/sha256.h`, `src/grader/grader_sha256.h`) plus three wrappers outside this track's write scope (`src/planner/sha256_util.h`, `src/preflight/sha256.h`, `src/repair_planner/repair_sha256.h` — each with live callers, kept by #2879 ADR 0218 D1 on purpose), and it does NOT match `src/faultlab/util/sha256.h` (two levels deep). The GOAL's Mission and write scope both name exactly three wrappers. Taken: delete the three named wrappers; report gate 1 with the literal glob output plus a note naming the three residual out-of-scope headers as §6 leftover debt (PR_BODY carries the table). Alternative rejected: deleting/migrating planner+preflight+repair_planner callers (~13 more files across 3 modules) — beyond the enumerated write scope, violates the surgical-changes rule for no gate the GOAL actually measures (the digest-unification gate passes regardless).

## D-003 · `.gitignore` is in #2882's file list; the whitelist append still proceeds

Runbook step 2 mandates appending the track whitelist to `.gitignore` as part of the first commit. #2882 also touches `.gitignore`. The yield rule exists to keep include-chains from colliding with the open PR; `.gitignore` is additive-only bookkeeping in a different hunk region, and the runbook step is unconditional. Taken: append; if the Phase 7 rebase conflicts, keep both blocks. Recorded here because BASELINE's OWNED_BY_OPEN_PR table must show the yield decision explicitly.

## D-004 · No deferred chains: #2882 no longer touches any operators→processing chain file

The GOAL named `src/processing/framework/output_export.cpp` as the likely #2882 collision; the live #2882 file list (11 files) no longer contains it and contains `output_crypto.cpp`, which no operators file includes (`git grep -n 'output_crypto\|output_export' -- src/operators` → 0 hits). The deferral table is empty by construction; re-checked per chain during Phase 3.

## D-005 · Seam move lands as `src/data/providers/data_source_probe.h` (rename fires)

Autonomy default #2 names this exact collision (`src/app/display/network_probe.h`) and prescribes a non-colliding name, giving `data_source_probe.h` as the example. The GOAL write scope's `providers/network_probe.h` is an "如" example whose basename the default overrides. The interface header describes probing data-source services, so the name stays truthful. `src/app/display/network_probe.{h,cpp}` (host implementation) keeps its name and path.

## D-006 · Interface-extraction landing zone: `src/operators/framework/**` claimed by `operators_core`

For operators→processing chains, extracted/moved declaration headers land under `src/operators/framework/` (new subdirs `gdal/`, `algorithms/<family>/` where a family needs grouping) and are claimed in the registry by `operators_core` (L0, deps [], "the leaf operators and processing both consume"). Reasons: (a) both sides already declare `operators_core` in `depends_on`, so processing keeps compiling the moved headers (impl .cpp files stay in `src/processing/`) and operators includes them without a processing dep; (b) precedent — `operators_core` already claims `framework/rs_operator_context.h` and `framework/rs_operator_error.h`, cross-consumed SPI headers that its own targets never compile; (c) alternatives rejected: `geospatial` (Qt-free; the gdal headers use QString → would break the Qt-free contract), `data` (L1 governance/provider surface — unrelated), `platform` (L0 std-only leaf — QString/GDAL types would leak), leaving declarations in `processing` (the state the GOAL exists to end).

## D-007 · Link edges after the forwarding layer dies

`src/verify` deletion removes the `sicnu_verifier` INTERFACE alias. Its three link consumers retarget to `sicnu_verification`: `sicnu_verify_adapters` PUBLIC link + guard constants, `src/explain` (its vestigial link, D-007 of layer1, retargets rather than disappears — removing it would change a declared link edge without a mandate), and the two tests/CMakeLists verifier lanes. Registry: verification module `directory` moves to `src/verification`, `sicnu_verifier` leaves `excluded_targets`. Link edges in `depends_on` do not change (verification's deps stay `contracts, geospatial`).

## D-008 · Direction-check semantics adopted for `check_includes.py --direction`

Rule (autonomy default #1): a cross-module include whose target module is in a HIGHER layer than the includer is a violation; includes between same-layer modules are a violation only when the reverse include also exists (bidirectional pair); downward/same-layer-acyclic includes stay legal. Operators→processing (L2→L2) is eliminated by WP C either way, so the gate's strictness does not trade off against WP C scope. The check reads `modules.json` layers + the existing include attribution; `--direction` prints the report, and the default-on behavior adds direction violations to the exit code.

# D-009 · (reserved)

<!-- D-009 reserved; subsequent decisions append below with increasing numbers. -->
