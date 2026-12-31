# GOAL — 04 · 增加功能：MCP HTTP 传输的网络形态可用性 —— 只读令牌 · 不重启轮换 · 每客户端上限与节流 · 远程 Origin 允许清单

/goal  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/mcp-http-network-posture-202612` (worktree `../exp-rs-mcp-http-network-posture-202612`, off `origin/master`)
> **Mode:** unattended long-running epic. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 本 track 在今天合入的 #3017（多会话 + 令牌鉴权，ADR 0222）之上，把它正文「后续项」里"非回环姿态的加固"与"每令牌的作用域、不重启轮换、401 节流"做成可用功能。**默认配置的安全姿态仍逐字不变**：不给新参数时，行为与 `origin/master` 一致。全部网络测试只连接 loopback。
> **Write scope:** `src/agent/mcp_http_bridge.{h,cpp}`、`src/agent/mcp_http_auth.{h,cpp}`、`src/agent/mcp_http_limits.h`；新增一个源文件时在 `src/agent/CMakeLists.txt` 的登记行；`src/app/main.cpp`（仅 `--mcp-http` 的参数解析扩展：`--mcp-http-token-grace <s>`、`--mcp-http-max-sessions-per-client <n>`、`--mcp-http-allowed-origin <origin>`）；`tests/test_mcp_http_{auth,sessions,bridge,entry}.cpp`（扩展）、`tests/test_mcp_http_network_posture.cpp`（新）、`tests/CMakeLists.txt`（仅本 track 的注册行）；`pi/mcp_bridge.ts`（仅当端到端用例需要桥接侧暴露既有的错误码；默认不改）、`pi/test/r48_http_network_posture_e2e.test.mjs`（新）；`scripts/pi_p4_acceptance.py`（新增一行验收矩阵）；`docs/development/pi-product-agent/{acceptance-runbook.md,implementation-ledger.md}`；`docs/adr/0223-mcp-http-scopes-rotation-origins.md`（新；编号以 Phase 0 复核为准）；`docs/security/network-boundaries.md`、`docs/agent/mcp-resources.md`、`docs/headless/README.md`、`pi/README.md`；`.planning/mcp-http-network-posture-202612/`
> **Read-only:** `.github/workflows/**`；开放 PR #3019 的文件（Phase 0 取清单；与本 track 无交集）；`src/agent/mcp_server.{h,cpp}`（协议实现——仍只经它既有的 transport seam 与 `setServerSetup` 钩子驱动）；`src/agent/tool_catalog/**`（工具目录不改——只读允许清单放在 `mcp_http_limits.h`）；`pi/exp-rs-spatial.ts`、`pi/product-runtime/**`、`vendor/**`；`src/core`、`src/gui`；`cmake/modules.json`、`cmake/SicnuDomains.cmake`、`scripts/dev/**`（→ 01）；`scripts/local-gate.sh`（→ 02）；`src/app` 下除 `main.cpp` 参数段以外的文件（→ 03）
> **Baseline captured:** 2026-12-29 · `origin/master` = `8ef6a2daa`（2026-12-29）· open PRs 1（#3019）· `--mcp-http` 现有参数：`--mcp-http-host`、`--mcp-http-token-file`、`--mcp-http-max-sessions`

## Mission

#3017 把 MCP 的 Streamable HTTP 传输从"仅回环、单会话、无鉴权"推进到"受控网络访问"：每会话一个独立的 `McpServer` 实例、会话容量上限与空闲回收、可选的 Bearer 令牌鉴权（文件或环境变量）、"非回环地址 ⇄ 令牌来源"的启动期绑定守卫。它的正文把下一步写得很具体，本 track 逐条兑现其中四项：

| # | #3017「后续项」原文 | 为什么挡着使用 |
| --- | --- | --- |
| F1 | 每令牌的作用域 | 现在一枚令牌就是全部权限。要把生成的产物交给第二个客户端（另一个 Pi 会话、一台查看用的机器），只能把"提交任务、写文件"的权限一并交出去 |
| F2 | 令牌轮换而不重启 | 令牌文件"启动时读一次"；泄露后吊销只能重启服务，所有会话随之断开 |
| F3 | 非回环姿态的加固：pre-auth 连接槽（16 / 30 s）的 DoS 面、每客户端会话上限（N 个崩溃的已鉴权客户端会占满表直至空闲回收）、401 节流 | 会话上限按总量计：一个客户端就能占满；鉴权失败不减速，令牌可被在线穷举 |
| F4 | 远程浏览器客户端的 Origin/CORS 形态（当前 allow-list 仍为回环形状，远程浏览器带合法令牌也会被 403） | 带合法令牌的远程浏览器客户端被一律拒绝 |

做完之后：令牌文件可以声明多枚令牌、每枚带作用域（`full` 或 `read-only`）——单行文件与既有语义逐字兼容；令牌文件变化后无需重启即生效，旧令牌在可配置的宽限期内继续有效、之后失效；每个来源地址的会话数有上限、鉴权失败按来源节流、pre-auth 槽被单一来源占满时其它来源得到明确的 503；绑定非回环地址时可显式给出 Origin 允许清单并返回 CORS 头；一份用真实 `sicnu_geo_rs --mcp-http` 进程的端到端用例把这几项串起来跑通，并登记进 Pi 验收矩阵；默认姿态的既有测试零改动通过。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 8ef6a2daa..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF 或 TLS 握手超时，同一命令重试 3 次；仍失败才改用无认证 REST。全部失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。每个路径列入 BASELINE.md 的 `OWNED_BY_OPEN_PR` 表；与本文 Write scope 重叠的文件（已知只有 `tests/CMakeLists.txt`、`.gitignore`）上本 track 只动自己的行。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读规范与记录：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；`src/agent/mcp_http_bridge.h`、`mcp_http_auth.h`、`mcp_http_limits.h` 全文与三个 `.cpp`（令牌文件契约、会话表、pre-auth 槽、401 门、Origin 校验）；`docs/adr/0222-mcp-http-sessions-and-auth.md`（尤其 §7 与残差表）；`.planning/outputs-mcp-http-sessions-auth-202612/{DECISIONS.md,PR_BODY.md}`（#3017：每会话独立实例的取舍、"既有墙与范围说明"、后续项原文）；`docs/security/network-boundaries.md`（入口表第 16 行与 MCP HTTP 一节、残差 R4）；`docs/development/pi-product-agent/acceptance-runbook.md`（任意宿主重跑每一行的命令与判读）；MCP 规范 Streamable HTTP 传输中关于 Origin 校验与 CORS 预检的段落，粘入 BASELINE.md。
5. **只读工具允许清单的依据表**写入 BASELINE.md：工具目录目前没有只读 / 副作用标注（对 `src` 检索 `readOnlyHint`、`destructiveHint`、`idempotentHint`、`read_only` 均为 0 命中）。逐个读工具处理器，列出"确不写任何状态"的工具名与判定依据（处理器调用了哪些写接口）；默认清单只收 `spatial:raster_inspect`、`spatial:vector_inspect`、`spatial:list_models` 与 Phase 0 中有书面依据的只读工具；任何执行算法、导出、显示、提交任务的工具一律不收。
6. 现状盘点写入 BASELINE.md：pre-auth 连接槽的数量与超时常量及其耗尽时的行为；会话键（是否记录来源地址）；Origin 允许清单的形态与匹配方式；令牌文件的读取时机；桥接侧对 401 / 403 / 503 的呈现方式（`pi/mcp_bridge.ts` 的错误码）；`pi/test/r45_c_http_transport.test.mjs` 与 `pi/test/r47_http_auth.test.mjs` 中"real entry"用例的写法（二进制定位、跳过条件）。
7. ADR 编号复核：`ls docs/adr` 取当前最高号（基线为 0222），本 track 取其后的第一个空号。
8. 落盘 `.planning/mcp-http-network-posture-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/mcp-http-network-posture-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作包，按已完成工作包走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立核对只读工具允许清单的依据、pre-auth 槽与 Origin 校验的现状）；#2 = 对抗审查 + 终审（P0/P1：只读作用域绕过——经 `tools/call` 之外的任何入口触达写操作、批量请求、通知、`resources/*` 写入；轮换竞态——重读令牌文件期间到达的请求、宽限期边界、文件被截断或替换为非法内容时服务的行为；节流可否被用来反噬（伪造来源地址、经代理时来源地址的判定）；Origin 允许清单的匹配是否精确（大小写、尾斜杠、端口缺省、`null` origin）、CORS 头是否可能把令牌暴露给非允许来源；每客户端上限是否可被用来把合法客户端锁在门外）；#3 = Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + ADR 0222 的默认姿态条款 + `docs/security/network-boundaries.md` 的既有格式 + 本文 Completion gate 逐条核验 + 证据正则的匹配数核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，不触发任何 dispatch 作业，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/mcp-http-network-posture-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: `CMakePresets.json` 的 `linux-dev` 预设——`cmake --preset linux-dev && cmake --build --preset linux-dev`，产物在 `.build/linux-dev`；Windows 为 `pwsh -File scripts/build.ps1 -Test`。**严禁在仓库内新建 `build`、`build-*`、`cmake-build-*` 目录。** `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028). 端到端用例需要 `sicnu_geo_rs` 可执行文件——只构建它与 `tests/test_mcp_http_*` 所需的目标。
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. **同一构建树上同时只运行一个 ctest。**
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；Node 侧 `node --test pi/test/r45_c_http_transport.test.mjs pi/test/r47_http_auth.test.mjs pi/test/r48_http_network_posture_e2e.test.mjs` 与 `node --test pi/test/no_drift.test.mjs`；**不运行全量快速套件**（不调用 `scripts/dev/run_fast_suite.py`）；收尾运行 `bash scripts/local-gate.sh --fast`（退出码 0）。**证据正则先验匹配**：凡以 `ctest -R` 为证据，先 `ctest -N -R <pattern>` 并把匹配数写入 EVIDENCE.md；匹配数为 0 的"通过"不算证据；Catch2 二进制按用例名注册（形如 `test_x::<case>`），对它们不得使用 `^test_x$`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/tdd/SKILL.md` | 作用域、轮换、上限、节流、Origin 每一项先写失败用例（含对抗用例） | 1–5 |
| `.agents/skills/codebase-design/SKILL.md` | 作用域判定与节流状态留在 Qt-free 的鉴权核心；桥接只做解析与分派 | 1 |
| `.agents/skills/code-review/SKILL.md` | 子代理 #2/#3 的审查流程 | 7 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | `tests/CMakeLists.txt`、`.gitignore` 的 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：令牌文件扩展为多行——每行 `<token>`（等同 `full`）或 `<token> <scope>`，`scope ∈ {full, read-only}`；行内字符仍须是可见 ASCII `0x21..0x7E`；单行文件、环境变量 `SICNU_MCP_HTTP_TOKEN` 的语义逐字不变（`full`）；最多 64 行；文件总长上限沿用既有常量。新参数：`--mcp-http-token-grace <秒>`（默认 300；`0` = 无宽限）、`--mcp-http-max-sessions-per-client <n>`（默认等于会话总上限）、`--mcp-http-allowed-origin <origin>`（可重复；精确匹配 `scheme://host[:port]`；仅当绑定非回环地址且给出令牌来源时才被接受，否则启动即拒）。只读允许清单常量 `kReadOnlyTools` 放在 `mcp_http_limits.h`；只读令牌固定放行 `initialize`、`ping`、`tools/list`、`resources/list`、`resources/templates/list`、`resources/read`。
2. **失败项处置**：只读令牌调用不在允许清单的工具 → JSON-RPC 错误响应，错误码为 `mcp_http_limits.h` 中新增的常量（消息含工具名与 `read-only` 字样），不断开会话；令牌文件重读时内容非法 → 沿用上一次合法内容并在日志中记一条不含令牌字节的告警；宽限期内旧令牌对应的既有会话继续有效，宽限期到后这些会话的下一个请求得到 401；节流以来源地址为键、用注入的时钟实现（测试用假时钟），上限 2 秒；Origin 清单匹配区分大小写按 RFC 6454 的序列化结果逐字节比较；桥接侧对新增的 403 / 503 若已有类型化呈现则不改 `pi/mcp_bridge.ts`；Windows 上令牌文件的权限检查维持 #3017 的既有做法。
3. **命名/编号**：作用域枚举 `McpHttpAuth::Scope { Full, ReadOnly }`；新测试二进制 `test_mcp_http_network_posture`；端到端用例文件 `pi/test/r48_http_network_posture_e2e.test.mjs`；验收矩阵新行 `mcp_http_network_posture`；ADR 文件名 `docs/adr/0223-mcp-http-scopes-rotation-origins.md`（编号以 Phase 0 复核为准）。
4. **资源与超时**：令牌文件的重读检查每来源每秒至多一次；端到端用例整体 ≤ 120 秒；单个 C++ 网络用例 ≤ 10 秒；超时记 EVIDENCE.md 并重试一次。
5. **对外动作**：测试只连接 loopback；测试令牌一律为测试内生成的随机值；日志、错误响应、证据文件中不得出现令牌字节；对 origin 只读 `git fetch`；push 仅在 runbook 第 6 步；不发布、不上传。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节（TLS 终止——本 track 之后令牌在链路上仍可见，网络暴露仅限可信二层网段或经 TLS 终止的反向代理；OAuth / MCP 规范的 Resource Server 形态；`resources/subscribe` 的网络化推送；Pi 默认后端切换）；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖；不自创加密算法。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 多会话与令牌鉴权今天合入 | PR #3017（MERGED 2026-12-29）：每会话独立 `McpServer` 实例 + 会话容量上限 + 空闲回收；可选 Bearer 令牌鉴权（文件或环境变量）；非回环地址 ⇄ 令牌来源的启动期绑定守卫；`ctest -R test_mcp_http_auth` 9/9、`test_mcp_http_sessions` 6/6；默认姿态下既有 `test_mcp_http_bridge` 10 用例、`test_mcp_http_entry` 2 用例、`pi/test/r45` 9 用例、`no_drift` 4 断言零改动通过 |
| 四项后续的原文 | `.planning/outputs-mcp-http-sessions-auth-202612/PR_BODY.md`（#3017）「后续项（不在本 PR）」："更完整的鉴权方案（OAuth / MCP 规范的 Resource Server 形态、令牌轮换而不重启、每令牌的作用域、401 节流）"、"非回环姿态的加固：pre-auth 连接槽（16 / 30 s）的 DoS 面、每客户端会话上限（N 个崩溃的已鉴权客户端会占满表直至空闲回收）、远程浏览器客户端的 Origin/CORS 形态（当前 allow-list 仍为回环形状，远程浏览器带合法令牌也会被 403——fail-closed 的既定限制）" |
| 现有入口参数 | `git grep -o -E '\-\-mcp-http-[a-z-]+' origin/master -- src/app/main.cpp` → `--mcp-http-host`、`--mcp-http-max-sessions`、`--mcp-http-token-file` |
| 令牌文件的既有契约 | PR #3017 工作包 A："令牌文件契约（常规文件、≤ 4 KiB、POSIX 属主外零权限、容忍一个结尾换行）+ 统一字节契约（≥ 16 字节、全部可见 ASCII `0x21..0x7E`）、常量时间异或累加比较、RFC 7235 Bearer 解析；`mcp_http_limits.h` 上限常量；桥内统一 401 门（重复 `Authorization` 头即拒、`WWW-Authenticate: Bearer`、`Connection: close`、不区分失败原因）" |
| 桥接侧已支持令牌 | `pi/mcp_bridge.ts:112`：`export const HTTP_TOKEN_FILE_ENV = "EXP_RS_MCP_HTTP_TOKEN_FILE";`；`pi/test/r47_http_auth.test.mjs` 头注释第 5 项："real entry e2e: `sicnu_geo_rs --mcp-http 0 --mcp-http-token-file …`"（单会话） |
| 工具目录没有只读标注 | 对 `origin/master` 的 `src` 检索 `readOnlyHint`、`destructiveHint`、`idempotentHint` → 各 0 文件；`src/agent/tool_catalog` 检索 `read_only|readOnly` → 0 文件 |
| 验收矩阵的行 | `scripts/pi_p4_acceptance.py`：`sdk_model_compatible`、`p4_real_stepfun`、`default_enforcement`、`cancel_fault`、`offline_relocation`、`deps_licenses`、`regression`——尚无网络形态的行 |
| 安全边界的登记位置 | `docs/security/network-boundaries.md`（#3017："入口表第 16 行 + 独立章节"）；ADR 现最高号 0222 |
| 开放 PR 与本 track 的关系 | `gh pr list --state open` → 仅 #3019（测试与门禁脚本），不含 `src/agent/**`、`src/app/main.cpp`、`pi/**` |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 每令牌作用域 | 多行令牌文件 + `Scope`；只读允许清单 `kReadOnlyTools`（依据表在 BASELINE.md）；越权调用的类型化错误；`test_mcp_http_auth` 扩展（单行兼容、非法行、作用域大小写） |
| B | 不重启轮换 | 令牌文件变更检测（mtime / size）与重读；宽限期 `--mcp-http-token-grace`；重读期间请求不失败；`test_mcp_http_network_posture`（轮换用例） |
| C | 每客户端上限与节流 | `--mcp-http-max-sessions-per-client`；pre-auth 槽按来源限额、槽满时 503 + `Retry-After`；按来源的 401 节流（注入时钟）；`test_mcp_http_network_posture`（上限、槽满、节流用例） |
| D | 远程 Origin 允许清单与 CORS | `--mcp-http-allowed-origin`（可重复）；精确匹配；预检 `OPTIONS`；不带 `Allow-Credentials`；默认姿态不变；`test_mcp_http_entry` / `test_mcp_http_network_posture` 扩展 |
| E | Pi 桥接侧真主机端到端 | `pi/test/r48_http_network_posture_e2e.test.mjs`（真实进程；二进制缺失时类型化跳过）；验收矩阵新行 `mcp_http_network_posture`；运行手册与台账 |
| F | 文档与 ADR | ADR 0223（编号以 Phase 0 复核为准）；`network-boundaries.md` 入口行更新与残差表；三份使用说明 |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 只读工具依据表 + 现状盘点 + 规范摘录 + GOAL/BASELINE 落盘 | 24 |
| 1 | 工作包 A | 64 |
| 2 | 工作包 B | 40 |
| 3 | 工作包 C | 56 |
| 4 | 工作包 D | 40 |
| 5 | 工作包 E | 44 |
| 6 | 工作包 F + 认证（`local-gate --fast`） | 12 |
| 7 | 交叉复核（3 只读子代理）+ 复核发现修复 + Rebase + PR | 20 |

## Required planning files

`.planning/mcp-http-network-posture-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含只读工具依据表、现状盘点、`OWNED_BY_OPEN_PR` 表、规范摘录）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 默认姿态不变 → `ctest -N -R 'test_mcp_http_bridge|test_mcp_http_auth|test_mcp_http_sessions|test_mcp_http_entry'` 匹配数 ≥ 27，运行 100% passed，且 `git diff origin/master --stat -- tests/test_mcp_http_bridge.cpp` 只含新增用例（既有用例体未被改写）；`node --test pi/test/r45_c_http_transport.test.mjs pi/test/r47_http_auth.test.mjs` → 失败数 0；`node --test pi/test/no_drift.test.mjs` → 退出码 0。
2. 作用域 → `ctest -N -R 'test_mcp_http_network_posture::'` 匹配数 ≥ 6，运行 100% passed；其中含：单行令牌文件仍为 `full`；只读令牌可 `resources/read` 与调用允许清单内的工具；只读令牌调用清单外的工具得到类型化错误且会话保持；清单外工具的清单以 BASELINE.md 的依据表为准并在 PR_BODY 中列出。
3. 轮换 → 改写令牌文件后，新令牌在下一次请求即被接受；旧令牌在宽限期内被接受、宽限期（测试中设为 2 秒）到后得到 401；重读期间并发请求无一失败（用例断言）。
4. 上限与节流 → 同一来源的第二个会话在每客户端上限为 1 时得到 503；另一来源不受影响；连续鉴权失败后的响应延迟单调不减且上限为 2 秒（假时钟断言）；pre-auth 槽被同一来源占满时另一来源得到 503 与 `Retry-After`。
5. Origin 与 CORS → 未给允许清单时远程 Origin 仍 403（与现状一致）；给出后允许清单内的 Origin 得到 `Access-Control-Allow-Origin: <该 Origin>`、`Vary: Origin`，清单外的仍 403；响应中不含 `Access-Control-Allow-Credentials`；在回环 + 无令牌的默认姿态下给出 `--mcp-http-allowed-origin` → 启动被拒并在 stderr 给出原因。
6. 真主机端到端 → `node --test pi/test/r48_http_network_posture_e2e.test.mjs` → 退出码 0 且输出中没有跳过项（EVIDENCE.md 粘贴用例名与耗时；若二进制缺失而跳过，本条标 `not-executed`，不得计为通过）。
7. 矩阵与文档 → `python3 scripts/pi_p4_acceptance.py --preflight --json` 的输出含新行 `mcp_http_network_posture` 且状态与第 6 条一致；`test -s docs/adr/0223-mcp-http-scopes-rotation-origins.md` → exit 0（编号以 Phase 0 复核为准）；`rg -n 'mcp-http-allowed-origin' docs/headless/README.md docs/agent/mcp-resources.md` → 各 ≥ 1 命中。
8. 门禁与声明 → `bash scripts/local-gate.sh --fast` → 退出码 0（摘要粘入 EVIDENCE.md）；PR_BODY 写明「未使用 CI，验收全部来自本地命令」并保留"后续项"节（TLS 终止、OAuth / Resource Server、`resources/subscribe` 的网络化推送）；`git diff --name-only origin/master -- .github` → 无输出；`git diff --name-only origin/master -- src` 仅含 `src/agent/mcp_http_*`、`src/agent/CMakeLists.txt`（若有）、`src/app/main.cpp`。
9. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/mcp-http-network-posture-202612/REVIEW_LOG.md` → 0。
10. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/mcp-http-network-posture-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-mcp-http-network-posture-202612 -b zcode/mcp-http-network-posture-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/mcp-http-network-posture-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
4. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/mcp-http-network-posture-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/mcp-http-network-posture-202612 --title "feat(mcp): HTTP 传输的网络形态可用性 —— 只读令牌、不重启轮换、每客户端上限与节流、远程 Origin 允许清单" --body-file .planning/mcp-http-network-posture-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用、只读作用域无法在不改 `mcp_server` 的前提下落实到工具调用粒度）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
