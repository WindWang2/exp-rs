# BASELINE — swarm-p2p3-wave2-202612

Captured: 2026-12-28 (local). GOAL baseline said `origin/master = 535b0b2ba`; **it moved**.

## origin/master delta (Phase 0 step 1)

`git fetch origin --prune` → exit 0. `origin/master = dec0e3d243` (2026-12-28).

`git log --oneline 535b0b2ba..origin/master` (top; full list in EVIDENCE.md Phase 0):

```
dec0e3d243 Merge pull request #3015 from WindWang2/zcode/componentize-phase8-processing-shell-202612
f2ad78cd3f Merge master into componentize-phase8: .gitignore 两侧白名单均保留（吸收 #3016 门禁修复）
... (bf63488d88 chore(planning): phase8 track scaffolding ...)
```

**Consequence:** PR **#3015 已合入**（不再是开放 PR）。GOAL 规则适用：#3015 的 `deferred-owned-by-3015` 解除，相关条目回到工作清单。开放 PR 只剩 **#3002**（100 文件）。

## GitHub auth (Phase 0 step 2)

`gh auth status` → Logged in to github.com account **WindWang2** (keyring), token scopes include `repo`, `gist`. Exit 0. 只读取了 PR/issue 正文、标题与文件清单；未读取任何 workflow 运行、检查结果或队列状态（No-CI 硬规则）。

## Open PRs (Phase 0 step 3)

`gh pr list --state open` → **#3002** `refactor: 架构债务第二层 —— 删除摘要薄包装与验证转发层、operators→processing 单向化、接缝归位` (head `zcode/arch-debt-layer2-wrappers-and-direction-202612`, base master, 100 files).

`OWNED_BY_OPEN_PR` = the 100 paths in `lists/pr3002-files.txt` (verbatim copy of `gh pr view 3002 --json files`). Highlights: `CMakeLists.txt`, `cmake/modules.json`, `scripts/dev/check_includes.py`, `src/agent/**` (13 files), `src/analysis/**` (6), `src/app/**` (28), `src/cli/**` (5+2), `src/data/**` (12), `src/processing/CMakeLists.txt`, `src/operators/**`, … Full list authoritative.

清单条目位置列命中该表 → `deferred-owned-by-3002`：**13 条**（自动比对，见 worklist.tsv flag 列）。

#3015 已合入 → 其 18 文件全部回到 master；无 `deferred-owned-by-3015`。

**Mission-coverage check (GOAL Phase 0 step 3 last clause):** #3002 是架构债重构 PR，不覆盖本 track Mission（清单清偿）；不触发停止条件。

## Five checklists on disk (Phase 0 step 4) — gate 1

Fetched with authenticated `gh api gists/<id>` (all 5 OK; raw JSON under `/tmp/gists-w2/`, decoded UTF-8 into `lists/`):

| module | gist id | gist file | rows parsed | expected | match |
|---|---|---|---|---|---|
| engine | `ba5f8ede1ded77145daa013bc413e4b4` | review-2026-12-23-p2p3-EN.md | **463** | 463 | ✓ |
| xcut | `fa7bc478332fb9e67b071145d937569d` | review-2026-12-23-p2p3-X.md | **125** | 125 | ✓ |
| agent | `021c644055a64a13afd7325234153841` | review-2026-12-23-p2p3-AG3.md | **26** | 26 | ✓ |
| app | `7128f7c91ef103160b52861050eb98c6` | review-2026-12-23-p2p3-UI3.md | **28** | 28 | ✓ |
| vendored | `6729979495e649d92b98f21c3e9ed286` (from `gh issue view 2858` body) | review-2026-12-23-p2p3-VD.md | **26** | 26 | ✓ |

Parse tables: `lists/<module>.tsv` (id · level · loc · summary). Combined machine-checkable copy: `lists/tables.md`. Engine notes: 448 rows in EN-xx-Fxx scheme + **15 rows in legacy `EN-16-P3-N` scheme** (a secondary table in the gist referencing EN-16-P03-xx) — both counted, total exactly 463.

## wave 1 disposed set (Phase 0 step 5) — gate 1 reconciliation

Read PR bodies #3004–#3012 (9 PRs, all merged 2026-12-28). Disposition-table rows extracted (5-column tables `| id | level | loc | status | evidence |`):

| measure | count |
|---|---|
| disposition-table rows across 9 PR bodies | **183** |
| rows with status `untouched`（"本波容量已满，留后续波次" — NOT disposed; remain in wave-2 worklist） | 19 |
| rows whose id is outside the five lists（`TE-10-F03`, `TE-15-F02`, `TE-18-F04` — tests-list ids, already closed by #2880） | 3 |
| duplicate mentions collapsed to unique ids | — |
| **`lists/wave1-disposed.txt` (unique disposed ids inside the five lists)** | **161** |

Per-PR unique disposed ids: #3004=25, #3005=26, #3006=12, #3007=25, #3008=13(in-universe), #3009=0 (docs/ADR PR — in the 9-PR range but carries no disposition table), #3010=25, #3011=19, #3012=20. Status map preserved in `lists/wave1-status.tsv`. 差异说明：183 行 − 19 untouched − 3 out-of-universe = 161 已处置唯一条目（同一 id 未出现跨 PR 重复处置）。

碰撞检查：`gh pr list --state open` 无其它 swarm/wave-2 PR；`git branch -r` 无 `*swarm-p2p3-wave2*` 远端分支。无撞车。

## Worklist (closed-list definition)

`lists/worklist.tsv`：五张清单 668 条 − wave1 已处置 161 − deferred-owned-by-3002 13 = **507 行** = **494 actionable + 13 deferred-3002**。

| module | actionable | (deferred-3002) |
|---|---|---|
| engine | 386 | — |
| xcut | 77 | — |
| vendored | 14 | — |
| agent | 9 | — |
| app | 8 | — |
| (跨模块合计 deferred-3002) | | 13 |

19 条 wave-1 `untouched` 条目**保留在工作清单**（它们属于"尚未被 wave 1 处置"）。

## Sharding (Phase 0 step 6) — low → high layer, each ≤ 24

Greedy fill by top-level dir over layer order platform → foundation → engine-core → services → application → vendored (full detail: `lists/shards.tsv`, machine-readable `lists/shards.json`). Capacity: rounds≤12 → R1 清单分片 + R2–R11 处置 ×24 + R12 收口 = 240 处置容量 vs 494 actionable → 252 条列入 REMAINDER（PR_BODY 顶部声明，wave 3 续跑）。

| round | dirs (items) | id range |
|---|---|---|
| R1 | （清单落盘与分片 — Phase 0 完成） | — |
| R2 | src/data (20) + src/runtime (4) | EN-27-F14 → EN-21-F06 |
| R3 | src/runtime (5) + src/sdk (7) + src/plugins (6) + src/providers (6) | EN-21-F21 → EN-20-F07 |
| R4 | src/providers (4) + src/python (15) + src/geospatial (5) | EN-20-F08 → EN-16-P3-13 |
| R5 | src/geospatial (24) | EN-16-P3-14 → EN-18-F07 |
| R6 | src/geospatial (16) + src/dataset (8) | EN-18-F08 → EN-25-F08 |
| R7 | src/dataset (7) + src/analysis (17) | EN-25-F09 → EN-30-F22 |
| R8 | src/analysis (9) + src/experiment (15) | EN-30-F23 → X-DATA-01-F10 起 |
| R9 | src/experiment (14) + src/study (2) + src/agent_ops (2) + src/agent (6) | → |
| R10 | src/agent (5) + src/app (10) + src/core (9) | → |
| R11 | src/gui (5) + _ODD_ (15) + tests (4) | → VD-05-F04 / X-BUILD-01-F03 |
| R12 | tools (1) + tests (1) + 台账与收口 | — |
| REMAINDER | src/processing (112), src/operators (84), src/cli (31), scripts (21), CMakeLists.txt (1), tests-optin.yml (1), src/teaching_admin (1), src/faultlab (1) = **252** | wave 3 |

（精确到条的分配以 `lists/shards.tsv` 为准；本表为摘要。）

## Vendored scope determination

Vendored QGIS import point = `6dd11772ce` (feat(p0): vendor QGIS core source subtree into fork). Locally-modified = files with commits in `6dd11772ce..origin/master` touching `src/core|src/gui` → 2212 files (601 core + 1611 gui), snapshot at `/tmp/w2-scripts/vendored-local-files.txt`, regenerated on demand via the same git command.

**All 14 actionable vendored items point at locally-modified files** → in scope（上游原样 → deferred-qgis-vendored 的判定在逐条复核时按当时 HEAD 再验）。

## Read (Phase 0 step 7)

- `docs/agents/goal-template.md` 存在性断言节（两条命令）已定位（:246–251 起）。
- wave 1 处置表格式已读（PR3007/PR3008 正文,5 列处置表）。
- `review/PROMPT_DEFECTS.md` Part II：与本 track 无未决 P0 冲突（细节见 EVIDENCE.md Phase 0）。
- `#2880` 范式（`.planning/foundation-test-debt-p2p3-burn-202612b/PR_BODY.md`）:wontfix-with-reason 需逐条具体理由。

## Local baseline (Phase 0 step 8)

- Configure preset：GOAL 写 `build-dev`，CMakePresets.json 无此名 → 用 **`linux-dev`**（AGENTS.md §2 与 presets 一致）。记录于 DECISIONS.md D-2。
- Configure exit code：见 EVIDENCE.md Phase 0。
- R2 分片（src/data + src/runtime）涉及的定向测试基线：见 EVIDENCE.md Phase 0（清单"问题"与本机"失败"分开记录）。

## Build resource triggers

Host = Linux 16-core/62 GB。RSS via `ps`, load via `uptime` — both measurable → 硬约束全程适用（`-j2` 构建、`-j1` ctest、超阈值降 `-j1`、每 60 s 采样）。
