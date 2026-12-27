# GOAL — 05 · 生成的文件管理与下载（五期）：加密导出在无 `openssl` 主机上的可用性 · 下载中心与恢复点 · 产物保留策略的自动评估

/goal  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/outputs-phase5-availability-and-restore-202612` (worktree `../exp-rs-outputs-phase5-availability-and-restore-202612`, off `origin/master`)
> **Mode:** unattended long-running epic. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** **本 track 不引入任何新的第三方依赖，不自行决定加密后端的选型**——"是否引入审计过的密码库"是 #2873 留下的、需要维护者决策的事项，本 track 只把现状变得可用、可诊断，并把决策所需的事实备齐。
> **Write scope:** `src/processing/framework/output_crypto.{h,cpp}`（仅：后端探测与诊断信息的改进；不新增后端实现）、`src/cli/outputs_crypto_commands.{h,cpp}`（仅：`outputs pack` 的 `--check-backend` 子功能、后端不可用时给出可执行的诊断输出）；`src/processing/framework/output_export.{h,cpp}`（仅：导出完成时写入"恢复点"记录的钩子——把一次导出的目标目录、manifest 路径、时间与状态登记到下载中心历史）、`src/agent/widgets/download_center_widget.{h,cpp}`（新增"恢复点"视图：从历史记录重新导出到同一目标、校验既有导出、清理失败或中断的导出目录）、`src/agent/widgets/results_panel_widget.{h,cpp}`（仅"导出并加密"入口一处）、`src/processing/framework/output_retention.{h,cpp}`（仅：评估结果的结构化输出与"自上次评估以来新增的 temp 产物"统计）、`src/app/dialogs/data_doctor_dialog.cpp`（仅在体检摘要中加入一条"可回收的临时产物"提示）；`tests/test_output_crypto_backend_probe.cpp`、`tests/test_download_center_restore.cpp`、`tests/cli_outputs_crypto.py`（扩展）与 `tests/CMakeLists.txt` 的注册行；`resources/translations/*.ts`；`docs/cli/outputs.md`、`docs/agent/output-retention.md`、`docs/security/export-encryption.md`（新增"后端可用性与决策所需事实"一节）；`.planning/outputs-phase5-availability-and-restore-202612/`
> **Read-only:** `.github/workflows/**`；`src/agent/mcp_http_bridge.{h,cpp}`、`src/agent/mcp_server.cpp`（MCP HTTP 的多会话与鉴权不在本 track）；`pi/**`、`vendor/**`；`src/core`、`src/gui`；`cmake/**`；`src/platform/digest.*`（→ 01）；`src/processing/CMakeLists.txt`、`src/app/CMakeLists.txt`、`cmake/SicnuDomains.cmake`（→ 02）
> **Baseline captured:** 2026-12-27 · `origin/master` = `12906c22f`（2026-12-27）· open PRs 0

## Mission

产物管理已经做到四期，第八波又把入口接通（`outputs pack` / `outputs unpack`、`--mcp-http`、桥接的 HTTP 客户端）。剩下的不是"再加一个功能"，而是三处**已经交付的东西在真实主机上不够可用**：

- **口令保护的导出包依赖系统 `openssl` 命令行工具。** Qt 没有分组密码，所以 #2873 把容器格式（`sicnu.export-vault/1`：PBKDF2 派生 + Encrypt-then-MAC）与加密后端分开，默认后端 `openssl-enc-aes-256-ctr` 调用系统的 `openssl`；工具不存在时命令以类型化错误退出（`MISSING_DEPENDENCY`，退出码 5）。问题在于用户只有在**打包进行到一半时**才发现这一点，错误信息只说"安装系统 openssl 工具或链接进程内加密后端"，没有告诉用户这台机器上到底缺什么、有哪些不加密的替代做法。是否引入进程内的密码库（OpenSSL::Crypto / libsodium 等）被 #2873 记为"需要人工决策的事项"（DECISIONS D-1），至今没有人把决策所需的事实（各候选的许可证、平台覆盖、包体增量、与 Qt 6.8 的兼容性）整理出来。
- **一次导出就是一个恢复点，但下载中心不把它当恢复点用。** 下载中心（三期）已经记录每次导出（目标目录、文件数、大小、状态）并支持打开目标、重跑、复制 manifest。缺的是"恢复"的语义：导出中途失败或被取消后，目标目录里留下半成品，历史记录却只显示"失败"；重新导出会生成新的时间戳子目录，旧目录无人清理；用户无法从一条历史记录直接判断"那个目录里的文件现在还完整吗"。
- **保留策略只能手动评估。** 四期的 `output_retention` 能对临时产物做 dry-run 与清理计划，但没有任何地方提示"现在有多少可回收的空间"——用户得自己想起来去运行评估。

做完之后：`outputs pack --check-backend` 在不接触任何用户数据的前提下报告本机后端是否可用、缺的是什么、以及三种可行的下一步；后端不可用时的失败信息包含同样的内容；下载中心新增"恢复点"视图——从历史记录校验既有导出、重新导出到同一目标、清理中断的导出；Data Doctor 的体检摘要里多一行"可回收的临时产物：N 个 / X MiB"；`docs/security/export-encryption.md` 新增一节，把加密后端选型所需的事实列成表，供维护者做决定。不新增依赖，不改变容器格式。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 12906c22f..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`（当前为 0，启动时复核）；重叠文件让位并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读前序记录：`.planning/outputs-encryption-and-mcp-http-202612/{DECISIONS.md,PR_BODY.md}`（D-1 加密原语选型的全文与"人工决策项"；「OUT_OF_SCOPE / 后续项」）、`.planning/wiring-debts-202612/PR_BODY.md`（接线后的真实 CLI 行为、`outputs --help` 的发现面约定）、`.planning/outputs-management-phase3-202612/PR_BODY.md`（下载中心与续传的设计）、`.planning/outputs-management-download/PR_BODY.md` 与 `.planning/outputs-phase4-publish-convert-202612/PR_BODY.md`（保留策略与归档的设计）；`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`、`docs/adr/0211-cli-error-contract-vs-agent-envelope-adapter.md`（退出码表）、`docs/adr/0217-export-vault-and-mcp-http.md`。
5. 后端现状写入 BASELINE.md：`output_crypto.h` 的后端接缝（`OutputCryptoBackend`、`kDefaultBackend`、错误枚举）；探测逻辑当前在打包流程的哪一步执行；本机 `openssl version` 的输出（若不存在则记录）；`outputs_crypto_commands.cpp` 中口令的来源（环境变量 `SICNU_EXPORT_VAULT_PASSWORD` 或交互输入——保持不变）。
6. 下载中心与导出流程盘点写入 BASELINE.md：`download_center_widget` 的历史记录 schema 与已有的动作；`output_export` 的发布流程（staging → 原子发布）在中途失败时留下什么；续传（三期）记录在哪、与下载中心历史是否打通。
7. 保留策略盘点写入 BASELINE.md：`output_retention` 的评估入口、返回结构、当前是否被 Data Doctor 或任何界面周期性调用；`data_doctor_dialog` 的体检摘要如何组装。
8. 决策所需事实的来源约定：加密后端候选的许可证、平台与包体信息**只从各项目的官方文档取**（Phase 0 列出将引用的页面地址），取不到的标 `not-verified`，不得凭记忆填写。
9. 落盘 `.planning/outputs-phase5-availability-and-restore-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/outputs-phase5-availability-and-restore-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立核对后端探测的时机、下载中心历史 schema 与保留策略的调用面）；#2 = Phase 6 对抗审查（P0/P1：`--check-backend` 与诊断输出是否可能泄漏口令或环境变量的值；"清理中断的导出"是否可能误删用户文件——判断依据必须是本产品写入的 manifest 或 staging 标记；"重新导出到同一目标"是否可能覆盖用户后来放入的文件；校验既有导出时对符号链接与路径穿越的处理）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + ADR 0211 + ADR 0217 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/outputs-phase5-availability-and-restore-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；收尾运行 `bash scripts/local-gate.sh --fast`（要求退出码 0）。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/tdd/SKILL.md` | 每个工作包先写失败用例（后端不可用、中断导出、可回收统计） | 1–4 |
| `.agents/skills/codebase-design/SKILL.md` | 恢复点作为导出流程与下载中心之间的接缝 | 2 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：容器格式与后端接缝不变（`sicnu.export-vault/1`、`OutputCryptoBackend`、`kDefaultBackend`）；`--check-backend` 的退出码：后端可用 → 0；不可用 → 5（与 `MISSING_DEPENDENCY` 一致），并在 stdout 输出一份 JSON（`sicnu.crypto-backend-status/1`：后端名、是否可用、缺失项、可选的下一步）；恢复点记录沿用下载中心的历史 schema，追加 `kind: restore-point` 与 `manifestPath` 字段（向后兼容，缺省视为普通导出记录）。
2. **失败项处置**：本机有 `openssl` → "后端不可用"的用例用伪造的 `PATH`（空目录）制造，并在 EVIDENCE.md 记录；本机没有 `openssl` → "后端可用"的用例标 `not-executed`；清理中断导出时目标目录里没有本产品写入的 manifest 或 staging 标记 → 拒绝清理并提示"该目录不是由导出创建"；重新导出到同一目标时目标目录里存在 manifest 之外的文件 → 不覆盖，改为导出到新的时间戳子目录并提示；Data Doctor 的可回收统计需要扫描工作目录 → 复用 `output_retention` 的评估入口，单次 ≤ 5 s，超时则该行显示"评估超时"。
3. **命名/编号**：子功能 `outputs pack --check-backend`；下载中心视图标签"恢复点 / Restore points"；历史记录字段 `kind`、`manifestPath`；CTest 名 `test_output_crypto_backend_probe`、`test_download_center_restore`；不新增 ADR（后端选型的事实表写进 `docs/security/export-encryption.md`，决策本身留给维护者）。
4. **资源与超时**：`--check-backend` ≤ 2 s；恢复点校验（对既有导出逐文件比对 sha256）≤ 60 s / 1,000 个文件；清理中断导出 ≤ 30 s；可回收统计 ≤ 5 s。
5. **对外动作**：口令只从环境变量或交互输入读取，`--check-backend` 与诊断输出中不得出现口令、环境变量的值或用户目录的完整路径；清理只针对本产品创建的导出目录；对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；查阅候选加密库的官方文档属于只读的网络访问。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节（进程内加密后端的引入、MCP HTTP 的多会话与鉴权）；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：**不新增任何第三方依赖**；不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 加密导出依赖系统 openssl | `src/processing/framework/output_crypto.h:12-13`："Qt has no block cipher, so the default backend shells out to the system `openssl` tool"；`:147` `kDefaultBackend[] = "openssl-enc-aes-256-ctr"`；`:78` `BackendUnavailable`；`src/cli/outputs_crypto_commands.cpp:6`："cipher backend (system openssl) unavailable → 5 MISSING_DEPENDENCY" |
| 引入密码库是待人工决策项 | `.planning/outputs-encryption-and-mcp-http-202612/DECISIONS.md` D-1："引入审计过的密码库（进程内 OpenSSL::Crypto / vcpkg openssl / libsodium）记为需要人工决策的事项"；PR #2873「后续项」："进程内审计密码库引入（DECISIONS D-1 人工决策项…）" |
| 错误信息不指明本机缺什么 | `src/cli/outputs_crypto_commands.cpp:114`："install the system openssl tool or link an in-process crypto bac…"——没有探测结果，也没有不加密的替代做法 |
| 下载中心已有的能力 | `src/agent/widgets/download_center_widget.h`：`recordExport`、`openTargetForRow`、`rerunRow`、`copyManifestForRow`、`loadHistory` / `saveHistory`；无校验既有导出、无清理、无恢复点语义 |
| 入口已接通 | PR #2878（已合入）：`outputs pack` / `unpack` 从真实 CLI 可达；发现面经无参调用时的 E-6 四元组 |
| 保留策略的评估入口已存在 | PR #2873 / #2740：`output_retention` 的 dry-run 与清理计划（`sicnu.retention-record/1`）；无界面提示可回收空间 |
| 容器格式的决策记录 | `docs/adr/0217-export-vault-and-mcp-http.md` |
| 开放 PR | `gh pr list --state open` → 空 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 后端可用性探测 | `outputs pack --check-backend`（JSON 诊断，退出码 0 / 5）；后端不可用时的失败信息包含探测结果与三种下一步；`test_output_crypto_backend_probe` |
| B | 恢复点记录 | `output_export` 在导出开始、完成、失败 / 取消三个时点写入带 `kind: restore-point` 的历史记录（含 manifest 路径与状态） |
| C | 下载中心的恢复点视图 | 校验既有导出（逐文件 sha256）、重新导出到同一目标（不覆盖外来文件）、清理中断的导出（仅限本产品创建的目录）；`test_download_center_restore` |
| D | 可回收产物提示与文档 | Data Doctor 摘要的"可回收的临时产物"；`docs/security/export-encryption.md` 新增"后端可用性与决策所需事实"（候选库的许可证、平台、包体、Qt 兼容性，取不到的标 `not-verified`）；两份既有文档更新 |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 后端 / 下载中心 / 保留策略三项盘点 + GOAL/BASELINE 落盘 | 24 |
| 1 | 工作包 A | 54 |
| 2 | 工作包 B | 56 |
| 3 | 工作包 C | 82 |
| 4 | 工作包 D | 48 |
| 5 | 测试收口 + 文档 + 认证（`local-gate --fast` 退出码 0） | 18 |
| 6 | 交叉复核（3 只读子代理） | 10 |
| 7 | 复核发现修复 + Rebase + PR | 8 |

## Required planning files

`.planning/outputs-phase5-availability-and-restore-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含后端现状、下载中心历史 schema、保留策略调用面）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. A：`build-dev/src/cli/sicnu_geo_rs_cli outputs pack --check-backend` → 退出码 ∈ {0, 5} 且 stdout 为合法 JSON（含 `backend`、`available`、`missing`、`next_steps`）；`ctest -R test_output_crypto_backend_probe -j1` → 100% passed（可用与不可用两种路径各一条，不可用的用伪造 `PATH` 制造）。
2. 口令不泄漏 → `rg -n -i 'SICNU_EXPORT_VAULT_PASSWORD' src/cli/outputs_crypto_commands.cpp` 的命中行均不把该环境变量的值写入 stdout / stderr / 日志（对抗审查逐行确认，结论写入 REVIEW_LOG）。
3. B：恢复点记录 → `ctest -R 'test_output_export|test_download_center' -j1` 中新增用例断言导出完成、失败、取消三种结局各写入一条带 `kind: restore-point` 的记录。
4. C：恢复点视图 → `ctest -R test_download_center_restore -j1` → 100% passed（校验通过、校验发现缺失文件、重新导出不覆盖外来文件、清理仅限本产品目录且拒绝外来目录）。
5. D：可回收提示 → Data Doctor 的离屏用例断言摘要含"可回收的临时产物"一行；文档 → `rg -n '决策所需事实' docs/security/export-encryption.md` → ≥ 1 命中，且表中的每一行要么有来源链接，要么标 `not-verified`。
6. 既有能力不受影响 → `ctest -R 'test_output_crypto|test_export_archive|test_output_catalog|cli_outputs|cli_outputs_crypto|test_output_retention' -j1` → 100% passed；`bash scripts/local-gate.sh --fast` → 退出码 0。
7. PR_BODY 写明「未使用 CI，验收全部来自本地命令」，并列出"后续项"节（进程内加密后端的引入、MCP HTTP 的多会话与鉴权）；`git diff --name-only origin/master -- .github` → 无输出；`git diff --name-only origin/master -- vendor pi cmake` → 无输出。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/outputs-phase5-availability-and-restore-202612/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/outputs-phase5-availability-and-restore-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-outputs-phase5-availability-and-restore-202612 -b zcode/outputs-phase5-availability-and-restore-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/outputs-phase5-availability-and-restore-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。
4. 每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/outputs-phase5-availability-and-restore-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/outputs-phase5-availability-and-restore-202612 --title "feat: 产物管理五期 —— 加密导出的后端探测、下载中心恢复点与可回收产物提示" --body-file .planning/outputs-phase5-availability-and-restore-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
