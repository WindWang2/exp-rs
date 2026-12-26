# GOAL — 01 · 接线收口：`outputs pack/unpack` · `history export/prune` · `--mcp-http` 入口 · ADR 0213 待落位 · 桥接 HTTP 客户端

/goal  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/wiring-debts-202612` (worktree `../exp-rs-wiring-debts-202612`, off `origin/master`)
> **Mode:** unattended long-running epic. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 本 track 以"把已经交付但未接通的模块接通"为唯一目标，不新增功能面。
> **Write scope:** `src/cli/cli_commands.cpp`（仅新增 `outputs pack` / `outputs unpack` 的子命令路由、`history export` / `history prune` 的子命令路由，各一处）；`src/cli/outputs_crypto_commands.{h,cpp}`、`src/cli/history_commands.{h,cpp}`（仅接线所需的签名对齐；命令体不改）；`src/app/main.cpp`（仅 `--mcp-http <port>` 的参数解析与启动分支一处）、`src/agent/mcp_http_bridge.{h,cpp}`（仅启动所需的工厂或生命周期接线）；`docs/adr/0213-run-history-record.md`（仅把 `docs/adr/README.md`"Pending ADR amendment"节里的"跨项目视图"一节落位）、`docs/adr/README.md`（仅移除已落位的待办）；`pi/exp-rs-spatial.ts`、`pi/mcp_bridge.ts`（仅新增可选的 HTTP 传输分支：环境变量指定回环地址时走 Streamable HTTP，否则沿用 stdio）、`pi/test/**`（新增 `r45_*`）、`pi/README.md`（仅"HTTP 传输"一节）；`docs/cli/outputs.md`、`docs/cli/history.md`、`docs/agent/mcp-resources.md`、`docs/headless/README.md`（仅把"接线说明"改为正式用法）；`tests/test_cli_outputs_crypto_dispatch.cpp`、`tests/test_cli_history_dispatch.cpp`、`tests/test_mcp_http_entry.cpp`、`tests/cli_outputs_crypto.py`、`tests/cli_history_export.py`（接线后的端到端复验；`tests/CMakeLists.txt` 只追加注册行）；`.planning/wiring-debts-202612/`
> **Read-only:** `.github/workflows/**`；`vendor/pi/**`、`pi/product-runtime/**`；`src/processing/framework/output_crypto.*`、`export_archive.*`、`run_record_export.*`（已交付的核心，不改）；`src/agent/mcp_server.cpp`；`src/core`、`src/gui`
> **Baseline captured:** 2026-12-25 · `origin/master` = `33dbcba45`（2026-12-25）· open PRs 0 · open issues 10（7 个 P2/P3 清单、索引 #2861、#2862、#2865）

## Mission

12-25 这一天合入了 13 条 PR，其中好几条 track 在交付时都遇到了同一个障碍：它们要接的入口文件（`src/cli/cli_commands.cpp`、`src/app/main.cpp`、`docs/adr/0213-run-history-record.md`）当时正被别的开放 PR 持有。于是这些 track 按规则把模块、命令体、测试和文档全部交付了，只把最后一步"接一行路由"列为后续项。今天这些 PR 都已合入、开放 PR 归零，但那几行路由仍然没有接：

- **`outputs pack` / `outputs unpack`**（#2873）：口令保护导出包的容器格式、编排层与 CLI 命令体都在主干上（`sicnu.export-vault` 在 13 个文件中出现，`src/cli/outputs_crypto_commands.{h,cpp}` 存在），`cli_commands.cpp` 里没有任何 `pack` / `unpack` 的子命令路由。PR 原话："接一行路由即可"。
- **`history export` / `history prune`**（#2872）：`src/cli/history_commands.cpp` 已实现这两条命令体并在夹具下按 ADR 0211 验证，分发接线缺失。
- **`--mcp-http <port>` 入口**（#2873）：`McpHttpBridge` 已在主干上（`src/agent/mcp_http_bridge.{h,cpp}`），`src/app/main.cpp` 没有对应的参数分支——本地回环的 Streamable HTTP 传输目前无法从程序入口启动。
- **ADR 0213 的"跨项目视图"一节**（#2872）：全文写在 `docs/adr/README.md` 的"Pending ADR amendment"节里，等待落到 ADR 正文。
- **桥接侧的 HTTP 客户端**（#2873 记为"→ 05 track"，#2872 未认领）：外部 Pi 扩展（ADR 0122）只会用 stdio 拉起 `exp-rs --mcp`，无法连到上面的 HTTP 入口。

这些欠账的共同点是：**功能已经写完并各自验证过，只是用户到不了它**。做完之后：五条路由全部接通并有端到端测试（从真实的 CLI 二进制和真实的程序入口出发，而不是只测命令体）；桥接在指定回环地址时走 HTTP；文档从"接线说明"变成正式用法；`docs/adr/README.md` 的待办节清空。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 33dbcba45..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`（当前为 0，启动时复核）；本文 Write scope 与之重叠的文件剔除并记 DECISIONS.md；若某开放 PR 已覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读前序 track 的交付记录：`.planning/outputs-encryption-and-mcp-http-202612/{PR_BODY.md,DECISIONS.md,EVIDENCE.md}`（"OUT_OF_SCOPE / 后续项"五条、加密后端的决策 D-1、shim 的说明）、`.planning/run-history-cross-project-and-bridge-sync-202612/{PR_BODY.md,DECISIONS.md}`（"后续项"四条）；`gh pr view 2873`、`gh pr view 2872` 正文。
5. 接口盘点写入 BASELINE.md：`cli_commands.cpp` 的子命令分发结构（`outputs` 与 `history` 两个命令族的现有分支、参数解析方式、ADR 0211 的退出码映射）；`outputs_crypto_commands.h` 与 `history_commands.h` 导出的入口函数签名（含文档里提到的 `SICNU_CLI_CRYPTO_SHIM`）；`src/app/main.cpp` 现有的 `--mcp` 启动序列（`McpServer` 的构造、`setDataManager`、事件循环）与 `McpHttpBridge` 的构造参数和依赖；`docs/adr/README.md` 第 236 行起的待办节全文；`pi/exp-rs-spatial.ts` 与 `pi/mcp_bridge.ts` 中拉起 `--mcp` 子进程的位置与传输抽象（`no_drift.test.mjs` 的守卫规则——传输只能有一个实现）。
6. 本机复现欠账：`build-dev/src/cli/sicnu_geo_rs_cli outputs --help`、`… history --help`（预期不含 `pack` / `export`）；`sicnu_geo_rs --help` 中无 `--mcp-http`；把实际输出粘入 BASELINE.md。
7. 落盘 `.planning/wiring-debts-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/wiring-debts-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md § 1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已接通的路由走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未接通项。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立核对五处欠账在主干上的现状与各前序 track 记录的后续项是否一致）；#2 = Phase 6 对抗审查（P0/P1：路由是否可能绕过既有审批或退出码契约、`--mcp-http` 是否可能绑定到非回环地址或在无 `--mcp` 数据管理器的情况下启动、桥接 HTTP 分支是否破坏 stdio 路径与漂移守卫、口令是否可能经 argv 泄漏）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + ADR 0211 + ADR 0122 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/wiring-debts-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；HTTP 入口测试只连接 loopback；收尾运行 `bash scripts/local-gate.sh --fast`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/tdd/SKILL.md` | 每处接线先写"从真实入口出发会失败"的端到端用例，再接 | 1–4 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：路由位置与参数解析方式沿用 `cli_commands.cpp` 中同一命令族的既有分支写法；退出码一律经命令体已实现的 ADR 0211 映射，路由层不自行返回码；`--mcp-http` 的参数形态为 `--mcp-http <port>`（`0` = 随机端口，启动后把实际端口写到 stdout 一行 JSON）；桥接的 HTTP 分支由环境变量 `EXP_RS_MCP_HTTP`（形如 `http://127.0.0.1:<port>`）启用，未设置时行为与现在逐字一致。
2. **失败项处置**：命令体的入口签名与路由层不匹配 → 以命令体为准做最小适配（≤ 15 行）并记录；`McpHttpBridge` 的依赖在 `main.cpp` 的启动序列中无法满足 → 补齐依赖注入而非在桥接内新建执行权威；加密后端（#2873 的 D-1：默认调用系统 `openssl` 工具，不可用时类型化拒绝）在本机不可用 → `pack` / `unpack` 的端到端用例以"类型化拒绝 + 正确退出码"为通过条件，并记录本机无此后端；桥接 HTTP 分支在 1.11.0 的 CLI 上不可用 → 保留实现、把 e2e 标 `not-executed` 并记录原因。
3. **命名/编号**：不新增模块、不新增 ADR（只落位 0213 的一节）；新测试 `tests/test_cli_outputs_crypto_dispatch.cpp`、`tests/test_cli_history_dispatch.cpp`、`tests/test_mcp_http_entry.cpp`、`pi/test/r45_c_http_transport.test.mjs`。
4. **资源与超时**：单处接线的用例 + 实现 + 定向测试 ≤ 30 分钟；HTTP 入口冷启动 ≤ 10 s；超时记 EVIDENCE.md 并重试一次。
5. **对外动作**：`--mcp-http` 只绑定 `127.0.0.1`，不提供监听其它地址的选项；口令只从交互输入或环境变量读取，路由层不接受命令行明文口令参数；桥接 HTTP 分支只连接回环地址；对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注；网络传输的鉴权与多会话不在本 track。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 开放 PR 归零，占用文件全部释放 | `gh pr list --state open` → 空；昨天的 8 条（#2863、#2864、#2866–#2871）与第七波的 4 条（#2872–#2875）均在 2026-12-25 合入，`git log --merges 8de0c23f4..origin/master` 可见 |
| `outputs pack` / `unpack` 未接路由 | `git grep -n -E '"pack"\|"unpack"\|outputs_pack\|outputsCrypto' origin/master -- src/cli/cli_commands.cpp` → 0 命中；`src/cli/outputs_crypto_commands.{h,cpp}` 存在；`.planning`/PR #2873「OUT_OF_SCOPE / 后续项」："`src/cli/cli_commands.cpp` 的 `outputs pack/unpack` 分发接线…接一行路由即可" |
| `history export` / `prune` 未接路由 | `git grep -n -E '"export".*history\|history_export\|runHistoryCommand' origin/master -- src/cli/cli_commands.cpp` → 0 命中；`src/cli/history_commands.cpp` 头注释："the GOAL 05 WP B `history export` / `history prune` over the Qt-free RunRecordStore"；PR #2872「后续项」："分发接线：`src/cli/cli_commands.cpp` 被开放 PR #2863 持有" |
| `--mcp-http` 入口未接 | `git grep -n -E 'mcp-http\|McpHttpBridge' origin/master -- src/app/main.cpp` → 0 命中；`src/agent/mcp_http_bridge.cpp:105` 存在 `McpHttpBridge::HttpServer`；PR #2873「后续项」："`src/app/main.cpp` 的 `--mcp-http <port>` 入口接线（文件被 #2870 持有）" |
| ADR 0213 的一节待落位 | `docs/adr/README.md:236`："## Pending ADR amendment (blocked by an open PR)"；PR #2872「后续项」："该节全文已…写入 `docs/adr/README.md`…#2867 合入后落位" |
| 桥接侧无 HTTP 客户端 | PR #2873「后续项」："`pi/` 桥接侧 MCP HTTP 客户端（→ 05 track）"；`pi/mcp_bridge.ts`、`pi/exp-rs-spatial.ts` 在 `origin/master` 上（传输只有一个实现的守卫见 `pi/test/no_drift.test.mjs`） |
| 加密后端的现状 | PR #2873「后续项」："当前默认后端 = 系统 openssl 工具，不可用时类型化拒绝"；"进程内审计密码库引入（DECISIONS D-1 人工决策项）" |
| 本地门禁已存在 | `scripts/local-gate.sh`（`--fast` 约 20 分钟内完成；构建受影响目标并运行定向测试） |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | `outputs pack` / `unpack` 接线 | `cli_commands.cpp` 路由；从真实 CLI 二进制出发的端到端用例（往返、错误口令、缺参退出码、后端不可用时的类型化拒绝）；`cli_outputs_crypto.py` 复验；`docs/cli/outputs.md` 转正式用法 |
| B | `history export` / `prune` 接线 | 路由；端到端用例（两种格式、`--dry-run`、`--apply` 需显式给出）；`cli_history_export.py` 复验；`docs/cli/history.md` 转正式用法 |
| C | `--mcp-http` 入口 | `main.cpp` 参数解析与启动分支；端口输出；只绑回环；`test_mcp_http_entry`（启动、`initialize` 往返、退出时端口释放）；`docs/headless/README.md` 与 `docs/agent/mcp-resources.md` 转正式用法 |
| D | ADR 0213 落位与桥接 HTTP 客户端 | 把待办节移入 ADR 正文并清空待办；桥接在 `EXP_RS_MCP_HTTP` 下走 Streamable HTTP（`mcp_bridge.ts` 内的传输分支，不新建第二份传输实现）；`r45_c_http_transport.test.mjs`（stdio 路径不变、HTTP 路径往返、非回环地址被拒）；`pi/README.md` 一节 |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 五处欠账本机复现 + 接口盘点 + GOAL/BASELINE 落盘 | 18 |
| 1 | 工作包 A | 70 |
| 2 | 工作包 B | 52 |
| 3 | 工作包 C | 70 |
| 4 | 工作包 D | 56 |
| 5 | 收尾（`bash scripts/local-gate.sh --fast`）+ 文档 + 认证 | 20 |
| 6 | 交叉复核（3 只读子代理） | 8 |
| 7 | 复核发现修复 + Rebase + PR | 6 |

## Required planning files

`.planning/wiring-debts-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含欠账对照表、接口盘点表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. A：`build-dev/src/cli/sicnu_geo_rs_cli outputs --help` 含 `pack` 与 `unpack`；`QT_QPA_PLATFORM=offscreen ctest -R 'test_cli_outputs_crypto_dispatch|cli_outputs_crypto' -j1` → 100% passed。
2. B：`… history --help` 含 `export` 与 `prune`；`ctest -R 'test_cli_history_dispatch|cli_history_export' -j1` → 100% passed；`history prune` 不带 `--apply` 时不删除任何记录（用例断言）。
3. C：`ctest -R test_mcp_http_entry -j1` → 100% passed（入口可启动、回环绑定、端口释放）；`rg -n 'mcp-http' src/app/main.cpp` → ≥ 1 命中；`rg -n -i 'QHostAddress::Any\|0\.0\.0\.0' src/app/main.cpp src/agent/mcp_http_bridge.cpp` → 0 命中。
4. D：`test -s docs/adr/0213-run-history-record.md` 且 `rg -n '跨项目视图' docs/adr/0213-run-history-record.md` → ≥ 1 命中；`rg -n 'Pending ADR amendment' docs/adr/README.md` → 0 命中；`node --test pi/test/r45_c_http_transport.test.mjs` → 退出码 0；`node --test pi/test/no_drift.test.mjs` → 退出码 0。
5. 既有路径不受影响 → `ctest -R 'test_output_crypto\|test_export_archive\|test_mcp_http_bridge\|test_run_record_export\|test_cli_outputs' -j1` → 100% passed；`bash scripts/local-gate.sh --fast` → 退出码 0。
6. 口令不经命令行 → `rg -n -E '--password\|--passphrase' src/cli/cli_commands.cpp src/cli/outputs_crypto_commands.cpp` → 0 命中。
7. PR_BODY 写明「未使用 CI，验收全部来自本地命令」，并列出"已接通 / 未接通"两张表；`git diff --name-only origin/master -- .github` → 无输出。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/wiring-debts-202612/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" .planning/wiring-debts-202612/GOAL.md \| grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-wiring-debts-202612 -b zcode/wiring-debts-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/wiring-debts-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。
4. 每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/wiring-debts-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/wiring-debts-202612 --title "feat: 接线收口 —— outputs pack/unpack、history export/prune、--mcp-http 入口、ADR 0213 落位与桥接 HTTP 客户端" --body-file .planning/wiring-debts-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已接通项、失败步骤原文、退出码），向用户报告后停止。
