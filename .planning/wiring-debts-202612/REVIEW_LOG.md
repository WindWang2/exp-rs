# REVIEW_LOG — wiring-debts-202612

Phase 6：三份独立审查，各由一只**只读**子代理完成（每只一项职责，不得再派生子代理；不构建、不跑测试、不执行 `.build/` 下的二进制、不联网、不读 CI/PR 检查状态）。审查对象是提交态 diff `git diff origin/master...HEAD`（审查时 = `24dddc94fa`）。主代理承担全部判断与修复；修复后的复验数字见 EVIDENCE.md「Phase 6 修复后的复验」。

**结论：P0 / P1 = 0。** 台账共 24 条：P2 5 条（AUD-1、ADV-1、SPC-1/2/3），全部修复；P3 19 条，11 条修复、8 条不改并写明理由。终态门禁 `grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → 0。

## 缺陷台账

| ID | 级别 | 状态 | 说明 |
| --- | --- | --- | --- |
| AUD-1 | P2 | fixed | 仓库逐 track 的 `CHANGELOG.md` 惯例，本 track 漏写且无任何 planning 文件提及 → D-16（受裁文件二，纯新增一节） |
| AUD-2 | P3 | justified | #2873 后续项"进程内审计密码库引入"未被本 GOAL 覆盖也未被显式排除 → D-18：人工决策 + default 7，不做，记 OUT_OF_SCOPE |
| AUD-3 | P3 | justified | #2872 后续项 `pathReduced` 未被 store 持久化 → D-18：数据模型缺陷而非接线欠账，不做，记 OUT_OF_SCOPE |
| AUD-4 | P3 | fixed | ADR 0213 落位段落末尾多了一句出处说明，非逐字 → 删除该句 |
| AUD-5 | P3 | fixed | BASELINE §3 用 `git diff --stat` 证明 "HEAD == origin/master" 不严谨 → 改为与骨架提交对比的命令 |
| ADV-1 | P2 | fixed | `test_mcp_http_entry` 只有成功路径会收子进程；缺参用例是无超时的 `waitpid` → `ChildGuard` RAII + 有界等待 |
| ADV-2 | P3 | fixed | 被测桌面二进制继承真实 `HOME` → 子进程 `HOME`/`XDG_*` 隔离（C++ 与 r45 两处） |
| ADV-3 | P3 | fixed | 固定临时目录名；`SeededStore` 构造函数内断言 → 目录名带 pid，`seedExit` 由用例体断言 |
| ADV-4 | P3 | fixed | r45 真实入口用例只发 SIGTERM → 10 s 未退出升 SIGKILL，定时器清除 |
| ADV-5 | P3 | fixed | 失败诊断打印含口令字面量的完整 popen 命令 → 只记录不含 env 前缀的 invocation |
| ADV-6 | P3 | fixed | 端口记号 `+80` / `" 80"` 被接受；`--mcp` 与 `--mcp-http` 的优先级未入文档 → 纯十进制字面量 + 表驱动用例 + `docs/headless/README.md` |
| ADV-7 | P3 | fixed | `localhost` 经操作系统解析器，回环校验管不到解析结果（审查标为"疑似"）→ `pi/README.md` 写明 |
| STD-1 | P3 | justified | `main.cpp` 的 store-provider lambda 与 `mcp_server.cpp` 逐字孪生 → 不改：后者在本 track 是 Read-only（D-7）；后续项为具名工厂 |
| STD-2 | P3 | justified | HTTP 握手簿记镜像 stdio 路径 → 不改：`no_drift` 守卫要求传输单实现，节首注释已写明 |
| STD-3 | P3 | fixed | fetch 选项三处重复 → `httpFetchInit`（`redirect: "error"` 进入类型，全类唯一出口）+ `httpJsonHeaders` |
| STD-4 | P3 | fixed | `notify()` 的传输守卫与其余五处不一致 → `httpSelected` 单一谓词，六处统一 |
| STD-5 | P3 | justified | 三个新测试各自定义 popen / shellQuote / parseEnvelope → 不改：仓库先例逐文件自备（`test_cli_exit_codes_r4.cpp`） |
| SPC-1 | P2 | fixed | PR_BODY 的 local-gate 行是占位 → 已填 |
| SPC-2 | P2 | fixed | REVIEW_LOG 三节是占位 → 本文件 |
| SPC-3 | P2 | fixed | PR_BODY 写 r45 "5 用例 / 5/5"，实际 9 个 → 已更正 |
| SPC-4 | P3 | justified | D-15（拒绝重定向、传输失败分类）超出最小接线 → 保留：default 5 要求桥接只连回环 |
| SPC-5 | P3 | justified | `exprs_status` 的 `transport` 字段未被要求 → 保留：HTTP 由环境变量启用后的可观测性，2 行 |
| SPC-6 | P3 | justified | 缺参拒绝用例未列在 WP C → 保留：钉的是入口自身引入的参数校验（D-6） |
| SLF-1 | P3 | fixed | 复验时的自验发现（非子代理提出）：r45 把 `EXP_RS_MCP_BIN` 当作 GUI 二进制的首选位置，而该变量在全套件里的语义是"用 `--mcp` 拉起的替身宿主"；把宿主暴露给其它端到端套件后，r45 的真实入口用例拉起的是不认 `--mcp-http` 的 `surface_mcp_host` → r45 改为只按构建路径定位桌面二进制 |

## Review #1 — 基线审计（子代理 #1）

**职责**：独立核对五处欠账在 `origin/master` 上的现状、本 track 记录的关键事实（D-12 / D-13 / D-14）、ADR 落位是否逐字、前序 track 的后续项与本 track 范围是否对得上、RED run 的逻辑是否自洽。只用 `git show origin/master:<path>` / `git grep … origin/master` 与读文件。

| 项 | 结论 | 要点 |
| --- | --- | --- |
| A1 `outputs pack/unpack` 未路由 | 属实 | `cli_commands.cpp` 0 命中；`kKnownSubs`（`outputs_commands.cpp:209-212`）不含 pack/unpack；`commandOutputsCrypto`（`outputs_crypto_commands.h:25`）存在但无调用方 |
| A2 `history export/prune` 未路由 | 属实 | `commandHistory`（`history_commands.cpp:211`）只接受 list/show；`commandHistoryExport` :266、`commandHistoryPrune` :307 存在但无路由 |
| A3 `--mcp-http` 无入口 | 属实 | master 的 `src/app/main.cpp` 对 `mcp-http|mcp_http|McpHttpBridge` 0 命中 |
| A4 README 待办节 | 属实 | `docs/adr/README.md:236` "Pending ADR amendment"，含完整的跨项目视图段落 |
| A5 桥接无 HTTP | 属实 | master 的 `pi/mcp_bridge.ts` 对 `http|fetch(` 0 命中，只有 `spawn(..., ["--mcp", …])` |
| D-12（TU 不在 CLI 目标） | 属实 | `src/cli/CMakeLists.txt:9-27` 的 `add_executable(sicnu_geo_rs_cli …)` 不含该 TU；只进了 `cli_outputs_crypto_shim`（`tests/CMakeLists.txt:2255-2258`）。只加路由链接必失败 |
| D-13（`--help` 到不了命令族） | 属实 | `main_cli.cpp:314` 在分发（:376）之前调用 `runHelpProjections`；`help_cli_projections.cpp:160-171` 只要 argv 有以 `--help` 开头的词就接管，:204-207 `showHelp(0)` |
| D-14（单一 `/mcp` 端点） | 属实 | `mcp_http_bridge.h:47` 默认 `/mcp`；三处 `pendingPath != endpointPath` → 404 `unknown endpoint`（`.cpp:632/670/695`） |
| C ADR 逐字落位 | AUD-4 | 段落文本一致，仅末尾多一句出处说明 → 已删除 |
| #2873 后续项 1–3 | 已覆盖 | pack/unpack、`--mcp-http`、桥接 HTTP 均由本 track WP A/C/D 交付 |
| #2873 "网络传输鉴权与多会话" | 已显式排除 | GOAL default 6 原文 |
| #2873 "审计密码库" | AUD-2 | 既未覆盖也未排除 → D-18 |
| #2872 `pathReduced` | AUD-3 | 既未覆盖也未排除 → D-18 |
| CHANGELOG 惯例 | AUD-1 | 30 节逐 track 记录；本 track diff 对 `CHANGELOG.md` 为空 → D-16 |
| E RED run 逻辑 | AUD-5 | 结论成立（骨架提交 `0e5b530ddb` 的两文件内容 = master），但所引命令本身证明不了 → 措辞已改 |

审计**未验证**的范围（其自述）：BASELINE §3 / EVIDENCE 里的运行时声明只核了与提交拓扑的逻辑一致性，没有复跑；#2872/#2873 合入内容与其 planning 文档是否一致未核。

## Review #2 — 对抗审查（子代理 #2）

**职责**：从安全与健壮性角度尝试击穿本次改动，对应 GOAL 列出的四个 P0/P1 问题。每条结论带 file:line 与引用代码；只凭阅读，不执行。

**GOAL 点名的四个问题——全部核实为不成立：**

| GOAL 问题 | 结论 | 依据 |
| --- | --- | --- |
| 路由是否可能绕过既有审批或退出码契约 | 否 | 两个分支逐字转发 `commandOutputsCrypto` / `commandHistoryExport` / `commandHistoryPrune`，路由层不产生退出码；`history prune` 默认 dry-run（`history_commands.cpp:355-358`），`--apply --dry-run` → E-6，`DELETE FROM` 只在 `applyRunHistoryPrune`（`run_record_export.cpp:372`）且受显式 `--apply` 约束；`planRunHistoryPrune` 走 `openReadOnly` 只列举 |
| `--mcp-http` 是否可能绑到非回环地址，或在无 `--mcp` 数据管理器的情况下启动 | 否 | 入口没有地址参数，恒为 `bridge.listen(QHostAddress::LocalHost, …)`（`main.cpp:452-453`），`McpHttpBridge::listen` 再次拒绝非回环（`.cpp:236-239`）；HTTP 分支位于 `if (mcpMode \|\| mcpHttpMode)` 内、全部共享装配之后、`listen()` 之前 |
| 桥接 HTTP 分支是否破坏 stdio 路径与漂移守卫 | 否 | env 未设置时两个传输字段为 null，各新增分支均被守卫拦住；`failDesyncedStream(` 恰 2 次、启动 deadline 的 try/race/finally 锚点匹配、`no_drift` 禁用模式 0 命中、`redirect: "error"` 覆盖全部 fetch |
| 口令是否可能经 argv 泄漏 | 否 | `obtainPassword` 只取 `SICNU_EXPORT_VAULT_PASSWORD` 或关回显的提示；路径上没有任何 `--password` 类处理；openssl 子进程经环境变量拿派生密钥（`output_crypto.cpp:1590-1636`，用后擦除并 unset）；口令在任何 envelope 打印前已 `secureWipeString` |

**其余逐项（A1–D4）**：B1–B7、C1–C6、D1、D2、D4 全部 OK；D3 为 ADV-1 / ADV-2。细节：`--mcp` + `--mcp-http` → HTTP 胜出且无第二个事件循环；`--export-tools` / `--list-tools` 对两种 MCP 模式保持既有优先级；绑定失败 → `EXIT_FAILURE` 并走共享 teardown，栈上的 `bridge` 先于它引用的 unique_ptr 析构；端口公告是 HTTP 模式下唯一的 stdout 输出；HTTP 模式的并发请求共用 `starting`，每个 fire-and-forget 的 fetch 都有 `.catch` / `.then`，`httpPostMessage` 在 `finally` 里清除定时器与 abort 监听；`2130706433` / `127.1` / `0x7f000001` 经 WHATWG 归一后都是 `127.0.0.1`（仍是回环），`[::ffff:127.0.0.1]`、`localhost.`、大写主机名 fail-closed 或被归一；r45 的重定向 canary 在守卫被移除时会响。

**提出的问题**：ADV-1（P2）、ADV-2 – ADV-6（P3）、一条"疑似——未坐实"（`localhost` 解析器 → ADV-7）。

**主代理的独立核实**：ADV-6 的前提（收紧前 Qt 会接受 `+80`）审查方自述未能在 Qt 上钉死；主代理以探针程序对本机 Qt 6.12.1 实测 `QString::toULong`：`"+80"` → 80 ok、`" 80"` → 80 ok、`"-1"` / `"0x50"` / `"80abc"` / `""` → ok=false（EVIDENCE.md「Qt 端口记号探针」）。

## Review #3 — Standards / Spec 审查（子代理 #3）

**职责**：按 `.agents/skills/code-review` 的两轴审查。Standards 轴 = `.agents/AGENTS.md` §3 四准则 + §6 + ADR 0211 + ADR 0122 + 固定的代码坏味道基线；Spec 轴 = GOAL.md（Write scope、Read-only、Autonomy defaults 1–7、Completion gate 1–9）+ DECISIONS.md。

### Standards

硬性违规 0 条。5 条均为判断项：

| ID | 坏味道 | 位置 | 处置 |
| --- | --- | --- | --- |
| STD-1 | Duplicated Code | `main.cpp` 的 store-provider lambda vs `mcp_server.cpp:697-705` | 不改（Read-only 约束；D-7） |
| STD-2 | Duplicated Code | `mcp_bridge.ts` `httpStart` vs `spawnAndInitialize` 的握手簿记 | 不改（单实现守卫） |
| STD-3 | Duplicated Code | 三处 fetch 的选项 / 头构造 | 修：`httpFetchInit` + `httpJsonHeaders` |
| STD-4 | 谓词不一致 | `notify()` 只判 `httpEndpoint`，其余五处判 `httpEndpoint \|\| httpConfigError` | 修：`httpSelected` |
| STD-5 | Duplicated Code | 三个新测试各自定义的 popen / shellQuote / parseEnvelope | 不改（仓库先例） |

审查方同时记录的"无发现"项：无无关改动（`cli_commands.cpp` = +1 include + 2 分支；`src/cli/CMakeLists.txt` +2 行）；风格与各文件局部约定一致；无投机的选项或分支。

### Spec

| ID | 类型 | 处置 |
| --- | --- | --- |
| SPC-1 | missing/partial：门禁 5 的 local-gate 结果无处记录 | 修 |
| SPC-2 | missing/partial：门禁 8 的三份审查未入档 | 修 |
| SPC-3 | looks wrong：PR_BODY 的 r45 计数过时 | 修 |
| SPC-4 | scope creep（审查方自判"成立"）：D-15 加固 | 保留 |
| SPC-5 | scope creep（minor）：`transport` 字段 | 保留 |
| SPC-6 | scope creep（minor）：缺参用例 | 保留 |
| SPEC-7 | 已声明的未达成：门禁 1/2 的 `--help` 子句 | 审查方独立核实 D-13 的事实前提为真，认可不自我裁定；待 reviewer 裁决选项 (a) |
| SPEC-8 | 受裁文件：`src/cli/CMakeLists.txt` | 审查方结论："站得住——达成门禁 1 所必需，按 envelope 的 DECISIONS 机制记录到位" |

**逐项核对**：S1 Write scope（除两处受裁与 runbook 第 2 步要求的 `.gitignore` 外全部在内）、S2 Read-only 清单零触碰、S3 default 1/5/7、S4 WP A–D 交付物齐全、门禁 3/4/6/7/9 PASS；门禁 1/2 = DECLARED-NOT-MET（`--help` 子句，D-13）；门禁 5 的 local-gate 子句与门禁 8 在审查时为占位 → 现已填写（见 EVIDENCE）。

## 主代理的自审（子代理启动之前）

D-15 的两处桥接加固来自主代理在 Phase 6 之前按对抗视角的自读：三处 `fetch` 原先都没设 `redirect`（默认跟随重定向，可把请求体重发到非回环地址），以及 `httpSendRequest` 靠错误名分类超时、try 块把传输调用与协议判定混在一起。两者均已在 `24dddc94fa` 修复并由 r45 钉住；本文件的三份审查是在该提交之上做的。

## 复验阶段的自验发现（子代理返回之后）

为了把默认被跳过的两条真实宿主端到端用例（`r25_c_e2e_real_host`、`r40_c_e2e_pi_1_7`）也跑到，主代理以 `EXP_RS_MCP_BIN=<.build/linux-dev/tests/surface_mcp_host>` 复跑了全量 pi 套件。第一次复跑：那两条用例实跑并通过，但 **r45 的真实入口用例失败**（`entry exited (code 0) before announcing a port`）——r45 的候选列表把 `EXP_RS_MCP_BIN` 放在首位，于是拉起的是只认 `--mcp` 的替身宿主 `surface_mcp_host`。这是 r45 自身的隔离缺陷（台账 SLF-1）：默认环境下（变量未设）r45 找到的是真正的桌面二进制，所以门禁的 node 步一直是 9/9，问题只在别的套件需要该变量时暴露。修复：r45 只按构建路径定位桌面二进制（`c928727e36`）。修复后 r45 在变量未设、变量指向替身宿主两种配置下都是 9/9；带宿主的全量套件结果见 EVIDENCE「全量套件 skip 清单」。
