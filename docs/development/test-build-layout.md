# Test build layout — shared test fixture libraries

> Introduced by track `foundation-test-build-debt-202612`. Measurement:
> `python3 scripts/dev/test_build_debt.py` (exit 1 = a production source is
> still compiled by ≥ 2 test targets; `--json` dumps every attribution).

## The debt this solves

`tests/CMakeLists.txt` used to compile production `src/**/*.cpp` files
directly into test executables — the same file sometimes into 60+ binaries.
Every product-side edit then paid N test recompiles (`rs_scan_pool.cpp`
touched 66 targets at baseline), and every test binary carried its own
compile of the same TU. The consolidation keeps the isolation semantics
(the same sources, compiled with the same include/define surface, linked as
needed-object static archives) while compiling each TU once.

## Rules

1. **Fixture library per always-together cluster.** A group of production
   sources consumed by the same set of test targets becomes
   `test_fixture_<group>`:
   ```cmake
   add_library(test_fixture_<group> STATIC <production .cpp ...>)
   set_target_properties(test_fixture_<group> PROPERTIES AUTOMOC ON)   # Qt sources
   target_link_libraries(test_fixture_<group> PUBLIC <the libs whose
     interface include dirs the sources compile against>)
   target_include_directories(test_fixture_<group> PUBLIC <same dirs the
     consumers used to compile these sources with>)
   ```
   Consumers drop the `.cpp` lines from their source lists and add
   `test_fixture_<group>` to `target_link_libraries`. Plain `STATIC` —
   never `--whole-archive`: the archive must keep "objects are pulled only
   when a symbol needs them" semantics identical to a directly-compiled TU.

2. **Compile surface must be replicated verbatim.** Whatever include dirs,
   compile definitions (`CMAKE_SOURCE_DIR="..."`), and moc handling the
   consumers used when compiling these sources, the fixture library uses the
   same, exported `PUBLIC` where consumers still need it. Qt-free lanes get
   `AUTOMOC OFF` and no Qt link (see `test_fixture_outputs_framework`).
   Qt-bearing lanes use `AUTOMOC OFF` + `qt6_wrap_cpp(... TARGET <fixture>)`
   with one moc object per Q_OBJECT header — never plain `AUTOMOC ON`: its
   single `mocs_compilation.cpp.o` collides at archive pull-in with the
   partial mocs a consumer's own AUTOMOC still generates for headers it
   includes directly (R1 finding, 4 link errors before the fix).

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
   and is listed as `needs-source-seam` in the track that defers it.

6. **Link-order invariants.** Static archives are scanned single-pass:
   link the fixture AFTER the consumer's own static archives, so undefined
   symbols those archives introduce can still be satisfied by pulling
   fixture objects. Never link a fixture through
   `$<LINK_LIBRARY:WHOLE_ARCHIVE,...>` / `--whole-archive` — whole-archive
   would force duplicate strong symbols against consumers' own copies of
   the same TUs/mocs. When one fixture member also lives in a production
   library (e.g. `platform/digest.cpp` in both `test_fixture_digest_crypto`
   and `Sicnu::Geospatial`), the fixture archive must come before that
   production archive so the test-surface-compiled copy keeps winning, the
   same rule that keeps the fixture ahead of `sicnu_geo_rs_shell` (whose
   workbench TUs are compiled with shell-private defines the fixture does
   not set — another reason the two copies must never both be pulled).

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
change).

## Current fixture inventory

| Fixture | Sources | Consumers | Round introduced |
| --- | --- | --- | --- |
| `test_fixture_dialog` | raster_layer_combo, raster_processing_dialog_base, processing_job_adapter, gui_job_adapter, dialog_help_catalog, dialog_utils, rs_scan_pool | all `sicnu_add_dialog_test` consumers | R1 |

(Extend this table with each new fixture library.)
