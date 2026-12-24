# EVIDENCE — foundation-jsonio-defense-in-depth-202612

Evidence policy: every capability claim maps to a local command + exit code, pasted below. Claims without a command are marked not-executed. No CI/remote-run output is read at any point.

## Phase 0 (2026-12-25)

| Command | Result |
| --- | --- |
| `git fetch origin --prune` | exit 0 |
| `git rev-parse origin/master` | `8de0c23f442541b1599363d40c254c8ed5978e65` |
| `git log --oneline 8de0c23f4..origin/master` | empty (no new commits) |
| `gh auth status` | logged in as `WindWang2` |
| `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files` | exit 0; 8 PRs; union 335 files |
| `git grep -l 'CharReaderBuilder' origin/master -- src` | 93 files |
| set-diff (LC_ALL=C comm) | track = 60 files, PR-owned = 33 files |
| `gh issue view 2862` / `gh issue view 2759` | read; content summarized in BASELINE.md §6 |
| `review/PROMPT_DEFECTS.md` Part II; `docs/agents/goal-template.md` §存在性断言 | read |
| `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` | **not found** anywhere in repo → UNDETERMINED (DECISIONS D-001) |
| `git worktree add ../exp-rs-foundation-jsonio-defense-in-depth-202612 -b zcode/foundation-jsonio-defense-in-depth-202612 origin/master` | exit 0 |
| `git check-ignore .planning/.../GOAL.md` | no output, exit 1; `git add --dry-run` exit 0 (committable) |

Subagent #1 (baseline audit): launched 2026-12-25, report appended below on arrival.

## Budget ledger

| Phase | Started (clock) | Notes |
| --- | --- | --- |
| 0 | 2026-12-25 session start | in progress |

## Build configure record

| Command | Result |
| --- | --- |
| `cmake --preset linux-dev` (worktree, 2026-12-25) | exit 0 (`-- Generating done (45.4s)`); preset name per DECISIONS D-010 |

## Scanner verification (R1)

| Command | Result |
| --- | --- |
| `python3 scripts/dev/scan_json_reader_sites.py --root src --exclude-owned-by-open-prs` (pre-fix) | exit 1; `unbounded_sites=61`, `excluded_unbounded_sites=41` — later found inflated by R1-F08 |
| synthetic self-test (pre-fix) | `bounded.cpp` sites misjudged unbounded → bug R1-F08 (literal-body masking hid `"stackLimit"` subscript) |
| fix | blank only `/` inside string/char literals; repo grep `"Json::Reader"|"Json::CharReaderBuilder"` in literals → exit 1 (clean) |
| synthetic self-test (post-fix) | comment-only header → 0 hits; pinned site → bounded; unpinned → unbounded. All correct |
| `python3 scripts/dev/scan_json_reader_sites.py --root src --exclude-owned-by-open-prs` (post-fix) | exit 1; `unbounded_sites=13`, `excluded_files=33`, `excluded_unbounded_sites=35`, `legacy_JsonReader_sites=3`, `files_scanned=6882` |
| cross-check vs subagent #1 audit | 13-site list matches the audit's "无 stackLimit" rows exactly |

## Subagent #1 (baseline audit): completed 2026-12-25, 741 s, 36 tool calls

Report: REVIEW_LOG.md "Review 1" (findings R1-F01…R1-F09 + authoritative disposition table). Trust classification adopted with main-agent adjudication (GOAL Autonomy default #1).

## Round table

| Round | Sites | Tests | ctest result | Commit |
| --- | --- | --- | --- | --- |
| R1 | 0 code sites; scanner + baseline re-scope | scanner self-test (synthetic) | n/a (no code change yet) | pending |

## OUT_OF_SCOPE

| Finding | Where | Owner | Action |
| --- | --- | --- | --- |
| 3 deprecated `Json::Reader` construction sites (lines 73, 98, 126) | `src/processing/framework/run_record_store.cpp` | open PR #2863 (file-level owner; `tests/test_run_record_store.cpp` held by #2867) | listed per Autonomy default #6; not migrated in this track |
| `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` missing from repo | review/ | — | UNDETERMINED, DECISIONS D-001 |

## Closing report

(n/a unless runbook step 9 triggers)
