# feat: 接线收口 —— outputs pack/unpack、history export/prune、--mcp-http 入口、ADR 0213 落位与桥接 HTTP 客户端

**未使用 CI，验收全部来自本地命令。** 本 track 不读取任何远端运行结果或 PR 检查状态；每条能力声明对应一条本地命令及其退出码，完整记录见 `.planning/wiring-debts-202612/EVIDENCE.md`，未执行的项显式标注 `not-executed`。

## 摘要

12-25 合入的 13 条 PR 留下了同一类欠账：模块、命令体、测试、文档全部交付，只差最后一步接线（入口文件当时被开放 PR 持有）。本 PR 把这些入口接通，并补上**从真实 CLI 二进制与真实程序入口出发**的端到端验证。不新增功能面，命令体文件零改动。

两件与前序 PR 的记录不一致、需要 reviewer 知道的事：

1. **"接一行路由即可"并不够。** `outputs_crypto_commands.cpp` 从未被编进真实 CLI（`sicnu_geo_rs_cli` 的源列表里没有它，#2873 只把它编进了测试专用 shim）。只加路由，链接即报 `undefined reference to sicnu::cli::commandOutputsCrypto`（本地实测）。因此本 PR 另加 `src/cli/CMakeLists.txt` 两行——**该文件不在本 GOAL 的 Write scope 内**，属自我裁定，详见下方"受裁文件"。
2. **完成门禁 A/B 的 `--help` 子句按原文未达成。** `<cmd> --help` 在命令分发之前就被全局 Unified Help 6.0 投影应答（`main_cli.cpp` 的 `runHelpProjections`），到不了命令族；接线前后 `outputs --help` / `history --help` 的输出逐字相同。要改变它需要一处影响**全部** CLI 3.0 命令 `--help` 退出码的行为变更，这不是接线 track 该单方决定的——如实上报，待裁。

| WP | 交付 | 关键验证（本地） |
| --- | --- | --- |
| A `outputs pack/unpack` | `cli_commands.cpp` outputs 分支路由 → `commandOutputsCrypto`（+6 行）；`outputs_crypto_commands.cpp/.h` 加入 CLI 目标（+2 行）；`tests/test_cli_outputs_crypto_dispatch.cpp`（3 用例：E-6 用法与发现面 / 往返 + 错误口令 E-3 不落明文 + verify 链 / 后端不可用 E-5）；`docs/cli/outputs.md` 转正式用法 | `ctest -R 'test_cli_outputs_crypto_dispatch\|cli_outputs_crypto' -j1` → **100% (4)** |
| B `history export/prune` | history 分支路由 → `commandHistoryExport/Prune`（+6 行）；`tests/test_cli_history_dispatch.cpp`（3 用例：族 usage 含两动词 / json+csv 同记录集且脱敏 / prune 默认 dry-run 零删除、`--apply` 显式、pinned 幸存）；`docs/cli/history.md` 转正式用法 | `ctest -R 'test_cli_history_dispatch\|cli_history_export' -j1` → **100% (5)** |
| C `--mcp-http <port>` | `main.cpp` 参数解析 + 启动分支（0 = 随机端口，stdout 一行 `{"mcp_http_port":N}`；只绑 `127.0.0.1`，无地址参数面）；补齐 `start()` 里除 stdio reader 外的两个公开注册；`tests/test_mcp_http_entry.cpp`（启动 / initialize 往返 / SIGTERM / 端口释放 + **同端口重启** / 缺参拒绝）；`docs/headless/README.md`、`docs/agent/mcp-resources.md` | `ctest -R test_mcp_http_entry -j1` → **100% (2)**；冷启动到端口公告 ~800 ms |
| D ADR 0213 落位 + 桥接 HTTP | "跨项目视图"全文 → ADR 0213 Decision 第 8 条，README 待办节删除；`pi/mcp_bridge.ts` 类内 HTTP 传输分支（`EXP_RS_MCP_HTTP`）；壳层最小分支；`pi/test/r45_c_http_transport.test.mjs`（5 用例）；`pi/README.md` | `node --test pi/test/r45_c_http_transport.test.mjs` → **5/5，退出码 0**（含真实入口）；`node --test pi/test/no_drift.test.mjs` → **4/4，退出码 0** |

## 已接通 / 未接通

**已接通**

| # | 欠账 | 证据（本地） |
| --- | --- | --- |
| 1 | `outputs pack` / `outputs unpack` 从真实 CLI 可达 | 接线前二进制：`unknown subcommand 'pack'`（E-6）；接线后：无参 → E-6 + 该动词用法，带口令 → `ok:true, entries=3`。`test_cli_outputs_crypto_dispatch` 对无接线二进制 0/3 通过，对接线版 3/3 |
| 2 | `history export` / `history prune` 从真实 CLI 可达 | 接线前二进制：`unknown history subcommand`（E-6）；接线后：export rows=4、prune dry-run 库不变。`test_cli_history_dispatch` 对无接线二进制 2 个用例失败，对接线版 3/3 |
| 3 | `--mcp-http <port>` 程序入口 | `test_mcp_http_entry` 2/2；对无接线二进制失败（旧二进制启动 GUI、无端口公告） |
| 4 | ADR 0213 "跨项目视图"落位 | `grep -c '跨项目视图' docs/adr/0213-run-history-record.md` → 1；`grep -c 'Pending ADR amendment' docs/adr/README.md` → 0 |
| 5 | 桥接侧 HTTP 客户端 | r45 5/5（真实 `sicnu_geo_rs --mcp-http 0` + 桥接 initialize / tools/list / DELETE） |

**未达成 / 待裁**

| # | 项 | 现状 | 说明 |
| --- | --- | --- | --- |
| 1 | 完成门禁 A 子句："`outputs --help` 含 `pack` 与 `unpack`" | **未达成** | `--help` 由全局投影在分发前应答；Write scope 内无法改变。发现面改经 CLI 3.0 既有约定交付：`outputs pack`（无参）的 E-6 四元组 `error_details.expected` 即该动词用法，有真实二进制断言 |
| 2 | 完成门禁 B 子句："`… history --help` 含 `export` 与 `prune`" | **未达成** | 同上。发现面：`history frobnicate` 的 E-6 `expected` 携带完整族 usage（含两动词），有断言 |
| 3 | （待裁决策，非缺陷）是否让 `<cmd> --help` 到达命令族 | 提议 | 改法：`main_cli.cpp` 在 command-mode 下把 `--help` 交给命令族（一处）。代价：**所有** CLI 3.0 命令的 `--help` 从"全局帮助、exit 0"变为"E-6 用法、exit 6"，属 ADR 0211 稳定契约上的行为变更。若认可，可在本 PR 续跑补上，届时门禁 A/B 子句即达成 |
| 4 | `outputs frobnicate` 的 E-6 `expected` 看不到 pack/unpack | 未做（P3） | 族 usage 串与 `kKnownSubs` 在 `outputs_commands.cpp`（不在 Write scope）。`history` 族无此问题 |
| 5 | `outputs_crypto_commands.{h,cpp}` 与 `tests/CMakeLists.txt` shim 块里"接线待 #2863 合入"的注释已过时 | 未做（纯注释） | 前者 GOAL 限定"仅签名对齐；命令体不改"，后者限定"只追加注册行" |

## 受裁文件（Write scope 之外）

`src/cli/CMakeLists.txt`（+2 / −0，`git diff origin/master -- src/cli/CMakeLists.txt`）：在 `sicnu_geo_rs_cli` 的源列表追加 `outputs_crypto_commands.cpp` 与 `.h`，与该列表中每个命令族的写法一致。不在 GOAL 的 Write scope 明文清单内；开放 PR 为 0，该文件不被任何 PR 持有。按仓库先例（#2873 对 CHANGELOG.md 的自我裁定）处理：最小纯新增 + 记入 `DECISIONS.md` D-12 + 在此声明。**如实说明：该文件不能"无痕摘除"**——移除即回到链接失败，WP A 须整体退回为未接通。

其余均在 Write scope 内：`.gitignore` 仅追加白名单（runbook 第 2 步）；`tests/CMakeLists.txt` 仅追加三个注册块（+39 / −0）。命令体文件（`outputs_crypto_commands.cpp`、`history_commands.cpp`、`output_crypto.*`、`export_archive.*`、`run_record_export.*`、`mcp_server.cpp`、`mcp_http_bridge.{h,cpp}`）零改动。

## Verification（local only）

| Gate | 命令 | 结果 |
| --- | --- | --- |
| 1 | `ctest -R 'test_cli_outputs_crypto_dispatch\|cli_outputs_crypto' -j1` | 100% (4) |
| 2 | `ctest -R 'test_cli_history_dispatch\|cli_history_export' -j1` | 100% (5) |
| 3 | `ctest -R test_mcp_http_entry -j1` | 100% (2)；`rg 'mcp-http' src/app/main.cpp` ≥ 1；`rg -i 'QHostAddress::Any\|0\.0\.0\.0' src/app/main.cpp src/agent/mcp_http_bridge.cpp` → 0 |
| 4 | `node --test pi/test/r45_c_http_transport.test.mjs`；`node --test pi/test/no_drift.test.mjs` | 均退出码 0 |
| 5 | `ctest -R 'test_output_crypto\|test_export_archive\|test_mcp_http_bridge\|test_run_record_export\|test_cli_outputs' -j1` | 100% (45) |
| 6 | `rg -n -E '--password\|--passphrase' src/cli/cli_commands.cpp src/cli/outputs_crypto_commands.cpp` | 0 命中 |
| 7 | `git diff --name-only origin/master -- .github` | 空 |
| 8 | 存在性断言两条（goal-template 原文） | 输出为空 |
| 9 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | 0（本 track 全部 planning 文件同查亦为 0） |
| 10 | `bash scripts/local-gate.sh --fast` | LOCAL_GATE_PLACEHOLDER |
| 11 | RED run：三个新测试对**无接线**二进制 | 全部会红（见 `EVIDENCE.md` "RED run"） |
| 12 | stdio 回归：18 个桥接套件 | 102 tests：99 pass / 0 fail / 3 skipped（既有的 frozen 1.10.0 记录） |

## Review notes

REVIEW_PLACEHOLDER

## 残差与已知限制（如实）

- 桥接的 HTTP 模式**不开 SSE 通道**：server→client push 由服务端丢弃并记注，消费方退回轮询（与 push-less stdio 服务端同一降级）；进程退出钩子里的 `stop()` 无法等待 DELETE，孤儿回环会话由服务端 crash-recovery 规则收割。均为有意为之，写在 `pi/README.md`。
- 经 Pi 1.11.0 CLI 宿主走 HTTP 的 e2e **not-executed**：r45 覆盖的是桥接对真实服务端；Pi 宿主侧仍只有 stdio 的 e2e（r44）。
- 依赖新增：无（`vcpkg.json` 未动；TS 侧用内建 `fetch`）。构建选项新增：无。
