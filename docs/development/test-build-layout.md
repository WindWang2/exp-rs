# Test build layout — shared test fixture libraries

> Introduced by track `foundation-test-build-debt-202612`. Measurement:
> `python3 scripts/dev/test_build_debt.py` (exit 1 = a production source is
> still compiled by ≥ 2 test targets; `--json` dumps every attribution).

## The debt this solves

`tests/CMakeLists.txt` used to compile production `src/**/*.cpp` files
directly into test executables — the same file sometimes into 60+ binaries
(`rs_scan_pool.cpp` touched 66 targets at the audited baseline: 250 unique
sources, 1,193 target-level compilations, 174 sources with ≥ 2 consumers).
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
   Qt-bearing groups run `AUTOMOC ON` **and** generate one moc object per
   Q_OBJECT header whose implementation `.cpp` is a member:
   ```cmake
   set(TEST_FIXTURE_<GROUP>_MOC_HEADERS <headers ...>)
   qt6_wrap_cpp(TEST_FIXTURE_<GROUP>_MOC_SRCS ${TEST_FIXTURE_<GROUP>_MOC_HEADERS}
     TARGET test_fixture_<group>)
   target_sources(test_fixture_<group> PRIVATE ${TEST_FIXTURE_<GROUP>_MOC_SRCS})
   set_target_properties(test_fixture_<group> PROPERTIES AUTOMOC ON)
   ```
   Both call orders are in use and work: after `add_library()` with
   `target_sources()` (R4+ fixtures) or before it with
   `${TEST_FIXTURE_<GROUP>_MOC_SRCS}` listed in the `add_library()` sources
   (`test_fixture_dialog`, `test_fixture_run_history`,
   `test_fixture_workbench_shell`).
   `AUTOMOC ON` is what the build-wiring drift gate demands of any target
   whose TUs touch Q_OBJECT, and it resolves in-source `#include "x.moc"`.
   Per-header granularity is load-bearing, not style: a single
   `mocs_compilation.cpp.o` bundle is pulled whole as soon as a consumer
   needs any one of its mocs, and it then collides with the bundle of a
   production static library that compiles the same TU —
   `libqgis_app_classify.a` and `test_fixture_app_shell` both carry
   `rs_classify_workflow_controller.cpp`, and `test_r27_t04_async_bench`
   links both (R10 finding). `qt6_wrap_cpp` marks its inputs `SKIP_AUTOMOC`
   for the whole `tests/` directory (source properties are
   directory-scoped), so the fixture's own AUTOMOC never duplicates them;
   the flip side is that a target compiling a fixture member itself no
   longer gets that moc from its own AUTOMOC and must link the fixture
   (`test_mission_timeline_surface`).
   Consumers drop the `.cpp` lines from their source lists and add
   `test_fixture_<group>` to `target_link_libraries`. Plain `STATIC` —
   never `--whole-archive`: the archive must keep "objects are pulled only
   when a symbol needs them" semantics identical to a directly-compiled TU.
   The link stands under the same guard as the target's definition: it
   replaces a source, so it must not inherit an unrelated condition.
   Appending it "after the target's last link statement" once put it inside
   `if(TARGET jsoncpp)` for `surface_mcp_host` / `surface_snapshot_gen`;
   that target does not exist on pkg-config-only distros, so the executable
   had neither the sources nor the fixture, and `test_surface_e2e` — which
   spawns that host — lost its binary (R10 finding, D-037).

2. **Compile surface must be replicated verbatim.** Whatever include dirs,
   compile definitions (`CMAKE_SOURCE_DIR="..."`), section flags and moc
   handling the consumers used when compiling these sources, the fixture
   library uses the same, exported `PUBLIC` where consumers still need it.
   - Never reset `SKIP_AUTOMOC` on a wrapped header: the directory-wide
     reset would make the fixture's own AUTOMOC bundle the same headers next
     to the per-header objects (duplicate definitions inside one archive).
   - Old-style in-source moc: `#include "x.moc"` (Q_OBJECT in the `.cpp`)
     is native to AUTOMOC; `#include "moc_x.cpp"` (Q_OBJECT in `x.h`, which
     the wrap list covers) needs the wrap output directory on the include
     path — `${CMAKE_CURRENT_BINARY_DIR}/__/<dir>` for each member directory
     (`async_runner_base.cpp` in `test_fixture_app_shell`).
   - A per-header moc TU does not get the type completion a bundled
     `mocs_compilation.cpp` got from a sibling moc included ahead of it (a
     `QPointer` to a forward-declared class, say): give it the type with
     `set_source_files_properties(<generated moc>.cpp PROPERTIES COMPILE_OPTIONS
     "-include;<completing header>")` (`test_fixture_editing`).
   - The build-wiring drift gate (`test_build_wiring_drift`, rules 11/13)
     models every tests/-scoped target that embeds production sources,
     fixtures included: such a target needs `AUTOMOC ON` if its TUs touch
     Q_OBJECT, and the bodies of the project headers they use must be
     reachable from the fixture's own link closure — declare the provider
     (`test_fixture_agent_tools` → `sicnu_agent` + workbench_shell,
     `test_fixture_app_shell` → `sicnu_workflow_runtime` + workflow_canvas,
     `test_fixture_dialog_forms` → `sicnu_ui_language`).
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
   library; do not re-add the `.cpp` to your target. A source that regresses
   to ≥ 2 direct consumers appears in
   `python3 scripts/dev/test_build_debt.py`, which exits 1 while the
   documented remainders below exist — a hit outside that list is the
   regression (diff two `--json` runs to see exactly what changed).

5. **Exceptions.** A source that cannot join a fixture without changing its
   own source (e.g. it needs per-test stubs, has a `main`, or carries static
   initialization that assumes per-binary copies) stays a direct consumer
   and is listed as `needs-source-seam` in the track that defers it. Also
   excluded: a TU whose consumers compile it under a lane-private define
   (`SICNU_EMBED_PYTHON=1` on the ci-full lane for `src/cli/rs_pipeline_runner.cpp`
   and the `src/python/*` host sources) — a shared copy would silently drop
   the define on that lane. ADR 0224 declares this embed lane the EXPLICIT
   whitelist exception to the "the GUI does not embed Python" contract: it is
   build-opt-in (OFF in every default build) and mechanically bounded — the
   scripted gate `test_contract_rulings_w1_python::EN-23-F10_python_embed_symbol_gate`
   fails any default build whose host executable carries a `Py_Initialize`
   symbol.

6. **Link-order invariants.** Static archives are scanned single-pass, so
   the referencing archive must precede the providing one in both
   directions:
   - a fixture goes AFTER the consumer's own static archives, so undefined
     symbols those archives introduce can still be satisfied by pulling
     fixture objects (D-019: append the fixture link as the consumer's last
     link statement — never inside an `if()/else()` branch of a jsoncpp
     fallback);
   - a fixture whose members reference another fixture's symbols links that
     fixture (`test_fixture_editing` → `test_fixture_atomic_fs`;
     `test_fixture_app_shell` → `test_fixture_dialog`), or the consumer links
     both in dependency order; a member that sits on top of a whole other
     cluster gets its own small fixture rather than dragging that cluster's
     dependency onto every consumer of a large fixture
     (`test_fixture_layer_tree_menu` → workbench_shell/app_shell/dialog).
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
   fixture library: two moc generations of the same header make CMake
   generate fail (`Files to be generated by multiple different commands`),
   and that failure happens in the build.ninja regeneration step, after
   which every "build" silently runs on stale binaries. After any CMake
   edit, check `FAILED` counts and binary mtimes before trusting a run.

8. **Verification discipline.** Every round that edits `tests/CMakeLists.txt`
   builds and runs, before and after, every target whose text it touched —
   a target is never exempt because it is "deferred" (R4 removed bare sources
   from three deferred targets without a covering fixture link; the breakage
   surfaced only in the R7 before-build).
   - "Real target" means an executable anywhere in the build graph
     (`ninja -t targets all | grep ': CXX_EXECUTABLE_LINKER'`): targets with
     `RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}` live at the top of the
     build directory, not under `tests/`, and helpers create targets that
     are never spelled out in an `add_executable` call. Filter consumer
     lists against that full list — a `tests/test_*`-only filter misreads
     234 real executables as phantom.
   - Sources carried in variables (`set(D17_ENGINE_SOURCES ...)`,
     `${SICNU_FAULT_REGISTRY_SOURCE}`) or added through `target_sources()`
     are invisible to token-level edits; switch them at the call site or
     delete the variable, and re-run the debt script, whose parser follows
     variables but not `target_sources` blocks of guarded helpers — audit
     "fixture members still compiled directly" after every round.
   - When a later round changes a fixture's archive or its dependencies,
     every earlier consumer of that fixture relinks: re-verify the whole
     switched set at closure, not only the current round's targets.
   - Tests that parse `tests/CMakeLists.txt` at runtime
     (`grep -l CMakeLists tests/*.cpp`) are consumers of every source-list
     edit even though they compile no production source, so no switch ever
     lists them: build and run them on any CMake text change, and run them
     the way ctest does (some resolve paths from the working directory).
     `test_mission_surface_parity` pins `set(SICNU_MISSION_TASK_SPACE_SOURCES …)`
     and the `add_executable(test_mission_timeline_surface …)` list as
     exactly the include closure of their TUs — which is why both stay
     literal, the workbench-shell fixture consumes the variable, and that
     one executable keeps compiling its nine TUs directly (linking the
     fixture for the mocs its own AUTOMOC now skips).
   - Turning a target's `AUTOMOC` back ON after it was OFF can leave stale
     `*_autogen` outputs that ninja still considers up to date (object mtime
     ≥ input mtime): after the R10 edit `test_fixture_dialog` carried an
     R1-era `mocs_compilation.cpp.o` next to the per-header mocs while
     `ninja -n -d explain test_fixture_dialog` said "no work to do". Delete
     the target's `CMakeFiles/<target>.dir/<target>_autogen` and
     `<target>_autogen` directories, rebuild, and audit the archive
     (`ar t`, and `nm` the bundle object) before trusting a link.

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

**Documented remainders (8 sources).** Seven sit on the `SICNU_EMBED_PYTHON`
lane: `src/app/python/sicnu_app_interface.cpp`, `src/core/plugin_host.cpp`,
`src/python/qgis_python.cpp`, `src/python/sicnu_python_api.cpp`,
`src/python/sicnu_python_runner.cpp`, `src/app/active_view_host.cpp`,
`src/cli/rs_pipeline_runner.cpp` — their consumers are either created only
when `SICNU_EMBED_PYTHON=ON` or compile the TU with that lane-private define,
and `qgis_python.cpp:827` uses a Qt4-era enum that does not compile against
Qt6 at all (the seam: fix the enum, then a guarded `test_fixture_python_host`
plus a lane-conditional define for the runner). The eighth,
`src/app/dialogs/sicnu_algorithm_dialog.cpp`, is compiled directly by
`test_gui_wave8_short_help_dialog` and `test_m2_batch_b_dialogs` on purpose:
the build-wiring drift gate reads its bare `#include "main_window.h"` as a
use of `main_window.cpp` (a `closeEvent` it declares) and would require the
embedding fixture to link `sicnu_geo_rs_shell`; dropping that unused include
is the source seam that lets it join `test_fixture_dialog_forms`. Until
these seams land, the default `test_build_debt.py` run exits 1 with exactly
these eight hits; a regression is any ninth source in the `--json` output.

## Current fixture inventory

169 production sources in 22 fixture libraries; 249 test executables link at
least one of them. "Mocs" counts the per-header moc inputs (Q_OBJECT headers
whose implementation `.cpp` is a member); "Consumers" counts real
executables linking the fixture directly or through a helper family.

| Fixture | Members | Mocs | Consumers | Round |
| --- | --- | --- | --- | --- |
| `test_fixture_dialog` | 7 | 4 | 151 | R1 |
| `test_fixture_outputs_framework` | 4 | 0 | 11 | R2 |
| `test_fixture_digest_crypto` | 2 | 0 | 3 | R2 |
| `test_fixture_run_history` | 4 | 4 | 3 | R2 |
| `test_fixture_workbench_shell` | 21 | 10 | 44 | R3 (R10: consumes `SICNU_MISSION_TASK_SPACE_SOURCES`) |
| `test_fixture_agent_tools` | 4 | 0 | 5 | R3 |
| `test_fixture_app_shell` | 38 | 35 | 142 | R4 (+R8 dependency, +R9 members, R10 links) |
| `test_fixture_workflow_narrow` | 14 | 1 | 16 | R5 |
| `test_fixture_workflow_canvas` | 5 | 4 | 5 | R5 |
| `test_fixture_experiment_studio` | 3 | 2 | 5 | R6 |
| `test_fixture_display_stretch` | 5 | 0 | 4 | R6 (+R9 `test_m2_batch_a_dialogs`) |
| `test_fixture_gdal_dataset_wrapper` | 1 | 0 | 11 | R7 |
| `test_fixture_fault_registry` | 1 | 0 | 8 | R7 |
| `test_fixture_atomic_fs` | 1 | 0 | 4 | R7 |
| `test_fixture_algorithm_descriptor` | 1 | 0 | 2 | R7 |
| `test_fixture_app_pipeline` | 6 | 4 | 3 | R7 |
| `test_fixture_dialog_forms` | 34 | 33 | 25 | R8 (R10: −`sicnu_algorithm_dialog.cpp`) |
| `test_fixture_editing` | 10 | 7 | 11 | R9 |
| `test_fixture_teaching` | 5 | 3 | 6 | R9 |
| `test_fixture_layer_tree_menu` | 1 | 0 | 2 | R9 |
| `test_fixture_mapspec` | 1 | 0 | 2 | R9 |
| `test_fixture_cli_history` | 1 | 0 | 2 | R9 |
