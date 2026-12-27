# Test build layout — shared test fixture libraries

> Introduced by track `foundation-test-build-debt-202612`. Measurement:
> `python3 scripts/dev/test_build_debt.py` (exit 1 = a production source is
> still compiled by ≥ 2 test targets; `--json` dumps every attribution).

## The debt this solves

`tests/CMakeLists.txt` used to compile production `src/**/*.cpp` files
directly into test executables — the same file sometimes into 60+ binaries
(`rs_scan_pool.cpp` touched 66 targets at the audited baseline, 250 unique
sources / 1,193 target-level compilations / 174 sources with ≥ 2 consumers).
Every product-side edit then paid N test recompiles, and every test binary
carried its own compile of the same TU. The consolidation keeps the isolation
semantics (the same sources, compiled with the same include/define surface,
linked as needed-object static archives) while compiling each TU once.

## Rules

1. **Fixture library per always-together cluster.** A group of production
   sources consumed by the same set of test targets becomes
   `test_fixture_<group>` (STATIC). Qt-free groups:
   ```cmake
   add_library(test_fixture_<group> STATIC <production .cpp ...>)
   set_target_properties(test_fixture_<group> PROPERTIES AUTOMOC OFF)
   target_link_libraries(test_fixture_<group> PRIVATE <the libs whose
     interface include dirs the sources compile against>)
   target_include_directories(test_fixture_<group> PUBLIC <same dirs the
     consumers used to compile these sources with>)
   ```
   Qt-bearing groups add one moc object per Q_OBJECT header **whose
   implementation `.cpp` is a member** (see rule 2 for why never
   `AUTOMOC ON`):
   ```cmake
   set(TEST_FIXTURE_<GROUP>_MOC_HEADERS <headers ...>)
   qt6_wrap_cpp(TEST_FIXTURE_<GROUP>_MOC_SRCS ${TEST_FIXTURE_<GROUP>_MOC_HEADERS}
     TARGET test_fixture_<group>)          # after add_library(), before target_sources()
   target_sources(test_fixture_<group> PRIVATE ${TEST_FIXTURE_<GROUP>_MOC_SRCS})
   ```
   Consumers drop the `.cpp` lines from their source lists and add
   `test_fixture_<group>` to `target_link_libraries`. Plain `STATIC` —
   never `--whole-archive`: the archive must keep "objects are pulled only
   when a symbol needs them" semantics identical to a directly-compiled TU.

2. **Compile surface must be replicated verbatim.** Whatever include dirs,
   compile definitions (`CMAKE_SOURCE_DIR="..."`), section flags and moc
   handling the consumers used when compiling these sources, the fixture
   library uses the same, exported `PUBLIC` where consumers still need it.
   - Never `AUTOMOC ON` on a fixture: its single `mocs_compilation.cpp.o`
     collides at archive pull-in with the partial mocs a consumer's own
     AUTOMOC still generates for headers it includes directly (R1 finding,
     4 link errors before the fix).
   - Old-style in-source moc (`#include "moc_x.cpp"` / `#include "x.moc"`)
     needs the `.cpp` in the moc input list and a PRIVATE include of
     `${CMAKE_CURRENT_BINARY_DIR}/__/<dir>` for each member directory
     (`test_fixture_app_shell`).
   - A lane that relies on `-ffunction-sections -fdata-sections` +
     `--gc-sections` to drop unreferenced sibling functions needs the
     fixture TU compiled with the same flags, otherwise a dropped function
     that references a symbol the lane deliberately does not link comes
     back as an undefined reference (`test_fixture_gdal_dataset_wrapper`
     and the w4-44 lane, R7 finding).

3. **Helper families own their fixture.** `sicnu_add_dialog_test` no longer
   lists the seven app-shell/dialog sources; it links `test_fixture_dialog`.
   Its signature and keyword arguments are unchanged, so existing call sites
   need no edits. The same pattern applies to any future helper that grows a
   fixed production-source list.

4. **Adding a new test that needs one of these sources:** link the fixture
   library; do not re-add the `.cpp` to your target. The debt script fails
   (`exit 1`) if a source regresses to ≥ 2 direct consumers.

5. **Exceptions.** A source that cannot join a fixture without changing its
   own source (e.g. it needs per-test stubs, has a `main`, or carries static
   initialization that assumes per-binary copies) stays a direct consumer
   and is listed as `needs-source-seam` in the track that defers it. Also
   excluded: a TU whose consumers compile it under a lane-private define
   (`SICNU_EMBED_PYTHON=1` on the ci-full lane for `src/cli/rs_pipeline_runner.cpp`
   and the `src/python/*` host sources) — a shared copy would silently drop
   the define on that lane.

6. **Link-order invariants.** Static archives are scanned single-pass, so
   the referencing archive must precede the providing one in both
   directions:
   - a fixture goes AFTER the consumer's own static archives, so undefined
     symbols those archives introduce can still be satisfied by pulling
     fixture objects (D-019: append the fixture link as the consumer's last
     link statement);
   - a fixture whose members reference another fixture's symbols links that
     fixture (`test_fixture_editing` → `test_fixture_atomic_fs`), or the
     consumer links both in dependency order (`test_fixture_app_shell` then
     `test_fixture_dialog`; `gdal_dataset_wrapper` after `app_shell`).
   Never link a fixture through `$<LINK_LIBRARY:WHOLE_ARCHIVE,...>` /
   `--whole-archive` — whole-archive would force duplicate strong symbols
   against consumers' own copies of the same TUs/mocs. When one fixture
   member also lives in a production library (e.g. `platform/digest.cpp` in
   both `test_fixture_digest_crypto` and `Sicnu::Geospatial`), the fixture
   archive must come before that production archive so the
   test-surface-compiled copy keeps winning, the same rule that keeps the
   fixture ahead of `sicnu_geo_rs_shell` (whose workbench TUs are compiled
   with shell-private defines the fixture does not set — another reason the
   two copies must never both be pulled).

7. **One source, one fixture.** A production `.cpp` belongs to exactly one
   fixture library: two `qt6_wrap_cpp` calls on the same header make CMake
   generate fail (`Files to be generated by multiple different commands`),
   and that failure happens in the build.ninja regeneration step, after
   which every "build" silently runs on stale binaries. After any CMake
   edit, check `FAILED` counts and binary mtimes before trusting a run.

8. **Verification discipline.** Every round that edits `tests/CMakeLists.txt`
   builds and runs, before and after, every target whose text it touched —
   a target is never exempt because it is "deferred" (R4 removed bare sources
   from three deferred targets without a covering fixture link; the breakage
   surfaced only in the R7 before-build). Source lists carried in variables
   (`set(D17_ENGINE_SOURCES ...)`, `${SICNU_FAULT_REGISTRY_SOURCE}`) are
   invisible to token-level edits; switch them at the call site or delete
   the variable, and re-run the debt script, whose parser follows variables.

## Measurement & regression alarm

```bash
python3 scripts/dev/test_build_debt.py              # human list, exit 1 on debt
python3 scripts/dev/test_build_debt.py --json       # full dump, always exit 0
python3 scripts/dev/test_build_debt.py --min-count 3
python3 scripts/dev/test_build_debt.py --file src/app/widgets/rs_scan_pool.cpp
```

The parser understands `${CMAKE_SOURCE_DIR}/src/...` and `../src/...` path
forms, `set`/`list` variables, helper-family fixed lists, `foreach` item
loops and the `if/elseif` dispatch patterns used by the swarm families.
Branches whose conditions it cannot evaluate are interpreted with union
semantics (over-attribution only, consistently in both directions of a
change); only executable targets count as consumers.

## Current fixture inventory

| Fixture | Sources | Consumers | Round introduced |
| --- | --- | --- | --- |
| (filled at closure — see PR_BODY.md for the authoritative table) | | | |
