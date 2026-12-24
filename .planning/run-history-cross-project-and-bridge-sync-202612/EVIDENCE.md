# EVIDENCE — run-history-cross-project-and-bridge-sync-202612

政策：每条能力声明映射到「本地命令 + 退出码」，或显式标 `not-executed`。No CI：不读取任何远端运行结果。

## Phase 0（2026-12-25）

| Claim | Command | Result |
| --- | --- | --- |
| master 基线 | `git fetch origin --prune; git rev-parse origin/master` | exit 0 · `8de0c23f442541b1599363d40c254c8ed5978e65` |
| 基线无漂移 | `git log --oneline 8de0c23f4..origin/master` | exit 0 · 空输出 |
| gh 登录态 | `gh auth status` | exit 0 · WindWang2 active |
| 开放 PR = 8 条 | `gh pr list --state open --limit 50 --json number` | 2871/2870/2869/2868/2867/2866/2864/2863 |
| 文件并集 403 路径 | `gh pr list … --json files`（快照 /tmp/open_pr_files.txt） | 403 行缩进路径 |
| npm 1.11.0 | `npm view @earendil-works/pi-coding-agent@1.11.0 dist.integrity` | exit 0 · `sha512-fbrXgetaUwe5gn6rU4KUe5kzqZOzuupjmerbTNCa+0KPtkdJpVUkQEMC1WF93T1zT6qC+oOk961uUFKv24WbPA==` |
| npm latest | `npm view @earendil-works/pi-coding-agent dist-tags` | `{ legacy-node20: 0.74.2, latest: 1.11.0 }` |
| 子代理 #1 审计 | 只读 Explore 代理（32 次工具调用） | 三项结论与主代理盘点一致，增量见 BASELINE §6 |

## Build resources 记录

- CMAKE_BUILD_PARALLEL_LEVEL=2 / ctest -j1：全程执行（各工作包小节记录）。
- Linux 宿主 RSS/负载可测（`ps`/`uptime`）——是否触发降 j1 按实测记录。
- configure 退出码（首次）：待工作包 A 首次构建后记录于此。

## OUT_OF_SCOPE（范围外发现）

（待各阶段补充）

## git status --porcelain（各工作包 commit 前）

（待各工作包小节粘贴）

## Phase 1–4 实现证据（2026-12-25 03:57–04:13）

| Claim | Command | Result |
| --- | --- | --- |
| configure（含新源注册） | `cmake --preset linux-dev` | exit 0（首次 exit 1 = RED：run_history_aggregate_model.cpp 尚不存在，TDD red 记录） |
| configure 退出码（首次成功） | 同上 | **exit 0**（.build/linux-dev） |
| 资源守卫 | `uptime`/`free -m`/`ps aux` 每 ≥60s 采样 | load 2.77–3.52（16 核，触发线 24）· build RSS 0.2 GB · 未触发降 j1，全程 -j2 |
| pi 1.11.0 安装 | `npm install`（pi/） | exit 0 · `node -e …package.json…version` → `1.11.0` |
| lockfile 同步 | `grep devDependencies pi/package-lock.json` | `1.11.0` |
| 漂移守卫 | `node --test --test-concurrency=1 pi/test/no_drift.test.mjs` | exit 0 · 4 pass / 0 fail |
| Node 全套件（1.11.0） | `node --test --test-concurrency=1 pi/test/*.test.mjs` | exit 0 · **142 tests：127 pass / 0 fail / 15 skip** |
| r40 无版本闸门测试对 1.11.0 | `node --test pi/test/r40_c_e2e_pi_1_7… r40_c_agent_dir_isolation…` | 2/2 pass（`--agent-dir` 行为不变；e2e 主体因 host 未构建 skip，诚实标注） |
| r44 诚实 skip（host 缺失期） | `node --test pi/test/r44_c_e2e_pi_1_11.test.mjs` | skip reason: `pi 1.11.0 CLI or surface_mcp_host missing (cli 1.11.0 / host missing)` |
| lifecycle 测试不在 master | `git ls-tree origin/master pi/product-runtime/test/ \| grep -c model-runtime` → 0 | local-gate 按文件存在性 not-executed 单列（D-19） |
| git status（WP A–D 实现后、commit 前） | `git status --porcelain` | 16 M + 12 ??（完整列表见上方会话记录；全部在 Write scope 内） |

## git status --porcelain（WP A–D，2026-12-25 04:13）

```
 M .planning/run-history-cross-project-and-bridge-sync-202612/DECISIONS.md
 M docs/adr/README.md
 M docs/agents/goal-template.md
 M docs/cli/history.md
 M docs/ui-architecture.md
 M pi/README.md
 M pi/package-lock.json
 M pi/package.json
 M src/app/CMakeLists.txt
 M src/app/dialogs/run_history_dialog.cpp
 M src/app/dialogs/run_history_dialog.h
 M src/app/main_window_docks.cpp
 M src/cli/history_commands.cpp
 M src/cli/history_commands.h
 M src/processing/CMakeLists.txt
 M tests/CMakeLists.txt
?? pi/test/r44_c_e2e_pi_1_11.test.mjs
?? scripts/local-gate.sh
?? src/app/run_history/run_history_aggregate_model.cpp
?? src/app/run_history/run_history_aggregate_model.h
?? src/processing/framework/run_record_export.cpp
?? src/processing/framework/run_record_export.h
?? tests/cli_history_export.py
?? tests/cli_history_export_cli_io.cpp
?? tests/cli_history_export_fixture.cpp
?? tests/test_run_history_cross_project.cpp
?? tests/test_run_record_export.cpp
```

### 提交切分说明（runbook 第 3 步的偏差记录）
WP A 与 WP B 共享 `run_record_export.{h,cpp}`（GOAL 头部规则：新方法全落新文件）与同一 dialog/测试注册块 → 两者**合并为一次 commit**（A+B），C、D 各自独立 commit。记 DECISIONS D-21。

## Phase 5 gate 自检过程记录（2026-12-25 05:00 前后）

| 事件 | 处置 |
| --- | --- |
| gate 第一次 `--fast` 挂起（0 字节日志、无子进程、CPU 空转 ~10 分钟）→ 根因：参数解析 `--fast)/--full)/` 分支无 `shift`，`while` 永不推进 | 修复为每个分支显式 shift（commit b86f69d990）；`-h|--help` 同步 shift 后 usage |
| gate 第二次 `--fast` 进入 8,281 边的全量构建（default=all 目标；共享宿主上以小时计）→ 与 GOAL"构建受影响目标"不符 | build 步骤改为 `--fast/--targets` 构建受影响目标集（run-history 面 + cli + host + parity），`--full` 保留全量；commit 待本次 |
| 兄弟 track 并行构建共存 | 本 track pkill 模式 `ninja -j 2 -j2` 仅匹配自家调用（兄弟调用无尾部 `-j2`），未误伤；load 全程 < 4（触发线 24） |

## Phase 5 收尾（2026-12-25 05:2x）

| Claim | Command | Result |
| --- | --- | --- |
| gate 4 正例（--fast 全绿） | `bash scripts/local-gate.sh --fast` | **exit 0** · configure PASS / build PASS（受影响目标集）/ ctest PASS（51 例）/ node PASS（142 中 132 pass · 0 fail · 10 诚实 skip）/ translations PASS / words PASS / github PASS；`model-runtime-lifecycle: not-executed (file arrives with open PR #2868)` 单列 |
| gate 4 反例（空选择拒绝） | `bash scripts/local-gate.sh --fast --tests '__no_such_test__'` | **exit 1** · `[gate] ctest: FAIL` + `空选择: the -R regex '__no_such_test__' matches 0 tests — refusing to pass`（规范审查 #3 实测复验一致） |
| gate 7 | `git diff --name-only origin/master -- .github` | 空输出 |
| gate 8 | `grep -cE '\| P0 \|\|\| P1 \|.*open' REVIEW_LOG.md` | 0 |
| gate 9 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | 0 |
| 存在性断言 1 | runbook 第 5 步两条命令 | 断言 1 无输出（exit 0）；断言 2 仅 `MISSING: .planning/pi-sdk-1-11-and-probe-readiness-202612/PR_BODY.md` —— GOAL 明文的**条件引用**（"若该 track 的 PR 正文已落盘；否则读 PR #2868 正文"），该文件确未落盘，按 GOAL 回退读 PR #2868 正文（Phase 0 已执行），非断链 |
| Phase 7 修复后回归 | `ctest -R 'test_run_record_export\|cli_history_export\|test_run_history_cross_project'` | **21/21** |

## OUT_OF_SCOPE（范围外发现）

- store `paramSummaryToJson` 持久化不写 additive `pathReduced`（重启后的记录 rerunDrifts 无法标注 basename 漂移）——`run_record_store.cpp` 被 #2863 持有；值本身已缩减，导出脱敏不受影响（P2，PR_BODY 已列）。
- store `list()` 中途 CORRUPT 静默截断——同文件被持有；聚合层已加守卫兜底（D-24），根因修复归属后续 track（P2）。
- `history export`/`prune` 的 argv 分发接线（cli_commands.cpp 被 #2863 持有）——PR_BODY 后续项第 1 条。
- gate `ctest` 二进制缺失时 fail 文案误标"空选择"（宿主按 GOAL 必有 ctest，not-executed 语义不受影响）——P3 后续。

## Phase 7 终态（2026-12-25）

| Claim | Command | Result |
| --- | --- | --- |
| 最终 gate（Phase 7 修复提交后的提交态） | `bash scripts/local-gate.sh --fast` | **exit 0** · 7 步全 PASS · ctest matched 53（含新增公式注入/溯源列回归）· node 142：132 pass / 0 fail / 10 诚实 skip · lifecycle not-executed 单列 |
| 双审终态 | REVIEW_LOG.md | P0=0 · P1=0 · P2×5（fixed 4 + false-positive 1）· P3×9（fixed 6 + justified 3）；`grep -cE '\| P0 \|\|\| P1 \|.*open' REVIEW_LOG.md` → 0 |
| git status（终态提交前） | `git status --porcelain` | 空（全部已提交） |
