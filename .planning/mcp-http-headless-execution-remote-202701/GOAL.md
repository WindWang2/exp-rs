# GOAL — 04 · 增加功能：远程产物通道端到端 —— 无头 HTTP 会话可执行算法 · 桥接侧远程端点 · 推送的真实一腿

/goal  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/mcp-http-headless-execution-remote-202701` (worktree `../exp-rs-mcp-http-headless-execution-remote-202701`, off `origin/master`)
> **Mode:** unattended long-running epic. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 本 track 处理 #3037（进程内 TLS 与通知推送网络化）正文里如实申报的一个**平台缺口**：在无头 HTTP 模式下，经任务中心派发的算法任务"永不完成"。也就是说，远程客户端现在可以加密地连上来、可以订阅、可以下载已有产物，但**让它跑一个算法却拿不到结果**。**默认配置的行为不变**（stdio 形态逐字节不变；HTTP 形态的监听、鉴权、会话与网络姿态不变）。**不运行全量快速套件**，只跑定向测试。**启动条件**：同批 01（两条未经编译的合入的落地验证与修复）已合入主干——#3050 改过 `src/agent` 下 5 个文件与 `src/agent_ops/task_center_executor.cpp`。
> **Write scope:** `src/processing/framework/task_center*.{h,cpp}`、`src/processing/framework/tool_call_dispatcher*.{h,cpp}`、`src/processing/framework/processing_job_adapter*.{h,cpp}`（仅无头执行路径相关的段落）；`src/jobs/**`（仅工作线程的启动与排空相关段落）；`src/agent/mcp_server.{h,cpp}` 与 `src/agent/mcp_http_bridge.{h,cpp}`（仅每会话实例在无头宿主下执行任务所需的接线）；`src/app/main.cpp`（仅 `--mcp-http` 段的宿主接线）；`pi/mcp_bridge.ts`（远程端点的接纳规则）、`pi/exp-rs-spatial.ts`（仅当文档化样例的接线需要）、`pi/test/r50_headless_execution_e2e.test.mjs`（新）、`pi/README.md`；`data/` 下 `run_workflow` 的文档化样例（仅当样例本身需要修正）；`scripts/pi_p4_acceptance.py`（新增一行验收矩阵）；`docs/development/pi-product-agent/{acceptance-runbook.md,implementation-ledger.md}`；`docs/adr/0227-mcp-http-headless-execution.md`（新；编号固定为 0227——同批 03 预占 0226）；`docs/headless/README.md`、`docs/agent/mcp-resources.md`、`docs/security/network-boundaries.md`；`tests/**`（新增与修改的用例；`tests/CMakeLists.txt` 只追加本 track 的注册行）；`.planning/mcp-http-headless-execution-remote-202701/`
> **Read-only:** `.github/workflows/**`；同批其它 track 的文件（Phase 0 取清单）：`scripts/local-gate.sh`、`scripts/dev/affected_targets.py`、`cmake/**`（→ 01、02）；`src/app/main_window.*`、`src/app/session/**`（→ 03）；`src/gui/raster/**`（→ 05）；`src/agent/mcp_http_tls.*`、`src/agent/mcp_http_auth.*`（TLS、令牌、作用域、轮换、上限、节流——本 track 不改其语义）；`src/agent/tool_catalog/**`；`pi/product-runtime/**`、`vendor/**`、`src/core`、`src/gui`
> **Baseline captured:** 2027-01-01 · `origin/master` = `6d6d8ddb9`（2027-01-01）· open PRs 0 · `--mcp-http` 宿主：`src/app/main.cpp:630-790`；桥接侧 HTTP 客户端只接受回环地址（`pi/mcp_bridge.ts:168`）

## Mission

远程产物通道已经具备全部"连接层"零件：多会话与令牌（#3017）、作用域 / 轮换 / 上限 / Origin（#3024）、进程内 TLS 与通知推送（#3037）。#3037 在正文顶部如实申报了它没能跑通的那一腿：

> **诚实申报（gate 5 子句部分未达成）**：真实进程的"产物提交 → `notifications/*` 送达"腿 **not-executed**——MCP 表面上可触达的提交路径（`rs:radiometric_calibration` / `rs:cn_product_import` / `run_workflow`）全部经 Task Center 异步执行，实测在无头 HTTP 模式下派发任务永不完成（平台缺口，属 Task Center/ExecutionPlane，不在本 track Write scope）。

它的证据文件写得更具体："`rs:radiometric_calibration` / `rs:cn_product_import` 的派发任务在无头 HTTP 模式下**永不完成**（75 s 内 imports/ 目录始终为空、任务不落地），`run_workflow` 的最小管线定义被校验器拒绝且文档化的可运行样例无法在 budget 内收敛"。

同一份正文的后续项里还有一条把远程客户端挡在门外：**桥接侧的非回环端点**——"`EXP_RS_MCP_HTTP` 仍只接受 loopback（http/https 同规则）；远程 Pi 客户端经 SSH 隧道 / 端口转发后仍表现为 loopback"。服务端早已可以带令牌监听非回环地址，客户端却连不上。

所以"远程会话提交一个算法、拿到产物"这条链目前缺三处：

| # | 缺口 | 完成标志 |
| --- | --- | --- |
| E1 | 无头 HTTP 会话里经任务中心派发的任务不完成 | 根因定位并修复；HTTP 会话里 `rs:radiometric_calibration` 在有限时间内返回类型化结果并落地产物 |
| E2 | `run_workflow` 文档化的最小样例不收敛 | 修正样例或校验器；文档化样例在无头 HTTP 模式下收敛 |
| E3 | 桥接侧不接纳非回环端点 | `https://<非回环主机>:<端口>` 在给出 CA 文件时被接纳；明文非回环仍被拒 |
| E4 | 推送的真实一腿没有端到端证据 | 真实进程 + 真实桥接：提交算法 → 任务完成 → `notifications/*` 送达 → `resources/read` 取回产物字节 |

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 6d6d8ddb9..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF 或 TLS 握手超时，同一命令重试 3 次；仍失败才改用无认证 REST。全部失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。每个路径列入 BASELINE.md 的 `OWNED_BY_OPEN_PR` 表；同批 01 若仍开放且改动了本 track 的文件 → 等它合入后再动这些文件。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读规范与记录：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`、`.agents/skills/domain-modeling/ADR-FORMAT.md`；`gh pr view 3037`（顶部申报、「后续项」）与 `.planning/mcp-http-tls-and-push-202612/EVIDENCE.md`（关于无头派发不完成的那几行记录、r49 的覆盖范围）；`docs/adr/0217-export-vault-and-mcp-http.md`、`docs/adr/0222-mcp-http-sessions-and-auth.md`、`docs/adr/0225-mcp-http-tls-and-push.md`；`docs/headless/README.md` 的 `--mcp-http` 一节与 `pi/README.md` 的 HTTP transport 一节；`docs/development/pi-product-agent/acceptance-runbook.md`。
5. **两种宿主形态的并排对照**写入 BASELINE.md：stdio 形态（`McpServer::start()` 所做的全部事情）与 HTTP 形态（`src/app/main.cpp:630-790`：`McpServer::installWorkspaceSandbox()`、`DataManager`、`WorkspaceService`、治理库、`TaskCenter::instance().setCatalog(...)`（:669）、`bridge.setServerSetup(...)`（:728，为每个会话实例装入数据源与 agent-ops 驱动）、`ProcessingJobAdapter::registerProcessingJobExecutor()`（:744）、`bridge.listen()`（:762）、`app->exec()`（:786））逐项对照——HTTP 宿主少做了什么、多做了什么；每会话一个 `McpServer` 实例（ADR 0222）时，任务中心、作业引擎、进度回报与取消分别绑定在哪个对象上。
6. **复现基线**写入 BASELINE.md：在当前主干上按 #3037 记录的方法复现——以 `--mcp-http 0` 启动真实进程，经桥接提交 `rs:radiometric_calibration`（输入为用例内生成的小栅格），记录 75 秒内任务状态、产物目录与进程 stderr；同时在 stdio 形态（`--mcp`）提交同一请求作为对照，记录它是否完成、耗时多少。再对 `run_workflow` 复现"最小管线定义被校验器拒绝"的原文与"文档化样例不收敛"的现象。
7. **任务执行链的调用图**写入 BASELINE.md：从 MCP 工具调用 → `ToolCallDispatcher` → `TaskCenter` → `JobEngine` → 执行器 → 进度 / 完成 / 取消回报 → MCP 结果或通知，逐个记下文件与函数；标出其中依赖"某个对象已被启动"或"某个线程在跑事件循环"的环节。
8. **桥接侧现状**写入 BASELINE.md：`pi/mcp_bridge.ts` 中 `HTTP_LOOPBACK_HOSTS`（:168）与 URL 接纳规则、`EXP_RS_MCP_HTTP_CA_FILE` 的用法、"DECISIONS D-8 keeps the client loopback-only for both schemes" 的原始理由（在 `.planning/mcp-http-tls-and-push-202612/DECISIONS.md`）；`docs/headless/README.md:140-143` 的一段写着"the entry takes no address argument — it always binds `127.0.0.1` … refuses any non-loopback bind"——与 `--mcp-http-host` 已存在的事实不符，记为文档漂移。
9. **宿主网络事实**写入 BASELINE.md：本机是否有非回环地址（`ip -o addr` 或等价命令）；这决定远程形态的端到端用例能否在本机执行。
10. ADR 编号复核：`ls docs/adr` 确认 0226、0227 未被占用；本 track 固定使用 0227。
11. 落盘 `.planning/mcp-http-headless-execution-remote-202701/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/mcp-http-headless-execution-remote-202701/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作包，按已完成工作包走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立复核两种宿主形态的对照表与复现基线）；#2 = 对抗审查 + 终审（P0/P1：修复是否只在 HTTP 形态下启动了执行面而在退出时没有排空在途任务；多个会话并发提交任务时取消与进度是否串到别的会话；只读令牌能否借新的执行路径触达写操作；会话 `DELETE` 时在途任务的去向；桥接侧接纳非回环端点后，主机名校验与 CA 固定是否仍然成立、明文回环之外是否仍有任何被接纳的路径）；#3 = Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + ADR 0222 / 0223 / 0225 的默认姿态与安全条款 + MCP 规范 + 本文 Completion gate 逐条核验 + 证据正则的匹配数核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，不触发任何 dispatch 作业，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/mcp-http-headless-execution-remote-202701/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: `CMakePresets.json` 的 `linux-dev` 预设——`cmake --preset linux-dev && cmake --build --preset linux-dev`，产物在 `.build/linux-dev`；Windows 为 `pwsh -File scripts/build.ps1 -Test`。**严禁在仓库内新建 `build`、`build-*`、`cmake-build-*` 目录。** `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028)。端到端用例需要 `sicnu_geo_rs` 可执行文件——只构建它与相关测试所需的目标。
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. **同一构建树上同时只运行一个 ctest。**
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；Node 侧 `node --test pi/test/r45_c_http_transport.test.mjs pi/test/r47_http_auth.test.mjs pi/test/r48_http_network_posture_e2e.test.mjs pi/test/r49_http_tls_push.test.mjs pi/test/r50_headless_execution_e2e.test.mjs` 与 `node --test pi/test/no_drift.test.mjs`；**不运行全量快速套件**（不调用 `scripts/dev/run_fast_suite.py`）；收尾运行 `bash scripts/local-gate.sh --fast`（退出码 0；并把本 track 新增的全部测试目标经 `--targets` 交给门禁构建，或逐个显式构建）。**证据正则先验匹配**：凡以 `ctest -R` 为证据，先 `ctest -N -R <pattern>` 并把匹配数写入 EVIDENCE.md；匹配数为 0 的"通过"不算证据；Catch2 二进制按用例名注册，新增测试目标登记时带 `TEST_PREFIX <目标名>::`，对它们不得使用 `^test_x$`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | E1 的根因定位（HTTP 宿主与 stdio 宿主的差异）；E2 的样例不收敛 | 0–2 |
| `.agents/skills/tdd/SKILL.md` | 执行面、桥接端点、端到端每一项先写失败用例 | 1–4 |
| `.agents/skills/domain-modeling/SKILL.md` | ADR 0227 的体例 | 5 |
| `.agents/skills/code-review/SKILL.md` | 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | `tests/CMakeLists.txt`、`.gitignore`、`pi/mcp_bridge.ts` 的 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：stdio 形态的桥接与宿主行为逐字节不变；HTTP 形态的监听、鉴权、作用域、轮换、上限、节流、TLS 的语义不变；HTTP 会话内一次算法执行的返回结构与 stdio 形态下同一请求的返回结构相同；桥接侧：`https://` 且设置了 `EXP_RS_MCP_HTTP_CA_FILE` 时接纳非回环主机（主机名经解析后校验证书），`http://` 仍只接纳回环；验收矩阵新行 `mcp_http_headless_execution`。
2. **失败项处置**：E1 的根因在宿主接线（HTTP 宿主少启动了执行面或某个服务）→ 在 `src/app/main.cpp` 的 `--mcp-http` 段补齐，做法照 stdio 的 `start()`，不在桥里新造权威；根因在每会话实例与任务中心的绑定（例如进度 / 完成回报挂在了进程级的单例上）→ 让回报回到发出请求的会话实例；根因在任务中心或作业引擎本身 → 修在 `src/processing/framework/task_center*` 或 `src/jobs/**`，并保证 stdio 形态的既有测试不变通过；退出时在途任务 → 排空（有上限，默认 5 秒），超时的任务被取消并记录；E2 → 文档化样例与校验器以"样例能在无头 HTTP 模式下 30 秒内收敛"为准对齐：样例写错的改样例，校验器误拒的改校验器并配用例；E3 → 主机名不做白名单，安全性由"必须 TLS + 必须固定 CA"保证；证书主机名校验照 Node `https` 的既有规则；宿主没有非回环地址 → 远程形态的端到端用例标 `not-executed` 并在 PR_BODY 列出，不得计为通过。
3. **命名/编号**：端到端用例文件 `pi/test/r50_headless_execution_e2e.test.mjs`；新增 C++ 用例并入任务中心与桥接的既有测试文件或新建 `tests/test_mcp_http_headless_execution.cpp`；ADR 文件名固定 `docs/adr/0227-mcp-http-headless-execution.md`。
4. **资源与超时**：HTTP 会话内单次算法执行 ≤ 60 秒（小栅格）；端到端用例整体 ≤ 240 秒；单个 C++ 网络用例 ≤ 10 秒；超时记 EVIDENCE.md 并重试一次。
5. **对外动作**：测试只连接本机（回环与本机的非回环地址）；测试令牌与证书为测试内生成的临时材料；日志、错误响应、证据文件中不得出现密钥或令牌字节；对 origin 只读 `git fetch`；push 仅在 runbook 第 6 步；不发布、不上传。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节（OAuth / MCP 规范的 Resource Server 形态；证书的自动轮换；HTTP/2；服务端事件缓冲与可靠补发；Pi 默认后端切换）；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖；不自创加密算法。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 无头 HTTP 模式下任务不完成 | PR #3037（MERGED 2027-01-01）正文顶部："MCP 表面上可触达的提交路径（`rs:radiometric_calibration` / `rs:cn_product_import` / `run_workflow`）全部经 Task Center 异步执行，实测在无头 HTTP 模式下派发任务永不完成（平台缺口，属 Task Center/ExecutionPlane，不在本 track Write scope）"；`.planning/mcp-http-tls-and-push-202612/EVIDENCE.md`："75 s 内 imports/ 目录始终为空、任务不落地"、"`run_workflow` 的最小管线定义被校验器拒绝且文档化的可运行样例无法在 budget 内收敛" |
| 桥接侧只接纳回环 | PR #3037「后续项」："桥接客户端的非回环端点：`EXP_RS_MCP_HTTP` 仍只接受 loopback（http/https 同规则）；远程 Pi 客户端经 SSH 隧道/端口转发后仍表现为 loopback"；`pi/mcp_bridge.ts:168`：`const HTTP_LOOPBACK_HOSTS = new Set(["127.0.0.1", "localhost", "[::1]", "::1"]);`；`:137`：`export const HTTP_CA_FILE_ENV = "EXP_RS_MCP_HTTP_CA_FILE";` |
| HTTP 宿主的现有接线 | `src/app/main.cpp`：`if (mcpMode \|\| mcpHttpMode)`（:630）→ `McpServer::installWorkspaceSandbox()`（:636）→ `DataManager`（:639）→ `WorkspaceService`（:643）→ `TaskCenter::instance().setCatalog(...)`（:669）；HTTP 段：`bridge.setServerSetup(...)`（:728，`server->setDataManager(...)`、`server->setAgentOpsDriver(...)`）→ `ProcessingJobAdapter::registerProcessingJobExecutor()`（:744）→ `bridge.listen(...)`（:762）→ `app->exec()`（:786） |
| 文档漂移 | `docs/headless/README.md:140-143`："The entry takes no address argument — it always binds `127.0.0.1`, and the underlying `McpHttpBridge` refuses any non-loopback bind"——而 `--mcp-http-host` 自 #3017 起已存在 |
| 现有验收行与测试 | `scripts/pi_p4_acceptance.py` 的行：`sdk_model_compatible`、`p4_real_stepfun`、`default_enforcement`、`ndvi`、`cancel_fault`、`offline_relocation`、`deps_licenses`、`mcp_http_network_posture`、`mcp_http_tls_push`、`regression`；`pi/test/r49_http_tls_push.test.mjs` 的真实进程用例覆盖"TLS 握手 + initialize + tools/list + subscribe + DELETE + 二次 initialize"，不含算法执行 |
| ADR 编号 | `ls docs/adr` 当前最高 0225；0227 由本 track 使用，0226 预留给同批 03 |
| 开放 PR 与 issue | `gh pr list --state open` → 0 条；`gh issue list --state open` → 仅 #2857 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A（E1） | 无头 HTTP 会话的执行面 | 根因记录（两种宿主形态的差异点）；修复；C++ 用例：HTTP 会话内提交 `rs:radiometric_calibration` 返回类型化结果并落地产物；退出时排空在途任务 |
| B（E2） | `run_workflow` 文档化样例收敛 | 样例与校验器对齐；用例证明样例在无头 HTTP 模式下 30 秒内收敛 |
| C（E3） | 桥接侧远程端点 | `https://` + CA 文件 → 接纳非回环主机；`http://` 非回环仍被拒；Node 用例；`docs/headless/README.md` 漂移段修正 |
| D（E4） | 端到端真实一腿 | `pi/test/r50_headless_execution_e2e.test.mjs`：真实进程（TLS + 令牌）+ 真实桥接 → 提交算法 → 任务完成 → `notifications/*` 送达 → `resources/read` 取回产物字节；远程形态变体（本机非回环地址）；验收矩阵新行 |
| E | 文档与 ADR | ADR 0227；运行手册与台账；`mcp-resources.md`；`network-boundaries.md` 的入口说明 |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 宿主形态对照 + 复现基线 + 调用图 + 桥接现状 + GOAL/BASELINE 落盘 | 30 |
| 1 | 工作包 A（E1） | 96 |
| 2 | 工作包 B（E2） | 40 |
| 3 | 工作包 C（E3） | 44 |
| 4 | 工作包 D（E4） | 56 |
| 5 | 工作包 E + 认证（最终 rebase 后重新构建并运行本 track 全部新增测试目标；`local-gate --fast`） | 20 |
| 6 | 交叉复核（3 只读子代理） | 36 |
| 7 | 复核发现修复 + Rebase + PR | 38 |

## Required planning files

`.planning/mcp-http-headless-execution-remote-202701/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含宿主形态对照表、复现基线、调用图、桥接现状、宿主网络事实、`OWNED_BY_OPEN_PR` 表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 默认姿态不变 → `ctest -N -R 'test_mcp_http_bridge|test_mcp_http_auth|test_mcp_http_sessions|test_mcp_http_entry|test_mcp_http_network_posture|test_mcp_http_tls'` 匹配数不少于基线，运行 100% passed，既有用例体未被改写；`node --test pi/test/r45_c_http_transport.test.mjs pi/test/r47_http_auth.test.mjs pi/test/r48_http_network_posture_e2e.test.mjs pi/test/r49_http_tls_push.test.mjs` → 失败数 0；`node --test pi/test/no_drift.test.mjs` → 退出码 0。
2. E1 → BASELINE.md 记有根因（指到文件与函数，并说明 stdio 形态为何不受影响）；`ctest -N -R 'headless_execution'` 匹配数 ≥ 4，运行 100% passed；其中用例证明：HTTP 会话内提交 `rs:radiometric_calibration` 在 60 秒内返回类型化结果、产物落在工作区、退出时在途任务被排空或取消且进程正常退出。
3. E2 → 用例证明 `run_workflow` 的文档化样例在无头 HTTP 模式下 30 秒内收敛并落地产物；`rg -n '<样例文件名>' docs/headless/README.md docs/agent/mcp-resources.md` 至少一处指向该样例。
4. E3 → `node --test` 中：`https://<非回环主机>:<端口>` + CA 文件 → 接纳并发起请求；`http://<非回环主机>` → 类型化拒绝；`https://` 缺 CA 文件 → 类型化拒绝且未发起请求（输出粘入 EVIDENCE.md）；`docs/headless/README.md` 中不再有"always binds `127.0.0.1`""refuses any non-loopback bind"两句。
5. E4 → `node --test pi/test/r50_headless_execution_e2e.test.mjs` → 退出码 0；回环形态的端到端用例**未跳过**（EVIDENCE.md 粘贴用例名与耗时）；远程形态用例在本机有非回环地址时**未跳过**，否则标 `not-executed` 并在 PR_BODY 列出。
6. 会话隔离与权限不回退 → 用例断言：只读令牌提交算法得到类型化的越权错误且任务未被创建；两个并发会话各自的进度与结果只回到各自的通道。
7. 矩阵与文档 → `python3 scripts/pi_p4_acceptance.py --preflight --json` 的输出含新行 `mcp_http_headless_execution` 且状态与第 5 条一致；`test -s docs/adr/0227-mcp-http-headless-execution.md` → exit 0。
8. 新增测试确实被编译并运行 → PR_BODY 列出本 track 新增的全部测试目标；对其中每一个，EVIDENCE.md 有"最终 rebase 之后：构建退出码 0"与"`ctest -N -R '<目标>::'` 匹配数 ≥ 1、运行 100% passed"的记录。
9. 门禁与声明 → `bash scripts/local-gate.sh --fast` → 退出码 0（摘要粘入 EVIDENCE.md）；PR_BODY 写明「未使用 CI，验收全部来自本地命令」并保留"后续项"节；`git diff --name-only origin/master -- .github` → 无输出；EVIDENCE.md 中不出现 `run_fast_suite.py`。
10. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/mcp-http-headless-execution-remote-202701/REVIEW_LOG.md` → 0。
11. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/mcp-http-headless-execution-remote-202701/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-mcp-http-headless-execution-remote-202701 -b zcode/mcp-http-headless-execution-remote-202701 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/mcp-http-headless-execution-remote-202701/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
4. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/mcp-http-headless-execution-remote-202701`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/mcp-http-headless-execution-remote-202701 --title "feat(mcp): 远程产物通道端到端 —— 无头 HTTP 会话可执行算法、桥接侧远程端点、推送的真实一腿（ADR 0227）" --body-file .planning/mcp-http-headless-execution-remote-202701/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（根因需要重新设计执行面而无法在预算内完成——此时至少交付根因记录与复现用例、push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、根因记录、失败步骤原文、退出码），向用户报告后停止。
