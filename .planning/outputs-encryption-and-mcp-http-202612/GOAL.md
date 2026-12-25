# GOAL — 04 · 生成的文件管理与下载：导出加密（口令保护包）· MCP Streamable HTTP 传输（本地回环）

/goal  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/outputs-encryption-and-mcp-http-202612` (worktree `../exp-rs-outputs-encryption-and-mcp-http-202612`, off `origin/master`)
> **Mode:** unattended long-running epic（四个工作包按序；预算用尽时后续工作包整体列为未完成，不半做）. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。**
> **Write scope:** `src/processing/framework/output_crypto.{h,cpp}`（新，Qt-free 核心：认证加密容器格式、口令派生、流式加解密）、`src/processing/framework/export_archive.{h,cpp}`（新：把导出目录打包并加密/解密验包的编排层，调用既有 `output_export` 的公开接口，不改它）；`src/agent/mcp_http_bridge.{h,cpp}`（新：基于 `QTcpServer` 的本地回环 HTTP 入口，把 Streamable HTTP 请求转给 `McpServer` 的公开接口）；`src/cli/outputs_crypto_commands.{h,cpp}`（新：`outputs pack` / `outputs unpack` 的实现；`src/cli/cli_commands.cpp` 的分发分支**不在本 track 改**——该文件在开放 PR 内，分支接线列为开放 PR 合入后的后续项）；`src/app/dialogs/export_crypto_dialog.{h,cpp}`（新：口令输入与强度提示；`src/app/CMakeLists.txt` 仅注册新文件）、`src/app/main_window_docks.cpp`（仅一个调用点，若该文件在开放 PR 内则同样列为后续项）；`src/agent/CMakeLists.txt`（仅注册新文件与 `Qt6::Network`）；`tests/test_output_crypto.cpp`、`tests/test_export_archive.cpp`、`tests/test_mcp_http_bridge.cpp`、`tests/cli_outputs_crypto.py`（新）与 `tests/CMakeLists.txt` 的注册行；`resources/translations/*.ts`；`docs/cli/outputs.md`（新增"加密导出包"一节）、`docs/agent/mcp-resources.md`（新增"HTTP 传输"一节）、`docs/security/export-encryption.md`（新）；`.planning/outputs-encryption-and-mcp-http-202612/`
> **Read-only:** 8 条开放 PR 改动的全部文件，特别是 `src/processing/framework/output_export.{h,cpp}`、`src/agent/mcp_server.cpp`、`src/agent/mcp_resources.cpp`、`src/cli/outputs_commands.cpp`、`src/cli/cli_commands.cpp`、`src/app/main.cpp`（Phase 0 取完整清单）；`.github/workflows/**`；`pi/**`（桥接侧的 HTTP 客户端接线列为后续项，→ 05）；`vendor/**`；`src/core`、`src/gui`
> **Baseline captured:** 2026-12-24 · `origin/master` = `8de0c23f4`（2026-12-22）· open PRs 8 · 仓库 Qt 模块：Core Gui Widgets Concurrent Network Svg Xml Sql Multimedia（无 HttpServer）

## Mission

产物管理已经做到四期（目录与导出、订阅与索引、归档与下载中心、格式转换与 STAC 发布），但从一期起就有两件事每次都被记为"后续"：**导出加密**与 **MCP 的网络传输**。四期 PR_BODY（#2740）的原话是"导出加密（仓库无加密原语）→ 继续列为后续"、"MCP 多会话/网络传输的真实落地 → 继续列为后续"。在 `origin/master` 上，`git grep -l -i -E 'encrypt|cipher|aes|ChaCha'` 在导出链路（`output_export.*`、`outputs_commands.cpp`）为 0 文件，`git grep -l -i -E 'streamable|--mcp-http|mcp_http|QHttpServer'` 在 `src/agent`、`src/cli` 为 0 文件，`QTcpServer` 在 `src` 下也是 0 文件。

这两项缺口的后果很实际。导出：`asset:export` 产出的目录、分卷与 STAC 发布包都是明文，含位置敏感数据（测绘成果、未发表的研究数据）时无法直接经邮件或网盘交付，用户只能自己找压缩软件加口令——而那一步脱离了 manifest 与校验链。传输：`exp-rs --mcp` 只有 stdio 一种形态，一个 Pi 会话独占一个进程，远程或多个客户端无法共用同一个执行权威；MCP 规范的 Streamable HTTP 传输正是为此而设。

做完之后：新增**口令保护的导出包**——`sicnu.export-vault/1` 容器格式（认证加密：密钥由口令经 PBKDF2 派生，逐文件流式加解密，manifest 以明文头部存放文件名、大小与 sha256 以便不解密即可校验完整性；口令不落盘、不出现在日志），CLI `outputs pack` / `outputs unpack`（ADR 0211 退出码），Dock 提供口令输入对话框；新增 **MCP Streamable HTTP 传输（本地回环）**——`exp-rs --mcp-http <port>` 语义的独立桥接模块，只监听 `127.0.0.1`，单个客户端会话、无鉴权（回环限定），请求经 `McpServer` 既有公开接口处理，通知经 SSE 返回；CLI 与入口接线因文件被开放 PR 持有而列为后续项，本 track 交付模块、测试与文档。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 8de0c23f4..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`，路径并集列入 BASELINE.md 的 `OWNED_BY_OPEN_PR` 表；本文依赖但被持有的文件（`output_export.{h,cpp}`、`mcp_server.cpp`、`cli_commands.cpp`、`main.cpp`、可能的 `main_window_docks.cpp`）只读调用其 `origin/master` 版本的公开接口；本文 Write scope 与之重叠的文件一律改列后续项并记 DECISIONS.md。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；`.planning/outputs-management-download/PR_BODY.md`、`.planning/outputs-management-phase2-202612/PR_BODY.md`、`.planning/outputs-management-phase3-202612/PR_BODY.md`、`.planning/outputs-phase4-publish-convert-202612/PR_BODY.md` 的 OUT_OF_SCOPE 各节（四期都记录了这两项）；`docs/adr/0211-cli-error-contract-vs-agent-envelope-adapter.md`（退出码表粘入 BASELINE.md）；MCP 规范中 Streamable HTTP 传输的定义（`POST` 携带 JSON-RPC、`Accept: application/json, text/event-stream`、通知经 SSE、`DELETE` 结束会话、`Mcp-Session-Id` 头）粘入 BASELINE.md。
5. 接口盘点写入 BASELINE.md：`output_export.h` 的公开函数（复制/打包/分卷/manifest 的入口与参数）；`McpServer` 的公开接口（`handleMessage` 一类的请求处理入口、通知回调、`setDataManager` 等依赖注入点）——HTTP 桥接只依赖这些；`QMessageAuthenticationCode` / `QCryptographicHash` 在仓库中的既有用法（`src/agent/cartography/export_manifest.cpp` 等）；Qt 6.8 `Network` 模块可用的原语（`QCryptographicHash`、`QMessageAuthenticationCode`、`QPasswordDigestor`；无 `HttpServer`）。
6. 加密原语选型写入 DECISIONS.md：优先只依赖 Qt（PBKDF2 派生 + HMAC-SHA256 认证 + 经 HKDF/计数器模式构造的流式加密）；若 Qt 原语不足以提供成熟的机密性（例如没有 AEAD），改为"容器格式 + 可插拔后端"，默认后端调用系统工具不可用时类型化拒绝，并把"引入审计过的密码库"记为需要人工决策的事项——**不得自创密码算法**。
7. 落盘 `.planning/outputs-encryption-and-mcp-http-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/outputs-encryption-and-mcp-http-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（核对两项缺口的现状、可依赖的公开接口与开放 PR 的交集）；#2 = Phase 6 对抗审查（P0/P1：口令与派生密钥的内存生命周期与清零、口令进入日志或崩溃记录的路径、容器格式的完整性绕过、错误口令的计时侧信道、HTTP 桥接是否可能绑定到非回环地址、请求体大小上限与并发、SSE 连接泄漏）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + MCP 规范一致性 + ADR 0211 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/outputs-encryption-and-mcp-http-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；HTTP 桥接测试只连接 loopback（随机端口）；CLI 子进程测试沿用 `tests/cli_outputs.py` 范式。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/tdd/SKILL.md` | 容器格式、加解密往返、HTTP 桥接的每条语义先写失败用例 | 1–4 |
| `.agents/skills/codebase-design/SKILL.md` | 加密核心与 HTTP 桥接作为独立深模块，只依赖既有公开接口 | 1–3 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：容器格式 `sicnu.export-vault/1`（明文头：魔数、版本、KDF 参数与盐、逐文件条目的名字 / 大小 / sha256 / nonce；密文体：逐文件流式密文与认证标签）；口令派生 PBKDF2-HMAC-SHA256，迭代次数默认 600,000（OWASP 2023 对 PBKDF2-HMAC-SHA256 的建议值），可由容器头声明；HTTP 桥接默认端口 0（随机），仅回环；单请求体上限 8 MiB。
2. **失败项处置**：Qt 原语不足以提供认证加密 → 按 Phase 0 第 6 步降级为可插拔后端并如实记录，不交付自制密码算法；`McpServer` 的公开接口不足以无侵入地驱动 HTTP 请求 → 以最小的适配层包裹 stdio 协议帧（把 HTTP 请求体转成一行 JSON-RPC 写入、从读出帧取应答），不改 `mcp_server.cpp`；入口接线文件在开放 PR 内 → 列为后续项并在文档中给出接线说明。
3. **命名/编号**：类 `OutputCrypto` / `ExportArchive` / `McpHttpBridge` / `ExportCryptoDialog`；CLI 实现文件 `src/cli/outputs_crypto_commands.{h,cpp}`；CTest 名 `test_output_crypto`、`test_export_archive`、`test_mcp_http_bridge`、`cli_outputs_crypto`；行为决策记录 `docs/adr/0217-export-vault-and-mcp-http.md`（Phase 0 以 `ls docs/adr` 复核——当前 0215、0216 为前两波预留、0213 存在撞号，取第一个空号并记录）。
4. **资源与超时**：加解密流式处理，单文件 ≤ 8 GiB，内存占用与文件大小无关；口令派生 ≤ 1 s；HTTP 桥接单请求处理沿用 `McpServer` 既有超时，SSE 空闲 ≤ 90 s 关闭。
5. **对外动作**：HTTP 桥接只绑定 `127.0.0.1`，不提供监听其它地址的选项；口令只从交互输入或环境变量读取，不接受命令行明文参数；对 origin 只读 `git fetch`；push 仅在 runbook 第 6 步。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节（CLI 与入口接线、Pi 桥接的 HTTP 客户端、网络传输的鉴权与多会话）；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖（若 Phase 0 第 6 步判定需要审计过的密码库，停止出 PR 并写收尾报告说明，由人工决定是否引入）。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 两项缺口自一期起连续四期被记为后续 | `.planning/outputs-phase4-publish-convert-202612/PR_BODY.md`「OUT_OF_SCOPE」："① 导出加密（仓库无加密原语）→ 继续列为后续"、"② MCP 多会话/网络传输的真实落地 → 继续列为后续"；三期为"导出加密；多会话/网络传输；归档事件的生产触发面；知识页预算" |
| 导出链路无加密 | `git grep -l -i -E 'encrypt\|cipher\|aes\|ChaCha' origin/master -- src/processing/framework/output_export.cpp src/processing/framework/output_export.h src/cli/outputs_commands.cpp` → 0 文件 |
| MCP 无网络传输 | `git grep -l -i -E 'streamable\|--mcp-http\|mcp_http\|McpHttp\|QHttpServer' origin/master -- src/agent src/cli` → 0 文件；`git grep -l QTcpServer origin/master -- src` → 0 文件；现有入口为 `src/app/main.cpp:169` 的 `--mcp`（stdio） |
| Qt 模块与可用原语 | `CMakeLists.txt:122`：`find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets Concurrent Network Svg Xml Sql Multimedia …)`（无 HttpServer）；仓库已使用 `QCryptographicHash` / `QMessageAuthenticationCode`（`src/agent/cartography/export_manifest.cpp` 等 6 个以上文件） |
| 依赖文件被开放 PR 持有 | `src/processing/framework/output_export.{h,cpp}`、`src/agent/mcp_server.cpp`、`src/agent/mcp_resources.cpp`、`src/cli/outputs_commands.cpp`、`src/cli/cli_commands.cpp`、`src/app/main.cpp` 均在 8 条开放 PR 的文件并集内；`output_export` 的公开接口在 `origin/master` 可读 |
| 既有导出能力（可复用） | 一至四期：复制 / zip + manifest（`sicnu.output-manifest/1`）、分卷与续传、格式转换、STAC 发布；`.planning/outputs-management-phase3-202612/PR_BODY.md`「Summary」 |
| CLI 错误契约 | `docs/adr/0211-cli-error-contract-vs-agent-envelope-adapter.md` |
| MCP 服务端的依赖注入点 | `src/app/main.cpp:404-405`：`McpServer server; server.setDataManager( mcpDataManager.get() );` |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 加密容器核心 | `OutputCrypto`：`sicnu.export-vault/1` 读写、口令派生、流式认证加解密；往返、错误口令、篡改检测、大文件内存占用测试 |
| B | 导出包编排与 CLI | `ExportArchive`（目录 → 加密包、加密包 → 目录 + 校验）；`outputs_crypto_commands`（`pack` / `unpack`，ADR 0211 退出码）；`test_export_archive`、`cli_outputs_crypto`；分发接线列为后续项 |
| C | Dock 口令对话框 | `ExportCryptoDialog`（输入、确认、强度提示、不记忆口令）；调用 `ExportArchive`；离屏测试；调用点若被开放 PR 持有则列为后续项 |
| D | MCP Streamable HTTP 传输 | `McpHttpBridge`：回环监听、`POST` 请求转 `McpServer`、SSE 通知、`DELETE` 结束会话、请求体上限；loopback 测试（`initialize`、`tools/list`、通知、超限拒绝、非回环绑定被拒）；文档 |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 接口盘点 + 加密原语选型 + 开放 PR 交集 + GOAL/BASELINE 落盘 | 22 |
| 1 | 工作包 A | 84 |
| 2 | 工作包 B | 70 |
| 3 | 工作包 C | 46 |
| 4 | 工作包 D | 76 |
| 5 | 测试收口 + 文档（三份文档、ADR）+ 认证 | 30 |
| 6 | 交叉复核（3 只读子代理） | 18 |
| 7 | 复核发现修复 + Rebase + PR | 14 |

## Required planning files

`.planning/outputs-encryption-and-mcp-http-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含接口盘点表、`OWNED_BY_OPEN_PR` 表、MCP 规范摘录）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. A：`QT_QPA_PLATFORM=offscreen ctest -R test_output_crypto -j1` → 100% passed（往返一致、错误口令被类型化拒绝、任一字节篡改被检出、派生密钥使用后清零）。
2. B：`ctest -R 'test_export_archive|cli_outputs_crypto' -j1` → 100% passed（打包后不解密即可校验清单、解包后 sha256 与清单一致、缺参退出码 = ADR 0211 用法错误码）。
3. C：`ExportCryptoDialog` 离屏用例通过（若调用点被开放 PR 持有，则以对话框自身的离屏测试为准，并在 EVIDENCE.md 记录后续项）；口令不出现在日志 → `rg -n -i 'password|passphrase' src/app/dialogs/export_crypto_dialog.cpp` 的命中行均不含 `qDebug` / `qWarning` / 日志写入。
4. D：`ctest -R test_mcp_http_bridge -j1` → 100% passed（`initialize` 与 `tools/list` 经 HTTP 往返、通知经 SSE 到达、超过 8 MiB 的请求体被拒绝、绑定非回环地址被拒绝、`DELETE` 后会话失效）。
5. 口令不落盘、不进命令行 → `git grep -n -E '--password|--passphrase' -- src/cli/outputs_crypto_commands.cpp` → 0 命中。
6. 一至四期回归不受影响 → `ctest -R 'test_output_catalog|test_output_export|cli_outputs' -j1` → 100% passed（既有失败逐条标注归属）。
7. PR_BODY 写明「未使用 CI，验收全部来自本地命令」并列出"后续项"节（CLI 分发与入口接线、Pi 桥接 HTTP 客户端）；`git diff --name-only origin/master -- .github` → 无输出；`git diff --name-only origin/master` 与 `OWNED_BY_OPEN_PR` 表无交集。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/outputs-encryption-and-mcp-http-202612/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/outputs-encryption-and-mcp-http-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-outputs-encryption-and-mcp-http-202612 -b zcode/outputs-encryption-and-mcp-http-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/outputs-encryption-and-mcp-http-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。
4. 每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
6. `git push -u origin zcode/outputs-encryption-and-mcp-http-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/outputs-encryption-and-mcp-http-202612 --title "feat: 口令保护的导出包（sicnu.export-vault/1）与 MCP Streamable HTTP 传输（本地回环）" --body-file .planning/outputs-encryption-and-mcp-http-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用、Qt 原语不足以提供认证加密且需人工决定引入密码库）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
