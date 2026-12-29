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

## Tests

```bash
python -m unittest discover -s scripts/dev/tests -t scripts/dev   # hermetic, no network
python scripts/dev/tests/mutation_checks.py                       # proves tests can fail
```

Test fixtures build throwaway git repositories (`tests/_fixtures.py`); the
suite needs no build, no network, and no GitHub credentials. Tests that shell
out to the real tools use `run_tool`, so they exercise the same command line
an agent types.
