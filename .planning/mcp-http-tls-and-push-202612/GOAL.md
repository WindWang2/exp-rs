# GOAL — 04 · 增加功能：MCP HTTP 传输的加密（TLS）与通知推送网络化 —— 远程产物通道的闭环

/goal  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/mcp-http-tls-and-push-202612` (worktree `../exp-rs-mcp-http-tls-and-push-202612`, off `origin/master`)
> **Mode:** unattended long-running epic. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 本 track 在 #3017（多会话 + 令牌鉴权）与 #3024（只读令牌、不重启轮换、每客户端上限与节流、远程 Origin 允许清单）之上，兑现二者正文共同留下的两项后续：**传输加密**与**通知推送的网络化**。**默认配置的行为仍逐字不变**：不给新参数时，监听、鉴权、会话与桥接侧行为与 `origin/master` 一致。全部网络测试只连接 loopback。
> **Write scope:** `src/agent/mcp_http_bridge.{h,cpp}`、`src/agent/mcp_http_limits.h`、`src/agent/mcp_http_auth.{h,cpp}`（仅复用其密钥文件的权限校验）、`src/agent/mcp_http_tls.{h,cpp}`（新：TLS 监听封装）及 `src/agent/CMakeLists.txt` 的登记行；`src/app/main.cpp`（仅 `--mcp-http` 的参数解析扩展：`--mcp-http-tls-cert <pem>`、`--mcp-http-tls-key <pem>`、`--mcp-http-allow-plaintext`）；`tests/test_mcp_http_tls.cpp`（新）、`tests/test_mcp_http_{bridge,entry}.cpp`（扩展）、`tests/CMakeLists.txt`（仅本 track 的注册行）；`pi/mcp_bridge.ts`（TLS 客户端与 SSE 通道）、`pi/exp-rs-spatial.ts`（仅当新环境变量需要经它透传）、`pi/test/r49_http_tls_push.test.mjs`（新）、`pi/README.md`；`scripts/pi_p4_acceptance.py`（新增一行验收矩阵）；`docs/development/pi-product-agent/{acceptance-runbook.md,implementation-ledger.md}`；`docs/adr/0225-mcp-http-tls-and-push.md`（新；编号固定为 0225——同批另一条 track 预占 0224）；`docs/security/network-boundaries.md`、`docs/agent/mcp-resources.md`、`docs/headless/README.md`；`.planning/mcp-http-tls-and-push-202612/`
> **Read-only:** `.github/workflows/**`；同批其它 track 的文件（Phase 0 取清单）：`src/processing/**`、`src/operators/**`、`src/cli/**`（→ 01）；`scripts/local-gate.sh`、`cmake/**`、`tests/CMakeLists.txt` 中他人的行、`resources/translations/**`（→ 02）；`src/data/**`、`src/providers/**`、`src/python/**`、`src/geospatial/**`、`src/app/qgsclipboard.cpp`、`src/app/main_window.cpp`（→ 03）；`src/app/map_tools/**`、`src/app/workbench/**`、`src/agent/spatial_tools/governance_tools.cpp`（→ 05）；`src/agent/mcp_server.{h,cpp}`（协议实现——仍只经它既有的 transport seam 与 `setServerSetup` 钩子驱动）；`src/agent/tool_catalog/**`；`pi/product-runtime/**`、`vendor/**`、`src/core`、`src/gui`
> **Baseline captured:** 2026-12-31 · `origin/master` = `8610e22ff`（2026-12-31）· open PRs 0 · `--mcp-http` 现有参数：`--mcp-http-host`、`--mcp-http-token-file`、`--mcp-http-max-sessions`、`--mcp-http-token-grace`、`--mcp-http-max-sessions-per-client`、`--mcp-http-allowed-origin`

## Mission

MCP 的 Streamable HTTP 传输经过两波已经具备"受控网络访问"的主要零件：每会话独立的 `McpServer` 实例、可选的 Bearer 令牌（文件或环境变量）、非回环地址 ⇄ 令牌来源的启动期绑定守卫（#3017），以及每令牌作用域、不重启轮换、每客户端会话上限、按来源的 401 节流、远程 Origin 允许清单与 CORS（#3024）。距离"远程客户端可以放心地取走生成的产物"还差两件事，两条 PR 的正文都把它们写成了后续项：

| # | 后续项 | 原文（#3017「后续项」） | 为什么挡着使用 |
| --- | --- | --- | --- |
| T1 | 传输加密 | "TLS 终止：本 track 只提供明文 HTTP 之上的 Bearer 令牌鉴权，令牌在客户端与服务器之间的链路上可见；网络暴露仅限可信二层网段或经 TLS 终止的反向代理（ADR 0222 §7、network-boundaries 残差 R4）" | 令牌与产物内容在链路上明文；要用必须自备反向代理 |
| T2 | 通知推送网络化 | "`resources/subscribe` 的网络化推送（通知仍走既有 SSE 单通道语义，每会话一条流；桥接侧不开 SSE 通道）" | HTTP 形态下 Pi 会话收不到 `notifications/*`（资源更新、进度、任务状态）——订阅了也得不到通知 |

做完之后：给出一对证书 / 私钥文件即可让 `--mcp-http` 在进程内以 TLS 提供服务（握手超时、失败即断、私钥文件权限与令牌文件同一规则），桥接侧以 `https://` 前缀选择 TLS 并用 `EXP_RS_MCP_HTTP_CA_FILE` 固定 CA；绑定非回环地址而未启用 TLS 时启动被拒，除非显式给出 `--mcp-http-allow-plaintext`（stderr 告警并写入边界文档）；桥接侧在 HTTP 形态下为每个会话打开一条 SSE 通道，把 `notifications/*` 按与 stdio 相同的路径送达 Pi，断线按指数退避重连并以 `Last-Event-ID` 续传；一条用真实进程的端到端用例把 TLS 与推送串起来，并登记为 Pi 验收矩阵的新行。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 8610e22ff..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF 或 TLS 握手超时，同一命令重试 3 次；仍失败才改用无认证 REST。全部失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。基线为 0 条；若出现开放 PR，把它的每个路径列入 BASELINE.md 的 `OWNED_BY_OPEN_PR` 表，重叠文件上本 track 只动自己的行。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读规范与记录：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`、`.agents/skills/domain-modeling/ADR-FORMAT.md`；`src/agent/mcp_http_bridge.{h,cpp}`、`mcp_http_auth.{h,cpp}`、`mcp_http_limits.h` 全文（监听、接入、每会话 SSE 通道的写入点与事件 id、Origin 校验、绑定守卫）；`docs/adr/0222-mcp-http-sessions-and-auth.md` 与 `docs/adr/0223-mcp-http-scopes-rotation-origins.md`；`docs/security/network-boundaries.md`（入口表中 MCP HTTP 一行、独立章节、残差 R4）；`gh pr view 3017`（后续项原文）；`.planning/mcp-http-network-posture-202612/{DECISIONS.md,EVIDENCE.md}`（#3024 的取舍与"默认姿态不变"的验证口径）；MCP 规范 Streamable HTTP 传输中关于 SSE 流、`Last-Event-ID` 与安全考虑的段落，粘入 BASELINE.md。
5. **现状盘点**写入 BASELINE.md：(a) 桥接侧 HTTP 客户端用的是全局 `fetch` 还是 `node:http`——这决定固定 CA 的实现方式（`node:https` 的 `ca` 选项可在运行时传入；全局 `fetch` 在不引入依赖的前提下无法在运行时替换 CA）；(b) 服务端 SSE 的帧格式、事件 id 是否递增、断线期间的事件是否缓存（决定 `Last-Event-ID` 续传能保证到什么程度——只保证"重放已缓存的"，不承诺不丢）；(c) stdio 形态下 `notifications/*` 从子进程到 Pi 的转发路径（`pi/mcp_bridge.ts` 中与 `resources/subscribe` 相关的代码、`pi/test/resources_subscribe_bridge.test.mjs` 覆盖了什么）；(d) 仓库里 Qt SSL 的既有用法（`src/core/auth/qgsauthconfig.{h,cpp}`、`src/gui/auth/qgsauthsslconfigwidget.*`）与构建中 Qt Network / SSL 是否可用（`QT_SSL`、运行时 `QSslSocket::supportsSsl()`）；(e) 宿主是否有 `openssl` 命令行（测试用它即时生成自签证书）。
6. 证书与私钥的约定写入 DECISIONS.md：均为 PEM 文件；私钥文件权限校验与令牌文件同一规则；证书到期不早于启动时刻（已过期即拒绝启动）；TLS 最低版本 1.2；ALPN 通告 `http/1.1`。
7. ADR 编号复核：`ls docs/adr` 确认 0224、0225 未被占用；本 track 固定使用 0225。
8. 落盘 `.planning/mcp-http-tls-and-push-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/mcp-http-tls-and-push-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作包，按已完成工作包走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立核对客户端实现方式、SSE 缓存语义、stdio 通知路径）；#2 = 对抗审查 + 终审（P0/P1：降级路径——明文客户端接到 TLS 端口、TLS 客户端接到明文端口、握手期间发送 HTTP 文本、`--mcp-http-allow-plaintext` 是否可能被意外带上；证书校验——桥接侧是否真的校验了主机名与链、CA 文件缺失时是失败还是回退到系统信任；私钥与令牌是否可能进入日志或错误响应；SSE 通道——是否可能把一个会话的通知送给另一个会话、重连风暴、`Last-Event-ID` 被伪造时的行为、会话结束后通道是否确实关闭）；#3 = Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + ADR 0222 / 0223 的默认姿态条款 + MCP 规范 + `docs/security/network-boundaries.md` 的既有格式 + 本文 Completion gate 逐条核验 + 证据正则的匹配数核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，不触发任何 dispatch 作业，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/mcp-http-tls-and-push-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: `CMakePresets.json` 的 `linux-dev` 预设——`cmake --preset linux-dev && cmake --build --preset linux-dev`，产物在 `.build/linux-dev`；Windows 为 `pwsh -File scripts/build.ps1 -Test`。**严禁在仓库内新建 `build`、`build-*`、`cmake-build-*` 目录。** `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028). 端到端用例需要 `sicnu_geo_rs` 可执行文件——只构建它与 `tests/test_mcp_http_*` 所需的目标。
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. **同一构建树上同时只运行一个 ctest。**
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；Node 侧 `node --test pi/test/r45_c_http_transport.test.mjs pi/test/r47_http_auth.test.mjs pi/test/r48_http_network_posture_e2e.test.mjs pi/test/r49_http_tls_push.test.mjs` 与 `node --test pi/test/no_drift.test.mjs pi/test/resources_subscribe_bridge.test.mjs`；**不运行全量快速套件**（不调用 `scripts/dev/run_fast_suite.py`）；收尾运行 `bash scripts/local-gate.sh --fast`（退出码 0）。本 track 新增的每个 Catch2 测试目标在 `sicnu_discover_tests` 登记时带 `TEST_PREFIX <目标名>::`（用例注册名为 `<目标名>::<用例名>`）。**证据正则先验匹配**：凡以 `ctest -R` 为证据，先 `ctest -N -R <pattern>` 并把匹配数写入 EVIDENCE.md；匹配数为 0 的"通过"不算证据；Catch2 二进制按用例名注册（形如 `test_x::<case>`），对它们不得使用 `^test_x$`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/tdd/SKILL.md` | 握手、降级、续传、会话隔离每一项先写失败用例（含对抗用例） | 1–3 |
| `.agents/skills/domain-modeling/SKILL.md` | ADR 0225 的体例 | 4 |
| `.agents/skills/code-review/SKILL.md` | 子代理 #2/#3 的审查流程 | 5 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | `tests/CMakeLists.txt`、`.gitignore`、`pi/mcp_bridge.ts` 的 rebase 冲突 | 6 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：新参数 `--mcp-http-tls-cert <pem>`、`--mcp-http-tls-key <pem>`（必须成对给出）、`--mcp-http-allow-plaintext`；桥接侧新环境变量 `EXP_RS_MCP_HTTP_CA_FILE`；URL 以 `https://` 开头即选择 TLS；TLS 版本下限与握手超时作为常量放在 `mcp_http_limits.h`；SSE 重连退避：起始 250 ms、倍增、上限 30 s；验收矩阵新行 `mcp_http_tls_push`。
2. **失败项处置**：只给出证书与私钥之一 → 启动拒绝并指出所缺项；私钥文件权限过宽 → 与令牌文件同一规则拒绝；证书已过期 → 拒绝启动；运行环境不支持 SSL（`QSslSocket::supportsSsl()` 为假）→ 给了 TLS 参数即拒绝启动并说明原因；绑定非回环地址且未启用 TLS：未给 `--mcp-http-allow-plaintext` → 拒绝启动并指出两种解除方式（启用 TLS 或显式允许明文）；给了 → 启动并在 stderr 输出一句告警；桥接侧 `EXP_RS_MCP_HTTP_CA_FILE` 指向的文件不存在或无法解析 → 连接失败并给出类型化错误（不回退到系统信任）；服务端不缓存断线期间的事件 → `Last-Event-ID` 只原样回传、文档写明"不保证补发"；全局 `fetch` 无法在运行时固定 CA → 把桥接侧 HTTP 传输改到 `node:http` / `node:https` 之上（对上层暴露的接口不变）；宿主没有 `openssl` 命令行 → 依赖证书的用例类型化跳过并标 `not-executed`（不得计为通过）。
3. **命名/编号**：TLS 监听封装类 `McpHttpTlsServer`（`src/agent/mcp_http_tls.{h,cpp}`）；新测试二进制 `test_mcp_http_tls`；端到端用例文件 `pi/test/r49_http_tls_push.test.mjs`；ADR 文件名固定 `docs/adr/0225-mcp-http-tls-and-push.md`。
4. **资源与超时**：TLS 握手 ≤ 10 s；单个 C++ 网络用例 ≤ 10 s；端到端用例整体 ≤ 180 s；超时记 EVIDENCE.md 并重试一次。
5. **对外动作**：测试只连接 loopback；测试证书与私钥一律为测试内即时生成的自签材料，用后删除，不入库；日志、错误响应、证据文件中不得出现私钥、令牌字节；对 origin 只读 `git fetch`；push 仅在 runbook 第 6 步；不发布、不上传。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节（OAuth / MCP 规范的 Resource Server 形态；证书的自动轮换；HTTP/2；Pi 默认后端切换）；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖（Node 侧只用内置模块）；不自创加密算法。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 两项后续的原文 | `.planning/outputs-mcp-http-sessions-auth-202612/PR_BODY.md`（#3017）「后续项（不在本 PR）」："TLS 终止：本 track 只提供明文 HTTP 之上的 Bearer 令牌鉴权，令牌在客户端与服务器之间的链路上可见；网络暴露仅限可信二层网段或经 TLS 终止的反向代理（ADR 0222 §7、network-boundaries 残差 R4）"、"`resources/subscribe` 的网络化推送（通知仍走既有 SSE 单通道语义，每会话一条流；桥接侧不开 SSE 通道）" |
| 网络形态的其余零件已合入 | PR #3024（MERGED 2026-12-31）：只读令牌、不重启轮换、每客户端上限与节流、远程 Origin 允许清单；ADR 0223；`git grep -l` 对 `--mcp-http-token-grace`、`--mcp-http-allowed-origin`、`max-sessions-per-client` 在主干各 9–11 个文件 |
| 现有入口参数 | `--mcp-http-host`、`--mcp-http-token-file`、`--mcp-http-max-sessions`、`--mcp-http-token-grace`、`--mcp-http-max-sessions-per-client`、`--mcp-http-allowed-origin`（无 TLS 相关参数） |
| 桥接侧已有订阅的 stdio 路径 | `git grep -l 'resources/subscribe\|subscribe' origin/master -- pi/mcp_bridge.ts pi/exp-rs-spatial.ts pi/test/resources_subscribe_bridge.test.mjs` → 三个文件均命中；`pi/mcp_bridge.ts` 中 SSE 相关提及 3 处 |
| 树内已有 Qt SSL 的用法 | `git grep -l QSslSocket origin/master -- src` → `src/core/auth/qgsauthconfig.{h,cpp}`、`src/gui/auth/qgsauthsslconfigwidget.{h,cpp}`、`src/gui/auth/qgsauthsslimportdialog.cpp`（vendored QGIS 的鉴权部分） |
| 验收矩阵的现有行 | `scripts/pi_p4_acceptance.py`：含 `mcp_http_network_posture`（#3024 新增）——尚无 TLS 与推送的行 |
| ADR 编号 | `ls docs/adr` 当前最高 0223；0225 由本 track 使用，0224 预留给同批 03 |
| 开放 PR | `gh pr list --state open` → 0 条 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 进程内 TLS | `McpHttpTlsServer`（接入即升级为 `QSslSocket`，握手超时、失败即断）；证书 / 私钥参数与校验；明文非回环的启动期守卫与 `--mcp-http-allow-plaintext`；`test_mcp_http_tls`（握手成功、明文接入被断、握手超时、过期证书、权限过宽的私钥、默认姿态不变） |
| B | 桥接侧 TLS 客户端 | `https://` 选择 TLS；`EXP_RS_MCP_HTTP_CA_FILE` 固定 CA 并校验主机名；CA 缺失即类型化失败；stdio 路径逐字节不变 |
| C | 通知推送网络化 | 桥接侧为 HTTP 会话打开 SSE 通道并转发 `notifications/*`（与 stdio 同一派发路径）；指数退避重连；`Last-Event-ID` 续传；会话结束即关闭；`r49_http_tls_push.test.mjs`（假服务器用例 + 真实进程端到端） |
| D | 矩阵、文档与 ADR | 验收矩阵新行 `mcp_http_tls_push`；运行手册与台账；ADR 0225；`network-boundaries.md`（残差 R4 关闭、新参数、`--mcp-http-allow-plaintext` 作为新的显式残差）；三份使用说明 |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 现状盘点 + 规范摘录 + 证书约定 + GOAL/BASELINE 落盘 | 24 |
| 1 | 工作包 A | 76 |
| 2 | 工作包 B | 64 |
| 3 | 工作包 C | 48 |
| 4 | 工作包 D + 认证（`local-gate --fast`） | 16 |
| 5 | 交叉复核（3 只读子代理） | 32 |
| 6 | 复核发现修复 + Rebase + PR | 40 |

## Required planning files

`.planning/mcp-http-tls-and-push-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含现状盘点、规范摘录、`OWNED_BY_OPEN_PR` 表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 默认姿态不变 → `ctest -N -R 'test_mcp_http_bridge|test_mcp_http_auth|test_mcp_http_sessions|test_mcp_http_entry|test_mcp_http_network_posture'` 匹配数不少于基线，运行 100% passed，且既有用例体未被改写（`git diff origin/master --stat` 中只含新增）；`node --test pi/test/r45_c_http_transport.test.mjs pi/test/r47_http_auth.test.mjs pi/test/r48_http_network_posture_e2e.test.mjs` → 失败数 0；`node --test pi/test/no_drift.test.mjs pi/test/resources_subscribe_bridge.test.mjs` → 退出码 0。
2. TLS 服务端 → `ctest -N -R 'test_mcp_http_tls::'` 匹配数 ≥ 6，运行 100% passed（宿主无 `openssl` 命令行时，依赖证书的用例标 `not-executed` 且不计入本条的通过数——此时本条改记为未达成并在 PR_BODY 写明）。
3. 降级路径被拒 → 明文客户端接入 TLS 端口 → 连接被关闭且无 HTTP 响应；绑定非回环地址且未启用 TLS：未给 `--mcp-http-allow-plaintext` → 启动被拒并在 stderr 指出两种解除方式；给了 → 启动并输出告警（三条用例的输出粘入 EVIDENCE.md）。
4. 桥接侧 TLS 客户端 → `https://` + 正确 CA → 请求成功；CA 文件缺失 → 类型化错误且未发出请求；CA 与服务端证书不匹配 → 类型化错误；错误 CA 的用例证明没有回退到系统信任。
5. 推送 → `node --test pi/test/r49_http_tls_push.test.mjs` → 退出码 0；其中真实进程端到端用例**未跳过**（EVIDENCE.md 粘贴用例名与耗时；若因二进制缺失而跳过，本条标 `not-executed`，不得计为通过）；该用例在 TLS 之上完成：初始化 → `resources/subscribe` → 触发资源更新 → Pi 侧收到对应 `notifications/*`；断开 SSE 后重连成功；会话 `DELETE` 后通道关闭。
6. 会话隔离 → 两个并发会话各自的更新只送达各自的通道（用例断言在 C 或 r49 中）。
7. 矩阵与文档 → `python3 scripts/pi_p4_acceptance.py --preflight --json` 的输出含新行 `mcp_http_tls_push` 且状态与第 5 条一致；`test -s docs/adr/0225-mcp-http-tls-and-push.md` → exit 0；`rg -n 'mcp-http-allow-plaintext' docs/headless/README.md docs/security/network-boundaries.md` → 各 ≥ 1 命中；`network-boundaries.md` 中残差 R4 标记为已由 TLS 关闭。
8. 门禁与声明 → `bash scripts/local-gate.sh --fast` → 退出码 0（摘要粘入 EVIDENCE.md）；PR_BODY 写明「未使用 CI，验收全部来自本地命令」并保留"后续项"节（OAuth / Resource Server、证书轮换、HTTP/2）；`git diff --name-only origin/master -- .github` → 无输出；`git diff --name-only origin/master -- src` 仅含 `src/agent/mcp_http_*`、`src/agent/CMakeLists.txt`、`src/app/main.cpp`；EVIDENCE.md 中不出现 `run_fast_suite.py`。
9. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/mcp-http-tls-and-push-202612/REVIEW_LOG.md` → 0。
10. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/mcp-http-tls-and-push-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-mcp-http-tls-and-push-202612 -b zcode/mcp-http-tls-and-push-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/mcp-http-tls-and-push-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
4. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/mcp-http-tls-and-push-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/mcp-http-tls-and-push-202612 --title "feat(mcp): HTTP 传输的进程内 TLS 与通知推送网络化 —— 远程产物通道的闭环" --body-file .planning/mcp-http-tls-and-push-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（运行环境不支持 SSL 且无法在本机验证 TLS、桥接侧无法在不引入依赖的前提下固定 CA、push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
