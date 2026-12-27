# EVIDENCE — pi-acceptance-partial-rows-202612

All claims in this file map to local commands and exit codes. No CI result or PR check status is used.

## Phase 0 — baseline and build startup

| Claim | Command | Exit | Evidence |
| --- | --- | --- | --- |
| origin/master baseline captured | `git fetch origin --prune && git log -1 --format='%H %cI %s' origin/master` | 0 | `12906c22f369301dbab64ea2630017aac7568027 2026-12-27T20:58:14+08:00` |
| no commits after captured baseline | `git log --oneline 12906c22f..origin/master` | 0 | empty output |
| GitHub auth available | `gh auth status` | 0 | authenticated as WindWang2; token value not recorded |
| open PR overlap audit | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files` | 0 | #3002 and #3003; overlap only `.gitignore` in returned file list (D1) |
| preflight baseline | `python scripts/pi_p4_acceptance.py --preflight --json` | 0 | full stdout in BASELINE.md §3; matrix at `build-logs/pi-acceptance/matrix.json` |
| credential presence | presence-only shell probe | 0 | all credential/stage acceptance roles unset; values not printed |
| development configure | `cmake --preset linux-dev` | pending | `build-logs/pi-acceptance/configure-linux-dev.log`; authoritative exit recorded in `configure-exit-code.txt` when the background command finishes |
| targeted acceptance build | `CMAKE_BUILD_PARALLEL_LEVEL=2 cmake --build --preset linux-dev -j2 --target test_pi_p5_visible_rows test_python_agent_gui_delivery test_native_conversation_runtime surface_mcp_host test_pi_p5_probe_schema test_python_agent_mvp` | pending | `build-logs/pi-acceptance/build-targeted-acceptance.log`; resource monitor `resource-monitor.log` |

### `git status --porcelain` at Phase 0 pre-commit

```text
 M .gitignore
?? .planning/pi-acceptance-partial-rows-202612/
```

## Acceptance matrix (working table; updated per phase)

| row | baseline verdict | current verdict | baseline unexecuted subitems | current unexecuted subitems | evidence anchor |
| --- | --- | --- | --- | --- | --- |
| default_enforcement | partial | partial | 3 | 3 | pending WP A |
| host_authority | partial | partial | 5 | 5 | pending WP A |
| approval | partial | partial | 6 | 6 | pending WP A |
| cancel_fault | partial | partial | 5 | 5 | pending WP A |
| regression | partial | partial | 2 | 2 | pending WP A |

## P4-REAL

status: not-executed

Reason: the credential roles required by `scripts/pi_p4_acceptance.py::_TEST_ENV_NAMES` are unset on this host. Presence was probed without printing or persisting values. No local OpenAI-compatible service is substituted for real cloud evidence.

## default-flip

default-flip: not-executed

Unmet conditions: (1) P4 real-cloud sampling is not accepted; (2) Windows offline/relocation release-probe evidence is not passed on this Linux host.

## OUT_OF_SCOPE

- Open PR #3003 indicates a master-red hotfix in `src/gui/CMakeLists.txt`/plugin host files. Those files are outside this track's write scope; any unrelated build failure attributable to them will be recorded rather than fixed here.
