# BASELINE — master-full-suite-certification-202701

Capture date: 2027-01-01（宿主本地 23:36 起）

## 基点

- GOAL 文基线：`origin/master` = `6d6d8ddb9`（2027-01-01）
- 本 track 实际基点：`origin/master` = **`5dcd616996c4d7d0c1650299bb3af3906618c515`**（fetch 于 Phase 0）
- `git log --oneline 6d6d8ddb9..origin/master`（4 条）：

```
5dcd616996 Merge pull request #3053 from WindWang2/track/ui-status-truth-20270101
ad507c5c9b fix(ui): stop success messages that fire before the work succeeds
0906310c7e Merge pull request #3052 from WindWang2/track/ocr-defect-pass-20270101
32ed557030 fix: close the Open Code Review defect pass
```

## 启动条件裁决

- 同批 01（`zcode/landing-verify-uncompiled-merges-202701`）：**未合入**（`git cat-file -e origin/master:scripts/dev/affected_targets.py` exit ≠ 0）
- → 按 GOAL：构建探针裁决（空构建树 `cmake --preset linux-dev && cmake --build --preset linux-dev`，exit 0 才继续）

## OWNED_BY_OPEN_PR 表

`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files` → `[]`（0 条开放 PR）。

| PR# | 分支 | 文件 | 认证失败的归属规则 |
| --- | --- | --- | --- |
| （空——无开放 PR） | | | n/a |

## 宿主事实（Phase 0 采集）

| 项 | 值 |
| --- | --- |
| 内核 | `Linux cachyos-3080 6.18.68-1-cachyos-lts #1 SMP PREEMPT_DYNAMIC Thu, 17 Dec 2026 16:37:52 +0000 x86_64 GNU/Linux` |
| CPU | 16 核（`nproc` = 16） |
| 内存 | 62 GB 总量，57 GB 可用（`free -g`） |
| 负载 | load 1.24 / 0.49 / 0.19（uptime @ 开机 +3 min） |
| 并发 | `pgrep -a ctest` / `pgrep -a ninja` / `pgrep -a make` 全部无命中（本构建树独占可行） |
| 其它活动构建树 | `pgrep -a cmake`（P0 后段补测）见 **同批 01 的会话**在 `exp-rs-landing-verify-uncompiled-merges-202701/.build/linux-dev` 做 pybind11 populate——不同构建树，不违反本树独占；资源余量充足（双 -j2 ≪ 触发线 RSS 43.4 GB / load 24） |
| gh | 登录 WindWang2（keyring），Git protocol https |

## Phase 0 读取的规范与前序记录

- `review/PROMPT_DEFECTS.md` Part II（事实标准 L1/L2/L3 归纳）
- `docs/agents/goal-template.md`（含「存在性断言」两条命令）
- `gh pr view 3019`（全量体例：计数格式 `总数/passed/failed/skipped/not run`、meta 名单 vs 日志实名核验、never-ran=0、label-leak=0；分块重跑的无效集剔除规则）
- `gh pr view 3023`（处置词表：fixed-test/fixed-source/fixed-derived/fixed-fixture/fixed-registration/closed-as-passing/flaky-contained；源码钉住裁决体例：`git log -S` 定位改动 PR → needle 更新 → 突变检查）
- `scripts/dev/run_fast_suite.py` 文档串与 argparse（分块 200、`-j1 --timeout 600`、`-LE SLOW\|LONG_RUN\|tier=platform`、日志与 meta JSON 落 `<build-dir>/build-logs/fast-suite/`、exit 0/1/2、构建树写入独占约束）
- `docs/development/master-residuals.md` 结构与最近三节（`总表` / `范围外新红` / `wave 2` / `GOAL 02 · fast-suite-last-nine-202612`）

## 认证运行失败清单

**n/a**——构建探针 exit 1（Phase 0 步骤 5 失败路径），C2 认证运行未开始（GOAL：C2 在 C1 退出码 0 之后才开始）。失败清单为空；无处置、无归属、无移交项。错误与归属证据见 EVIDENCE.md「构建探针」节（#3050 / `90181ed25c` / `slots` 宏，归同批 01）。

## 发现期健全性（C1）

| 项 | 值 |
| --- | --- |
| 用例总数 | **13,665**（首轮与修复后复核一致） |
| `_NOT_BUILT` | **0** |
| 重名 | 首轮 1 对（`Stage vocabulary is closed` ×2：test_context_checkpoint / test_recipe_validator 缺 TEST_PREFIX）→ `fixed-registration` 补前缀 → 复核 **0** |
| 标签 | FAST 13,509 · SLOW 118 · LONG_RUN 5 · tier=platform 6（无标签 30） |
| 快速套件人口 | **13,536**（`-LE SLOW\|LONG_RUN\|tier=platform`） |
