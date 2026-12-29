# GOAL — 04 · 生成的文件管理与下载：MCP HTTP 传输的多会话与鉴权（从"本机单用户"到"受控网络访问"）

/goal  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/outputs-mcp-http-sessions-auth-202612` (worktree `../exp-rs-outputs-mcp-http-sessions-auth-202612`, off `origin/master`)
> **Mode:** unattended long-running epic. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 本 track 扩大网络暴露面（从"仅回环、单会话、无鉴权"到"可配置监听地址、多会话、令牌鉴权"），**默认配置的安全姿态不变**：不显式开启时行为与现在逐字一致。所有网络测试只连接 loopback。
> **Write scope:** `src/agent/mcp_http_bridge.{h,cpp}`（多会话表、鉴权、会话上限与空闲回收）；`src/agent/mcp_http_auth.{h,cpp}`（新，Qt-free 核心：令牌的解析与常量时间比较、配置校验）；`src/agent/mcp_http_limits.h`（新：上限常量——会话数、请求体、头部、空闲超时）；`src/app/main.cpp`（仅 `--mcp-http` 的参数解析扩展：`--mcp-http-host <addr>`、`--mcp-http-token-file <path>`、`--mcp-http-max-sessions <n>`；默认值保持现状）、`src/cli/main_cli.cpp`（仅当需要同等的参数透传时）、`src/cli/cli_commands.cpp`（**若仍被开放 PR #3002 改动则不碰**——Phase 0 核对）；`pi/mcp_bridge.ts`、`pi/exp-rs-spatial.ts`（仅 HTTP 分支：`EXP_RS_MCP_HTTP` 之外新增 `EXP_RS_MCP_HTTP_TOKEN_FILE` 的读取与 `Authorization` 头；stdio 路径不变）、`pi/test/r47_http_auth.test.mjs`（新）、`pi/README.md`（HTTP 传输一节）；`tests/test_mcp_http_auth.cpp`、`tests/test_mcp_http_sessions.cpp`（新）、`tests/test_mcp_http_bridge.cpp`、`tests/test_mcp_http_entry.cpp`（扩展）与 `tests/CMakeLists.txt` 的注册行；`docs/agent/mcp-resources.md`、`docs/headless/README.md`、`docs/security/network-boundaries.md`（新增"MCP HTTP 传输"一节：威胁模型、默认姿态、开启网络访问时的必做项）；`docs/adr/0222-mcp-http-sessions-and-auth.md`（新；编号以 Phase 0 复核为准）；`.planning/outputs-mcp-http-sessions-auth-202612/`
> **Read-only:** `.github/workflows/**`；开放 PR #3002、#3015 改动的文件（Phase 0 取清单）；`src/agent/mcp_server.{h,cpp}`（MCP 服务端协议实现——本 track 仍只通过它既有的 transport seam 驱动，不改）；`pi/product-runtime/**`、`vendor/pi/**`；`src/core`、`src/gui`；`cmake/**`（→ 01、#3015）；`src/**/CMakeLists.txt`（新文件注册到 `src/agent/CMakeLists.txt` 时只追加自己的行——若该文件被 #3002 改动则等其合入）
> **Baseline captured:** 2026-12-28 · `origin/master` = `535b0b2ba`（2026-12-28）· open PRs 2（#3002、#3015）

## Mission

MCP 的 Streamable HTTP 传输已在第七、八波落地：`McpHttpBridge`（一个 `QTcpServer`，在同一端点上接受 POST / GET / DELETE，经 `McpServer` 既有的 transport seam 驱动它）、`--mcp-http <port>` 入口、桥接侧的 HTTP 客户端（`EXP_RS_MCP_HTTP`）。它的安全姿态是头文件里写明的——"**仅本机回环**：`listen()` 拒绝任何非回环地址；**同一时刻单个客户端会话**；**有意不做鉴权**——网络化 / 带鉴权的传输是后续 track"。#3013（产物管理五期）把"MCP HTTP 的多会话与鉴权"列为后续项。

这条后续项之所以重要，是因为它挡着两件事：**远程与多客户端**（一台机器上的服务被多个 Pi 会话或别的 MCP 客户端共用同一个执行权威——stdio 形态下每个会话独占一个进程、各有一套内存里的 DataManager 与 Task Center）和 **产物下载通道的网络化**（`resources/read` 目前只能经 stdio 或本机回环到达客户端）。

做完之后：`McpHttpBridge` 支持多会话（每个 `Mcp-Session-Id` 对应独立的会话状态，上限可配、空闲回收）与令牌鉴权（`Authorization: Bearer <token>`，令牌来自运行时指定文件或环境变量，常量时间比较，不落日志）；监听地址仍默认 `127.0.0.1`，**只有同时显式给出非回环地址与令牌来源时才允许监听非回环地址**——缺任一项即拒绝启动并给出原因；Origin 校验、会话 id 校验等既有防护保留；桥接侧在 HTTP 分支下可携带令牌；一份 ADR 记录默认姿态与开启网络访问的条件；`docs/security/network-boundaries.md` 把这个新入口登记进既有的"入口 × 策略 × 上限"表。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 535b0b2ba..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF 或 TLS 握手超时，同一命令重试 3 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。#3002 与 #3015 的路径列入 `OWNED_BY_OPEN_PR` 表；本文 Write scope 与之重叠的文件（最可能是 `src/agent/mcp_server.cpp`、`src/cli/cli_commands.cpp`、`src/agent/CMakeLists.txt`、`tests/CMakeLists.txt`）——`mcp_server.cpp` 本就只读；其余文件上本 track 的改动限于一处参数透传或若干注册行，若该文件在开放 PR 中则等其合入后再落笔。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读规范与记录：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；`src/agent/mcp_http_bridge.h` 全文（既有的安全姿态注释、`Options`、`listen()`、`sessionId()`、`sessionStarted` / `sessionEnded`）与 `mcp_http_bridge.cpp`（863 行——请求解析、Origin 校验、会话 id 的铸造与校验、SSE 流、`DELETE`）；`.planning/outputs-encryption-and-mcp-http-202612/DECISIONS.md`（D-7：为什么不改 `mcp_server`）与 `.planning/wiring-debts-202612/PR_BODY.md`（接线后的入口行为）；`.planning/outputs-phase5-availability-and-restore-202612/PR_BODY.md`「后续项」；`docs/security/network-boundaries.md`（既有的入口 × 策略 × 上限表——本 track 要把新入口登记进去）；`docs/adr/0217-export-vault-and-mcp-http.md`；MCP 规范 Streamable HTTP 传输的安全章节（Origin 头校验、会话 id 绑定、`MCP-Protocol-Version` 头）粘入 BASELINE.md。
5. 现状盘点写入 BASELINE.md：`McpServer` 被桥接驱动的 seam 列表（哪些是虚函数的帧发射、哪个是受保护的请求入口）；一个 `McpServer` 实例持有多少进程级状态（DataManager、Task Center 的引用、订阅表）——这决定"多会话"是**多个会话共享同一个 `McpServer`**，还是**每个会话一个 `McpServer` 实例**；现有三个测试文件各自覆盖了什么。
6. 令牌来源的约定写入 DECISIONS.md：令牌文件（权限须为仅属主可读写，否则拒绝使用并报错）与环境变量两种来源；令牌的最小长度；文件变化是否热加载（默认不热加载，重启生效）。
7. ADR 编号复核：`ls docs/adr` 取当前最高号（基线为 0221），本 track 取其后的第一个空号。
8. 落盘 `.planning/outputs-mcp-http-sessions-auth-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/outputs-mcp-http-sessions-auth-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立核对 `McpServer` 的 seam 与进程级状态、现有测试覆盖面、与开放 PR 的交集）；#2 = Phase 6 对抗审查（P0/P1：鉴权绕过——`Authorization` 头的多种写法、大小写、重复头、HTTP/1.0 与分块编码下的解析差异；常量时间比较是否真的常量时间；令牌是否可能进入日志、错误响应、崩溃记录或诊断包；"非回环地址必须同时有令牌"是否可被绕过——例如 `0.0.0.0` 的别名、IPv6 的 `::`、主机名解析到回环再绑定；多会话下会话 id 的碰撞与固定、一个会话的 `DELETE` 是否可能终止另一个会话、会话表是否可被未鉴权请求撑满；共享 `McpServer` 时一个会话的取消 / 订阅是否泄漏到另一个会话；Origin 校验在 DNS 重绑定下的有效性）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + MCP 规范 + `docs/security/network-boundaries.md` 的既有格式 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/outputs-mcp-http-sessions-auth-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；Node 侧 `node --test pi/test/r45_c_http_transport.test.mjs pi/test/r47_http_auth.test.mjs` 与 `node --test pi/test/no_drift.test.mjs`；收尾运行 `bash scripts/local-gate.sh --fast`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/tdd/SKILL.md` | 鉴权、会话上限、绑定守卫每一项先写失败用例（含对抗用例） | 1–4 |
| `.agents/skills/codebase-design/SKILL.md` | 鉴权核心作为 Qt-free 深模块；桥接只做解析与分派 | 1 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：默认值——监听地址 `127.0.0.1`、无鉴权、单会话（与现状逐字一致）；新参数——`--mcp-http-host <addr>`、`--mcp-http-token-file <path>`、`--mcp-http-max-sessions <n>`（1–64）；桥接侧环境变量——`EXP_RS_MCP_HTTP`（已有）、`EXP_RS_MCP_HTTP_TOKEN_FILE`；上限常量集中在 `src/agent/mcp_http_limits.h`；ADR 编号取 `ls docs/adr` 当前最高号之后的第一个空号（文件名以 Phase 0 复核为准）。
2. **失败项处置**：`McpServer` 的进程级状态使"共享一个实例"不安全 → 采用"每个会话一个 `McpServer` 实例"并在 DECISIONS.md 记录两种方案的取舍与内存代价；反之若其状态可安全共享 → 共享并记录；令牌文件权限过宽（非 Windows 上对属主之外可读）→ 拒绝使用并退出非零，Windows 上只校验文件存在与非空（ACL 检查标 `not-executed` 并说明）；令牌短于最小长度 → 拒绝启动；非回环地址但未给令牌来源、或给了令牌来源但地址仍是回环之外的三种非法组合 → 拒绝启动并在 stderr 给出所缺项；热加载 → 默认不做；某新测试需要的网络条件在本机不可用（如 IPv6）→ 该用例按环境事实条件跳过并写明。
3. **命名/编号**：类 `McpHttpAuth`（`src/agent/mcp_http_auth.{h,cpp}`）；`McpHttpBridge::Options` 新增 `host`、`tokenSource`、`maxSessions`、`idleTimeoutMs` 字段；CTest 名 `test_mcp_http_auth`、`test_mcp_http_sessions`；ADR `docs/adr/0222-mcp-http-sessions-and-auth.md`（编号以 Phase 0 复核为准）。
4. **资源与超时**：单会话空闲超时默认 30 分钟；会话数上限默认 1（显式开启多会话时取给定值）；请求体上限沿用既有常量；鉴权失败响应 ≤ 10 ms 内返回（不区分"令牌错误"与"会话不存在"的细节）；SSE 空闲关闭沿用既有 90 s。
5. **对外动作**：测试只连接 loopback；令牌只从文件或环境变量读取，不接受命令行明文；日志、错误响应、诊断包中不得出现令牌或其任何前缀；对 origin 只读 `git fetch`；push 仅在 runbook 第 6 步；不把任何真实令牌写入证据文件。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节（TLS 终止——本 track 只提供明文 HTTP 之上的令牌鉴权，传输加密留给反向代理或后续 track，并在文档中写明；OAuth 等更完整的鉴权方案；`resources/subscribe` 的网络化推送）；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖；常量时间比较用 Qt 的 `QMessageAuthenticationCode` 或自写的按字节异或累加比较（配测试证明与比较顺序无关），**不自创加密算法**。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| HTTP 传输已落地 | PR #2873（`McpHttpBridge`）、#2878（`--mcp-http` 入口、桥接 HTTP 客户端 r45）；`src/app/main.cpp:178-201`：`--mcp-http <port>`（`0` = 随机端口，端口以一行 JSON 公告；只接受十进制数字、范围 0..65535；"Loopback-only by design — this entry takes no address argument"） |
| 当前的安全姿态是"仅回环、单会话、无鉴权" | `src/agent/mcp_http_bridge.h:9-17`："listens on 127.0.0.1 only: listen() rejects any non-loopback address, typed, and no other binding path exists"、"single client session at a time; Mcp-Session-Id is minted from OS entropy at initialize and required on every later request (missing → 400, unknown/terminated → 404)"、"Origin header validated (DNS-rebinding protection per spec MUST)"、"no authentication BY DESIGN for the loopback single-user posture — networked/auth transports are a follow-up track" |
| 实现规模与 seam | `src/agent/mcp_http_bridge.cpp` 863 行；头文件注释："drives an McpServer through its transport seams — the virtual send* frame emitters and the protected handleRequest entry — WITHOUT touching mcp_server.{h,cpp}" |
| 多会话与鉴权被列为后续项 | `.planning/outputs-phase5-availability-and-restore-202612/PR_BODY.md`（#3013）「后续项」："MCP HTTP 的多会话与鉴权——`src/agent/mcp_http_bridge.{h,cpp}` / `mcp_server.cpp` 本 track 只读，未触碰" |
| 既有测试 | `tests/test_mcp_http_bridge.cpp`、`tests/test_mcp_http_entry.cpp`、`pi/test/r45_c_http_transport.test.mjs`；漂移守卫 `pi/test/no_drift.test.mjs`（传输实现只能有一份） |
| 仓库里没有现成的令牌比较助手 | 对 `src` 检索 `timingSafe`、`constantTimeCompare`、`secureMemZero` → 0 命中（`QMessageAuthenticationCode` 在摘要、导出清单等处已使用） |
| 入口 × 策略 × 上限表已存在 | `docs/security/network-boundaries.md`（#2866 引入，列出每个对外网络入口的私网策略、字节上限与解析复杂度上限） |
| 决策记录 | `docs/adr/0217-export-vault-and-mcp-http.md`；`ls docs/adr` 当前最高 `0221-atomic-journal-graceful-recovery.md` |
| 开放 PR 与本 track 的关系 | `gh pr list --state open` → #3002（100 文件，含 `src/agent/mcp_server.cpp`、`src/cli/cli_commands.cpp`）、#3015（18 文件，集中在 `cmake/` 与两处 `CMakeLists.txt`） |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 鉴权核心 | `McpHttpAuth`（Qt-free）：令牌来源加载、文件权限校验、常量时间比较、配置合法性校验；`test_mcp_http_auth`（正确 / 错误令牌、重复头、大小写、前缀匹配不得通过、比较与顺序无关、令牌不出现在任何输出） |
| B | 多会话 | 会话表（id → 会话状态）、上限、空闲回收、每会话独立的生命周期；按 Phase 0 的判定选择"共享 `McpServer`"或"每会话一个实例"；`test_mcp_http_sessions`（并发两个客户端互不串扰、上限到达时拒绝、空闲回收、一个会话的 `DELETE` 不影响另一个） |
| C | 绑定守卫与入口接线 | `--mcp-http-host` / `--mcp-http-token-file` / `--mcp-http-max-sessions`；"非回环地址必须同时有令牌来源"的启动期守卫（含 `0.0.0.0`、`::`、解析到回环的主机名等变体）；默认行为不变的回归；`test_mcp_http_entry` 扩展 |
| D | 桥接客户端、文档与 ADR | `pi/mcp_bridge.ts` / `exp-rs-spatial.ts` 的 HTTP 分支携带令牌（`r47_http_auth.test.mjs`；`no_drift` 仍通过）；`docs/security/network-boundaries.md` 新入口登记；`docs/agent/mcp-resources.md`、`docs/headless/README.md`、`pi/README.md`；ADR |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + seam 与状态盘点 + 开放 PR 交集 + 规范摘录 + GOAL/BASELINE 落盘 | 24 |
| 1 | 工作包 A | 70 |
| 2 | 工作包 B | 84 |
| 3 | 工作包 C | 56 |
| 4 | 工作包 D | 40 |
| 5 | 测试收口 + 认证（`local-gate --fast`） | 14 |
| 6 | 交叉复核（3 只读子代理） | 8 |
| 7 | 复核发现修复 + Rebase + PR | 4 |

## Required planning files

`.planning/outputs-mcp-http-sessions-auth-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含 seam 盘点、现有测试覆盖面、`OWNED_BY_OPEN_PR` 表、规范摘录）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 鉴权 → `QT_QPA_PLATFORM=offscreen ctest -R test_mcp_http_auth -j1` → 100% passed；其中至少一条用例证明"长度相同但内容不同的令牌"比较结果为假、一条证明比较耗时与首个不同字节的位置无关（以重复计时分布断言，或以实现走的是与内容无关的固定路径的源码断言替代并说明）。
2. 令牌不泄漏 → `rg -n -i 'qDebug|qWarning|qCritical|fprintf|printf' src/agent/mcp_http_bridge.cpp src/agent/mcp_http_auth.cpp` 的命中行均不输出令牌或 `Authorization` 头的值（对抗审查逐行确认，结论写入 REVIEW_LOG）；测试中对错误响应、日志与诊断包断言不含金丝雀令牌。
3. 多会话 → `ctest -R test_mcp_http_sessions -j1` → 100% passed（两个并发会话互不串扰、上限拒绝、空闲回收、`DELETE` 隔离）。
4. 绑定守卫 → `ctest -R test_mcp_http_entry -j1` → 100% passed，含：非回环地址 + 无令牌来源 → 拒绝启动；`0.0.0.0` / `::` 形式的非回环地址同样被拒；默认参数（仅端口）下的行为与基线逐字一致。
5. 默认姿态不变 → 既有 `ctest -R test_mcp_http_bridge -j1` → 100% passed；`node --test pi/test/r45_c_http_transport.test.mjs` → 退出码 0；`node --test pi/test/no_drift.test.mjs` → 退出码 0。
6. 桥接侧 → `node --test pi/test/r47_http_auth.test.mjs` → 退出码 0（stdio 路径不变、HTTP 路径携带令牌、无令牌文件时如实报错）。
7. 文档与 ADR → `docs/security/network-boundaries.md` 含新入口一行（策略：默认回环 / 开启网络访问的条件 / 上限）；ADR 文件存在且写明默认姿态、开启条件与"不含 TLS"的边界；`test -s docs/adr/0222-mcp-http-sessions-and-auth.md` → exit 0（编号以 Phase 0 复核为准）。
8. 门禁与声明 → `bash scripts/local-gate.sh --fast` 的退出码与摘要写入 EVIDENCE.md（`translations` 步若因 4 条主干既有未翻译消息失败，附 `--skip translations` 的结果——归 02）；PR_BODY 写明「未使用 CI，验收全部来自本地命令」，并列出"后续项"节（TLS 终止、更完整的鉴权方案、`resources/subscribe` 的网络化）；`git diff --name-only origin/master -- .github` → 无输出。
9. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/outputs-mcp-http-sessions-auth-202612/REVIEW_LOG.md` → 0。
10. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/outputs-mcp-http-sessions-auth-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-outputs-mcp-http-sessions-auth-202612 -b zcode/outputs-mcp-http-sessions-auth-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/outputs-mcp-http-sessions-auth-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。
4. 每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/outputs-mcp-http-sessions-auth-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/outputs-mcp-http-sessions-auth-202612 --title "feat(mcp): HTTP 传输的多会话与令牌鉴权 —— 默认姿态不变，显式开启方可监听非回环地址" --body-file .planning/outputs-mcp-http-sessions-auth-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用、`McpServer` 的状态使多会话无法在不改它的前提下实现）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
