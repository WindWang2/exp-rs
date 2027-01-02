# scripts/dev — agent development orchestration tools

Python 3 (stdlib only, no installs). Each tool is an independent entry point
usable from any worktree of this repository; shared helpers live in
`dev_common.py`. The agent-facing guide is
[`docs/development/README.md`](../../docs/development/README.md).

| Tool | Purpose | Key refusals / contracts |
|---|---|---|
| `preflight.py` | One-command repository state: trunk SHA, open/merged PRs and issues, worktrees with dirty counts, remote branches with ahead/behind | exit 2 outside a repo; `gh`/network degradation is recorded as `not-executed`, never hidden |
| `overlap_scan.py` | File-level overlap evidence for planned paths (open PRs, merged PRs, remote branches, sibling worktrees) | evidence only — no equivalence verdict; `--fail-on-overlap` exits 2 for gate use |
| `new_worktree.py` | Creates a branch + worktree from a freshly fetched base | refuses on dirty master, duplicate branch, existing/registered path, path inside the repo, unresolvable base; rolls the branch back if `worktree add` fails |
| `resource_guard.py` | Build lock + parallelism clamp around any command | second concurrent writer of one build dir gets exit 75 (or queues with `--wait`); the **payload's** `--parallel N`/`-jN` is clamped to ≤ `--max-parallel` (default 2), while the guard's **own** `--parallel` above that ceiling is refused (exit 2) rather than clamped; `--parallel < 1` refused; stale locks broken only for a dead holder past `--stale-after` |
| `review_pack.py` | Reproducible PR evidence pack + PR-body draft | refuses to write an incomplete pack; deterministic modulo the `Generated:` line |
| `stale_branches.py` | Classifies remote branches (merged-equivalent / superseded / unmerged-increment / diverged-stale) with evidence | advisory only; deletes nothing, merges nothing |
| `narrow_targets.py` | Maps changed paths to the minimal build/test targets the CMake wiring actually names (plus the `test_build_wiring_drift` oracle for wiring changes) | mapping is mechanical from the wiring text — paths no target covers are reported `unwired`, never guessed |
| `merge_loss_audit.py` | Post-merge invariant check: names every merge whose resolution dropped one parent's EXCLUSIVE change (the 29596c913 silent-revert class; a path is lost when the merge result still equals the merge-base state) | advisory report; findings exit 1, clean 0, outside a repo 2; both-sides conflicts are skipped on purpose |
| `modules.py` | Module registry (`cmake/modules.json`): `check` (coverage of `src/**` library targets, layered acyclic deps, actual link edges ⊆ declared), `list`, `show`, `closure`, `graph` | exit 1 on drift; `--no-text-links` uses only the configured graph artifact |
| `check_includes.py` | Cross-module header-privacy + include-direction gate (ADR 0218, arch-debt-layer2): reads every quoted and angled include under `src/`, judges visibility against the registry's `public_headers` and direction against `layers` (upward = violation, same-layer bidirectional pair = violation) | exit 1 while private sites or direction violations remain; `--json`, `--direction` (report), `--deferred FILE` (site waivers, stale = failure; defaults to `cmake/include-deferred.json` when present); runs as ctest `include_root_policy` |
| `build_module.py` | Build one module by name through the preset (`cmake --build --preset <preset> --target …`); `--with-deps` adds the declared closure, `--dry-run`, `--list`, `--configure` | exit 2 on unknown module / unconfigured tree |
| `check_phase8_processing_shell.py` | Phase 8 gate: `sicnu_processing` (10 OBJECT) + `sicnu_geo_rs_shell` (11 OBJECT) split verifier — TU coverage/0 missing/0 duplicates, parent zero direct `.cpp` + `AUTOMOC OFF` orphan-rule guard, PIC + isolation guards, TU-environment parity (parent's conditional links/defines on every shell sub-target, `sicnu_processing_EXPORTS` on processing sub-targets), `SicnuDomains.cmake`/`modules.json` wiring, optional `--build <dir>` Ninja-graph completeness | exit 1 with `subtargets=… tus=… duplicates=… missing=…` summary on drift |

Exit codes across the suite: `0` success (possibly degraded), `1` genuine
failure, `2` refused (fail-closed precondition), `75` busy (lock held).

The lock file is `<build-dir>.agent-build.lock` — a sibling of, never inside,
the build tree — keyed through `os.path.realpath` (one lock per directory
regardless of spelling), created atomically with its holder record (mode
`0600`), and breakable only when the recorded pid is dead and the record (or
the file's own mtime, for an empty/corrupt lock) is older than
`--stale-after`. If the build directory's parent does not exist yet, the
guard creates it once and then acquires.

## Usage

```bash
python scripts/dev/preflight.py [--json] [--fetch] [--path <dir>]
python scripts/dev/overlap_scan.py [paths...] [--from-HEAD] [--include-merged 40] [--json]
python scripts/dev/new_worktree.py --path <dir> --branch <name> [--base origin/master] \
    [--no-fetch] [--on-name-conflict suffix] [--json]
python scripts/dev/resource_guard.py --lock-dir <build-dir> [--wait 900] \
    [--parallel 2] [--status] [--json] -- <command...>
python scripts/dev/review_pack.py [--base origin/master] [--head HEAD] \
    [--title "..."] [--out PR_PACK.md] [--json]
python scripts/dev/merge_loss_audit.py [--since <rev>] [--first-parent] \
    [--max-merges N] [--json]
python scripts/dev/stale_branches.py [--branch <name>] [--behind-threshold 50] [--json]
python scripts/dev/narrow_targets.py [paths...] [--base origin/master] [--json]
```

Every tool accepts `--json` for machine-readable output and prints a human
summary otherwise. All git access is read-only except `new_worktree.py`
(created via `git branch` + `git worktree add`) and the fetch inside
`preflight.py --fetch` / `new_worktree.py`.

## Standing gates (常设门禁)

The per-phase componentization gates are wired as a standing CTest entry:
`ctest -R '^phase_gates$' -j1` (LABELS SLOW, TIMEOUT 300) runs
`tests/test_phase_gates.py`, which executes each gate below once statically
(works on a clean checkout) and — where supported — once against the build
tree (`--build`; build.ninja / compile_commands.json exist right after
configure, no build needed). It prints one summary row per execution and
exits non-zero if any row fails; failures are never swallowed. A single gate
can be run alone:

```bash
python3 tests/test_phase_gates.py --only check_phase4_domains
python3 tests/test_phase_gates.py --build .build/linux-dev   # + build-graph rows
python3 tests/test_phase_gates.py --list                     # gate names
```

| Gate | Checks | On failure look at |
|---|---|---|
| `check_domain_targets.py` | Phase 2 split (agent / analysis / data): 100% TU coverage, 0 duplicates, `sicnu_agent_core` GUI/app include + link isolation, 9 `domain_*` targets | the `[<group>]` error list → split source lists in `src/<group>/CMakeLists.txt` |
| `check_phase3_assembly.py` | Phase 3 split (plugins_framework, suitability, dataset, workflow, assembly): 74 TUs, 0 duplicates, 0 GUI leaks in headless targets, 0 SQLite leaks in dataset core/qa, feature-flags manifest (`--build`) | the `[<lib>/<subtarget>] file:line` entries → flagged source or the CMake source variables |
| `check_phase4_domains.py` | Phase 4 split (verification, experiment, science_context, help, faultlab, experiment_studio): 22 OBJECT / 106 TUs, PIC + isolation guards, parent 0 direct `.cpp`, Ninja targets (`--build`) | script's `SPLITS` table vs `src/<lib>/CMakeLists.txt` |
| `check_phase5_domains.py` | Phase 5 split (teaching_admin, preflight, planner, contracts, recipes, agentbench, repair_planner, grader, autonomy): 28 OBJECT / 86 TUs + guards + Ninja (`--build`) | same pattern |
| `check_phase6_heavy_domains.py` | Phase 6 heavy splits (geospatial, operators, app/classification, app/georeferencer): 19 OBJECT / 301 TUs, `domain_*` targets, shell bootstrap wiring, Ninja (`--build`) | script's `SPLIT_SPECS` / `EXPECTED_DOMAIN_TARGETS` vs the CMake files |
| `check_phase7_display_cli.py` | Phase 7 (8 `rs_gui_*` + cli / study / explain / experiment debugger / verify_adapters): 21 OBJECT, AUTOMOC orphan-rule tokens, `domain_headless_all` purity, Ninja + object outputs (`--build`) | `src/gui/CMakeLists.txt` or the script's `CORE_CLI_SPLITS` table |
| `check_module_includes.py` | Upward cross-layer `#include` leaks + header-SCC report + duplicate-compiled registered sources (`--build` attributes TUs via compile_commands.json) | the leak list maps module pair → `file:line`; the static mode under-approximates (single-module directories only), treat the `--build` row as authoritative |
| `check_phase8_processing_shell.py` | Phase 8 split (`sicnu_processing` 258 TU + `sicnu_geo_rs_shell` 246 TU → 21 OBJECT sub-targets): 100% TU coverage, 0 duplicates, parent 0 direct `.cpp`, AUTOMOC orphan rule, TU-environment parity, `domain_*` targets, Ninja graph (`--build`) | the script's `SPLIT_SPECS` expected counts vs the two CMake files (sync them whenever a TU moves in or out of a sub-target) |

Note: `check_module_includes.py` reports header SCC cycles as information only —
they never affect its exit code (upward leaks and duplicate-compiled sources do).

### affected_targets.py — build-step derivation for `local-gate.sh --fast`

`scripts/dev/affected_targets.py` derives the CMake targets the current
changes touch, so the gate's build step is `DEFAULT_CONSUMERS (the constant
in scripts/local-gate.sh) ∪ targets that compile a changed file` instead of
a hand-written list (the hole that let #3050/#3051 land uncompiled). The
changed-file view is the same as `check_source_pin_impact.py`'s (status ∪
diff-vs-merge-base, renames by destination) plus expansion of porcelain's
collapsed untracked directories. Sources → targets come from the build
tree's own records: `compile_commands.json` (`file` → `output` → the
`CMakeFiles/<target>.dir/` segment) for sources, the reverse of
`ninja -t deps` for headers (headers the deps view cannot resolve fall back
to the same-named `.cpp` **and are listed on stderr**), and the registration
text in `tests/**/CMakeLists.txt` for test targets newer than the last
configure (the #3025/#3050 incident shape). Fail-closed: a missing/unparsable
`compile_commands.json`, an unknown output shape, a failed `ninja -t deps`,
a **live** changed source (tests/ or src/) that no configured target compiles
(the post-configure new-file / rename shape — reconfigure and rerun), or a
gate script without `DEFAULT_CONSUMERS` is a non-zero exit with the reason on
stderr — the gate turns that into a build-step FAIL, never a silent fallback.
Deleted sources are skipped with a trace.

```bash
python3 scripts/dev/affected_targets.py --build .build/linux-dev --base origin/master
python3 scripts/dev/affected_targets.py --since <commit> --build .build/linux-dev --explain -
python3 scripts/dev/affected_targets.py --build .build/linux-dev --json
```

Unit tests: `python3 -m unittest tests/test_affected_targets.py -v`
(hermetic — throwaway git fixtures + a fake ninja on PATH; also registered
as ctest `test_affected_targets`, LABELS SLOW).

Exit codes across the gates: `0` pass, `1` violations, `2` refused. A row
that is red on a given master is a pre-existing violation, not a driver bug:
it is inventoried (with owner) in the owning track's
`.planning/<track>/BASELINE.md` "主干真实违规" table, and the gate stays red
until that track lands. As of the registry completion (105 sub-targets registered)
as of the standing-gates-green track every row of every gate is green:
`check_phase8_processing_shell` joined the table (four TU-count expectations
were synced to the tree: processing 29/258 (0ea2d21528 moved
scientific_contracts.cpp out; the digest-unification track moved
platform/digest.cpp out into the shared sicnu_digest target), app_shell_core
20/246 after c5e19aad9d), and the last `--build` red (2 upward edges /
7 sites + `platform/digest.cpp` compiled by 9 registered targets) was closed —
upward edges 0, duplicate-compiled sources 0. `module_registry` (LABELS FAST) complements
these gates: it runs `scripts/dev/modules.py check`, which validates
`cmake/modules.json` coverage of `src/**` library targets against the CMake
wiring text and the configured link graph. The configure-time check in
`cmake/SicnuModules.cmake` covers only STATIC / SHARED / MODULE / INTERFACE
libraries, so coverage of `OBJECT` sub-targets is enforced by `module_registry`
alone. `include_root_policy` (SLOW) checks per-module public-header declarations.

## Tests

```bash
python -m unittest discover -s scripts/dev/tests -t scripts/dev   # hermetic, no network
python scripts/dev/tests/mutation_checks.py                       # proves tests can fail
```

Test fixtures build throwaway git repositories (`tests/_fixtures.py`); the
suite needs no build, no network, and no GitHub credentials. Tests that shell
out to the real tools use `run_tool`, so they exercise the same command line
an agent types.
