# EVIDENCE — pi-sdk-1-7-integration

Evidence policy: every capability claim maps to a local command + exit code, or is explicitly marked not-executed. No CI is used, triggered, or cited.

## Phase 0 — baseline audit (2026-12-03)

### Commands and results

| Step | Command | Exit | Result |
| --- | --- | --- | --- |
| fetch | `git fetch origin --prune` | 0 | `origin/master = c728cf9a8026d3f03070a6b755652cbc1a4e591e` |
| drift | `git log --oneline c728cf9a..origin/master` | 0 | empty (0 new commits) |
| PR list | `gh auth status` → logged in (WindWang2); `gh pr list --state open --limit 50 --json number,title,headRefName` | 0 | 11 PRs #2241–#2252 (list in BASELINE §2) |
| PR overlap | `gh pr view <n> --json files --jq '.files[].path'` for 2241–2252 | 0 | only `pi/knowledge/capability-temporal.md` (#2242, #2247); no dock/exp-rs-spatial overlap |
| upstream CHANGES | `curl -sfL https://raw.githubusercontent.com/earendil-works/pi/main/packages/coding-agent/CHANGELOG.md` | 0 | 6839 lines; [1.7.0]/[1.6.1]/[1.6.0] sections pasted verbatim into BASELINE §6 |
| npm values | `npm view @earendil-works/pi-coding-agent@1.7.0 dist.integrity dist.tarball dist.shasum engines gitHead` (+ pi-ai, + time fields) | 0 | BASELINE §3 |
| reference scan | `rg -n 'enableInstallTelemetry|PI_TELEMETRY|showCacheMissNotices|PI_CODING_AGENT_DIR|agent-dir' pi/ scripts/prepare_pi_runtime.py tests/ src/agent/runtime` | 1 (no match is still informative) | 15 hits, classified in BASELINE §5 |
| tag | `git ls-remote https://github.com/earendil-works/pi v1.7.0` + shallow fetch | 0 | `fb0fe823539f6d04850f6e34748c01f01f212e1f` |
| source archive | `curl -sfL https://codeload.github.com/earendil-works/pi/tar.gz/fb0fe823…` + `sha256sum` | 0 | `5b665fc60ca28fe17b7858b04716078c1ce2ef50533b37a6ae51b471586eeea3` |
| npm tarball | `curl -sfL https://registry.npmjs.org/@earendil-works/pi-coding-agent/-/pi-coding-agent-1.7.0.tgz` + `sha256sum` | 0 | `cb031ff39b75d042797d748033987dd9c0e567373397172c0b4ed661d0bf4824` |
| patch anchors | grep over extracted 1.7.0 `dist/core/model-runtime.{js,d.ts}` | 0 | all anchors present (BASELINE §4) |
| node SHASUMS | `curl -sfL https://nodejs.org/dist/v24.22.3/SHASUMS256.txt` | 0 | linux-x64 tar.gz `061ec3e3…`; win-x64 zip matches existing lock |

GitHub REST without auth returned HTTP 403 (rate limit) — `gh` CLI path used, per GOAL precedence. Recorded once; not a failure of the PR-inventory step.

### Required reading (GOAL Phase 0 step 4)

- `review/swarm-full-2026-11-10/FINAL_REPORT.md` — **path does not exist in the worktree** (`ls review/`: COVERAGE_LEDGER.csv, DEDUPE.md, DEEP_REVIEW_R2.md, findings/, issues/, r6/, PROMPT_DEFECTS.md, GOAL_MATRIX.csv, SKILL_*.md). The F-PI-1/F-PI-2 findings were read from their canonical location `review/findings/pi.md` (F-PI-1: newline-less overflow desync → bridge zombie; F-PI-2: startup-deadline cleanup drift; both already fixed and pinned by `pi/test/no_drift.test.mjs` per `pi/README.md:113-120`). Recorded as a GOAL-path correction, not a skipped step.
- `review/PROMPT_DEFECTS.md` Part II — read (de facto conventions L1/L2/L3 table; this GOAL already conforms: zcode/ branch, .planning whitelist, -j2 family, evidence policy).
- `docs/agents/goal-template.md` — read incl. 存在性断言 commands (used at runbook step 6).
- `docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` §7–10 — read (special-PR upgrade rule at §7 line 169; acceptance matrix §9 rows "SDK 与模型兼容 / 默认行为收口 / 依赖/许可" owned by reviewer #3; P0–P5 exit conditions).
- `docs/development/pi-product-agent/implementation-ledger.md` — read in full (P0 red/green 44→0; 15,541 files / 209 MiB closure; R31-T02 Linux-host E2E precedent; `prepare_pi_runtime.py` symlink-order fix history).
- `docs/development/pi-product-agent/conversation-recovery.md` — read in full (P3 semantics: restore never prompts/approves/replays; 1 MiB cap; binding checks).
- `docs/development/pi-product-agent/model-validation.md` — read in full (metrics boundaries; unpriced cost).
- `docs/research/2026-11-15-vendored-pi-agent-upstream.md` — read (1.5.2 verification record; createAgentSession tools/customTools contract; codemode `mode` has no `off` in 1.5.2).
- `docs/adr/0122-pi-spatial-intelligence-layer.md` — read (historical no-MCP-client constraint superseded; external extension keeps own transport).
- `pi/README.md`, `pi/test/no_drift.test.mjs` — read (`no_drift` guards single-transport ownership: no second McpBridge copy/constants/teardown hook).

### Independent subagent #1 audit (read-only, one duty: baseline cross-check)

Ran concurrently with the main-agent audit; report highlights (full report preserved in the agent transcript; key deltas below):

- Confirmed the four GOAL version pins and **added the fifth**: `src/agent/runtime/conversation_checkpoint_store.cpp:128` (already covered by the Mission text).
- Full "1.5.2" hit census across `pi/ scripts/ src/agent/runtime/ tests/ vendor/ docs/` (fixture pins in `test_pi_process.cpp:95,118,138,186,208,708,743`, `test_conversation_checkpoint_store.cpp:58`, `test_agent_catalog_locale.cpp:80`, `test_r31_t02_gui.cpp:239,280,451`, `test_r31_t02_core.cpp:175`, `test_pi_runtime_packaging.py` ×13, Node tests ×8, vendor locks/manifests, doc prose). Drive D-002.
- `render(`/`ctx.ui`: zero hits in extensions and product-runtime → 1.6.0 readonly-render breaking change not applicable.
- `showCacheMissNotices`: zero hits → no migration needed.
- Recipes live in `vendor/{pi,node}/`; `prepare_pi_runtime.py` CLI has no `--recipe`; "15K file check" = `file_inventory`/`verify_inventory` full path+sha256+size equality (15,541 files per P0 ledger).
- Open-PR overlap re-verified independently: no misses.
- Local `master` is 5 commits ahead of origin/master with 76 dirty files in the main checkout; exactly one dirty path in write scope (`pi/knowledge/capability-temporal.md`, same file as #2242/#2247) — untouched by this track per D-001.

### Phase 0 artifacts written

`GOAL.md` (verbatim), `BASELINE.md` (upstream diff + supply chain + CHANGELOG ×3 + reference surface), `PLAN.md`, `DECISIONS.md` (D-001…D-008 initial), this file. `.gitignore` whitelist added (three-line pattern per `.planning/lab-spec-data-driven/`); `git check-ignore -v` result recorded below.

### Phase 0 commit

```
(paste git status --porcelain after commit)
```

### Budget line (GOAL envelope requirement)

Phase 0 within allocation (22M). Clock: started 2026-12-03 session start; commands run and files touched are enumerated above and in BASELINE.md.
