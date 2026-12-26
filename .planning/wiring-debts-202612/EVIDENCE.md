# EVIDENCE — wiring-debts-202612

每条能力声明 → 本地命令 + 退出码。未执行的事项显式标注 `not-executed`。

## Phase 0 — 基线审计

- `git fetch origin --prune` → exit 0
- `git rev-parse origin/master` → `33dbcba45762ec9bece2c8a965f6bf9fa2946757`（= GOAL 基线）
- `git log --oneline 33dbcba45..origin/master` → 空（exit 0，无新提交）
- `gh auth status` → exit 0（WindWang2，keyring）
- `gh pr view 2873` / `gh pr view 2872` → 正文读取成功（OUT_OF_SCOPE/后续项与 GOAL "Current state" 表逐条一致；只读正文/标题/文件清单，未读取任何检查状态）
- `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` → `[]`（exit 0）
- 前序 track 记录：`.planning/outputs-encryption-and-mcp-http-202612/{PR_BODY.md,DECISIONS.md,EVIDENCE.md}`、`.planning/run-history-cross-project-and-bridge-sync-202612/{PR_BODY.md,DECISIONS.md}` 读取完成（工作树 `exp-rs-outputs-encryption-and-mcp-http-202612` / `exp-rs-run-history-cross-project-and-bridge-sync-202612` 内）
- 欠账 grep 复现（worktree = origin/master 内容）：
  - `git grep -n -E '"pack"|"unpack"|outputs_pack|outputsCrypto' -- src/cli/cli_commands.cpp` → **0 命中**（exit 1）
  - `git grep -n -E 'history_export|runHistoryCommand|"export"|"prune"|HistoryCommand' -- src/cli/cli_commands.cpp` → 仅 `catalog export` 分支命中（:3398-3399，与 history/outputs 无关）
  - `git grep -n -E 'mcp-http|McpHttpBridge|mcp_http' -- src/app/main.cpp` → **0 命中**（exit 1）
- `cmake --preset linux-dev` → **exit 0**（Generating done，49.6 s）
- 构建：`cmake --build --preset linux-dev --target sicnu_geo_rs_cli sicnu_geo_rs` → 后台执行中（结果回填）
- 资源监控：每 60 s load%/RSS 后台记录（监控进程 exec_5e189a71）。构建期间样本：load% 620–1003（16 核宿主，含并行 epic；远低于 1.5×16=24 核触发线）、单进程 max RSS 0.6–1.7 GB（宿主 62 GB）→ **-j2 全程未降速**（触发条件从未命中，监控留档）
- `git check-ignore -v .planning/wiring-debts-202612/GOAL.md` → 打印决定性负模式 `.gitignore:1022:!.planning/wiring-debts-202612/*.md`，exit 0；`git check-ignore`（无 -v）→ 无输出 exit 1（未忽略 ✓）；`git add --dry-run` → addable ✓（与 outputs-encryption track EVIDENCE :31-32 同形）

### 本机复现欠账（真实二进制）

见 BASELINE §3（接线前 / 接线后两组实测输出对照）。执行方式 = 12-26 的 RED run（把 `cli_commands.cpp`、`main.cpp` 换回 origin/master 版本重建后执行），非 Phase 0 当下——原因与时序如实记于该节开头。

### 构建事件时间线

- 23:42（12-25）首次后台构建启动（`--target sicnu_geo_rs_cli sicnu_geo_rs`，4173 步图）。
- 失败 #1（vendored QGIS TU，**瞬时故障**）：构建在 `src/gui/CMakeFiles/qgis_gui.dir/symbology/qgsrulebasedrendererwidget.cpp` [2799/4173] 停下（`ninja: build stopped: subcommand failed`）——vendored QGIS gui TU，本 track 未触碰 src/core、src/gui、vendored 源；错误详情因首发命令的 `| tail -3` 管道丢失（且管道让 shell 返回码恒为 0——当时误报为"构建完成 exit 0"，已更正）。**坐实为瞬时的依据**：重跑中同一 TU 编译通过（r2 日志 0 个 `error:`，qgis_gui 全段走完进入链接阶段）。同时段共享 16 核宿主 load 13+（并行 epic）。
- 重跑 r2 改用**完整日志落盘**（`> /tmp/wiring_build_targeted.log 2>&1`，不再管道截断）；目标集扩为全部门禁所需（12 个目标：两二进制 + 三个新测试 + 五族既有测试 + 两 fixture + surface_mcp_host），余量 1334 步。
- 失败 #2（**真实接线缺口**，r2 日志 :1276-1280）：走到 [1274/1334] `Linking CXX executable sicnu_geo_rs_cli` →
  ```
  FAILED: [code=1] sicnu_geo_rs_cli
  cli_commands.cpp:3390: undefined reference to `sicnu::cli::commandOutputsCrypto(QString const&, QList<QString>, sicnu::cli::CliIO const&)'
  collect2: error: ld 返回 1
  ```
  `cli_commands.cpp` 自身编译通过（[1263/1334]），`sicnu_geo_rs.dir/main.cpp.o` 亦已编出；全日志仅此一处失败。根因：`outputs_crypto_commands.cpp` 不在 `sicnu_geo_rs_cli` 的源列表（src/cli/CMakeLists.txt:9-30），origin/master 上只被编进测试 shim。处置见 DECISIONS D-12（受裁文件，+2 行）。
- r3（12-26 09:5x，修复后重建，`/tmp/wiring_build_r3.log`）：启动前 free 20%（13G/62G）、load 4.8/16 核 → 两降速触发线均未命中，-j2。
- 纪律：CMAKE_BUILD_PARALLEL_LEVEL=2 硬约束全程未放宽；RSS/负载触发线从未命中。

### 预算线（Budget line，GOAL envelope 要求）

- Phase 0/1 交界的"用例+实现+定向测试 ≤ 30 分钟"在本 track 的 A/B/C 三处均被**共享宿主的首次全量构建**超出（23:42 起构建 `sicnu_geo_rs_cli`+`sicnu_geo_rs`，需先从零编 `qgis_core` 等 ~1500+ TU；ccache 命中率 64.8%，miss 部分遇并行 epic 争用致 -j2 进度 ~1-2 TU/min）。处置：等待 + 按规则记录，不提速（-j 上限是硬约束）。Node 侧验证（r45/no_drift/bridge_parity/mcp_bridge + 12 邻接套件，69 项）已在等待窗口内先行完成并全绿。

## Node 侧验证

**构建前（二进制缺失时）** `node --test pi/test/r45_c_http_transport.test.mjs` → 4 pass / 1 honest skip（`sicnu_geo_rs binary missing — NOT_EXECUTED here`）。当时的 4 个通过项里，stub 往返用例对我草稿里的一个真实缺陷是**盲的**——见下文 D-14。

**最终（真实二进制在位，mcp_bridge.ts 定稿）**

- `node --test pi/test/r45_c_http_transport.test.mjs` → **5 pass / 0 fail / 0 skipped，退出码 0**
  - ✔ endpoint parsing（回环三形接受；非回环 IP/主机名/https/无端口/垃圾 → typed 错误；根路径归一到 `/mcp`、显式路径保留）
  - ✔ misconfigured endpoint → `HTTP_ENDPOINT_INVALID`，spawn 计数 = 0（不落子、不回退 stdio）
  - ✔ env 未设置 → stdio 路径不变（spawn 恰 1 次 + tools/call 往返 + generations=1）
  - ✔ HTTP 往返（**严格 stub**：仅 `/mcp`，其它路径照 C++ 契约回 404 `unknown endpoint`）：initialize 无会话头 → 200+Mcp-Session-Id；tools/list 带会话头；notifications/initialized → 202；stop() → DELETE 带会话 id；请求路径集合恰为 `["POST /mcp", "DELETE /mcp"]`
  - ✔ **真实入口**：`sicnu_geo_rs --mcp-http 0` + 桥接 initialize + tools/list + 握手身份 + DELETE（905 ms）
- `node --test pi/test/no_drift.test.mjs` → **4/4 pass，退出码 0**（门禁 4 原文命令）；与 `bridge_parity.test.mjs` 合跑 7/7（传输单实现守卫、F-PI-1/F-PI-2 锚点、failDesyncedStream 恰 2 次出现均保持）
- stdio 回归（`mcp_bridge`、`bridge_parity`、`prompts_bridge`、`resources_bridge`、`resources_subscribe_bridge`、r18×2、r21、r25_c、r29×2、r30×2、r42、r40、r43×3 共 18 个文件）→ **102 tests：99 pass / 0 fail / 3 skipped**，退出码 0。3 个 skip 均为 `r42_c_pending_namespace` 的 frozen 1.10.0 版本记录（`pi 1.10.0 devDependency missing (1.11.0) — NOT_EXECUTED here`，PR #2872 已记录的既有诚实 skip），与本 track 无关。

## C++ 门禁（最终接线版；二进制 12-26 10:14 重链）

环境：`QT_QPA_PLATFORM=offscreen`、`ctest --preset linux-dev -j1`，逐条按 GOAL 完成门禁原文的正则执行，日志 `/tmp/wiring-ctest/gate{1,2,3,5}.log`。

| 门禁 | 命令 | 结果 |
| --- | --- | --- |
| 1 (A) | `ctest -R 'test_cli_outputs_crypto_dispatch\|cli_outputs_crypto'` | **100% tests passed out of 4**，exit 0 |
| 2 (B) | `ctest -R 'test_cli_history_dispatch\|cli_history_export'` | **100% tests passed out of 5**，exit 0（含 `cli_history_export_fixture_setup`） |
| 3 (C) | `ctest -R 'test_mcp_http_entry'` | **100% tests passed out of 2**，exit 0 |
| 5 (既有路径) | `ctest -R 'test_output_crypto\|test_export_archive\|test_mcp_http_bridge\|test_run_record_export\|test_cli_outputs'` | **100% tests passed out of 45**，exit 0 |

新测试二进制直跑（同一批二进制）：`test_cli_outputs_crypto_dispatch` 3 cases / 90 assertions；`test_cli_history_dispatch` 3 / 170；`test_mcp_http_entry` 2 / 43（WARN 行记录冷启动到端口公告 **803–804 ms**，预算 ≤ 10 s）。

**门禁 A/B 的 `--help` 子句：未达成**（`outputs --help` 不含 pack/unpack、`history --help` 不含 export/prune——接线前后输出逐字相同）。机制、选项与不自我裁定的理由见 DECISIONS D-13；同一意图经 E-6 四元组发现面交付并有断言（BASELINE §3）。

## RED run（新测试对"无接线"二进制确实会红）

做法：`cp` 备份接线版 → `git show HEAD:… >` 覆盖 `src/cli/cli_commands.cpp`、`src/app/main.cpp`（`git diff --stat` 对这两个文件为空 = 已回到 origin/master 内容）→ 重建两二进制（`/tmp/wiring_build_red.log`，`BUILD_EXIT=0`）→ 跑三个测试二进制 → 恢复接线版 → 重建（`/tmp/wiring_build_r9.log`，`BUILD_EXIT=0`，二进制 10:14:46 / 10:14:49）。`src/cli/CMakeLists.txt` 的源列表改动不回退，故唯一变量是路由/入口分支。

| 测试二进制 | 对无接线二进制 | 对接线版 |
| --- | --- | --- |
| `test_cli_outputs_crypto_dispatch` | **0 passed / 3 failed**（exit 42） | 3 / 3 passed |
| `test_cli_history_dispatch` | **1 passed / 2 failed**（exit 42；通过的是 vocabulary 用例——它断言的族 usage 串本就在主干上，是发现面断言而非接线断言） | 3 / 3 passed |
| `test_mcp_http_entry`（仅第 1 用例） | **1 failed**（exit 42；旧二进制不认识 `--mcp-http`，启动 GUI，60 s 内无端口公告） | 2 / 2 passed |

RED run 中 GUI 进程跑在隔离的 `HOME`/`XDG_*`（`/tmp/wiring-red.*`）下；旧二进制往隔离 HOME 写了 3 个状态文件——若用真实 HOME 即是对本机用户环境的改动。结束后 SIGTERM 清理、`pgrep` 核对无 `--mcp-http` 残留进程，临时目录已删。

## 真实二进制运行暴露、已在草稿阶段修掉的缺陷

这些都是在"代码/测试写完、Node 侧看起来全绿"之后，只有真实二进制才暴露的：

1. **链接缺口**（产品侧）：`outputs_crypto_commands.cpp` 不在 CLI 目标 → D-12。
2. **`--help` 假设**（我的测试与文档）：`<cmd> --help` 到不了命令族 → 路由层草案分支删除、两处 `--help` 断言换成 E-6 发现面、`docs/cli/outputs.md` 一句不实陈述改正 → D-13。
3. **桥接端点路径**（产品侧，TS）：`EXP_RS_MCP_HTTP=http://127.0.0.1:<port>` 的路径是 `/`，真实服务端只在 `/mcp` 服务 → 404 `unknown endpoint`。我自写的 stub 对任何路径都应答，把它掩盖了 → 桥接把空/根路径归一到 `/mcp`（D-14）；stub 改严格并断言请求路径集合。
4. 测试草稿 bug（均在我新写的测试里）：popen 环境变量拼接未加引号（含空格的口令会被 `env` 拆开）；stdin 未隔离（终端下手跑会进交互式口令提示而挂住）；envelope 解析假设 stdout 仅一行；清单摘要 shell 出去调 openssl（改用进程内 `sicnu::outputs::sha256Bytes`）；一处手误的孤立单引号；`unpack` 用法串抄错（`<vault.vault>` → 实际常量 `<vault>`）；r45 的 `const lineAt` 在循环内被重新赋值（首行恰为 JSON 时提前 return 才没触发）；r45 子进程 stderr 管道无人消费。
5. **"端口已释放"判定写错**（我的测试）：不带 `SO_REUSEADDR` 的 bind 在服务端先关连接留下的 TIME_WAIT 面前必然失败，与监听套接字是否释放无关。改为 connect 被拒 + 带 `SO_REUSEADDR` 可重绑 + **同端口重新拉起真实入口**。

## OUT_OF_SCOPE（本 track 发现，不修）

- `outputs_crypto_commands.{h,cpp}` 顶部注释（"Dispatch wiring lands in cli_commands.cpp AFTER open PR #2863 merges …"）与 `tests/CMakeLists.txt:2249-2254` 的 shim 注释（"…the follow-up wiring swaps the shim for the real CLI…"）接线后已过时。前者所在文件 GOAL 限定"仅签名对齐；命令体不改"，后者限定"只追加注册行"，且注释更新非达成门禁所必需 → 不改。纯注释，无 P0/P1。
- `sicnu_geo_rs --help`（GUI 二进制）没有任何 help 处理，会直接启动 GUI；`--mcp` 同样不可经 `--help` 发现。既有现状，非本 track 引入；门禁 C 不含 help 要求。**探测此行为的代价**：一次 offscreen GUI 启动（被 `timeout 20` 终止）；已核对 `~/.config`、`~/.local/share`、`~/.cache` 零文件变更。
- `<cmd> --help` 对全部 CLI 3.0 命令都由全局 Unified Help 投影应答、到不了命令族（D-13 的 (a) 项）——待裁决策，非缺陷。
- `outputs_commands.cpp` 的族 usage 串与 `kKnownSubs` 不含 pack/unpack，故 `outputs frobnicate` 的 E-6 `expected` 里看不到这两个动词（`history` 族无此问题：`kHistoryUsage` 含 export/prune）。改它需动 `outputs_commands.cpp`（不在 Write scope）。P3。

## 静态门禁断言（无需二进制，先行执行）

- 存在性断言两条（goal-template 原文命令）→ **输出均为空，exit 0**（无 MISSING）✓
- `grep -c '跨项目视图' docs/adr/0213-run-history-record.md` → **1**（≥1 ✓）
- `grep -c 'Pending ADR amendment' docs/adr/README.md` → **0**（exit 1 = 无命中 ✓）
- `grep -cE '\-\-password|\-\-passphrase' src/cli/cli_commands.cpp src/cli/outputs_crypto_commands.cpp` → **0 / 0**（✓）
- `grep -ciE 'QHostAddress::Any|0\.0\.0\.0' src/app/main.cpp src/agent/mcp_http_bridge.cpp` → **0 / 0**（✓）
- `git diff --name-only origin/master -- .github` → **空**（✓）
