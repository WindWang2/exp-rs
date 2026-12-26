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
- 构建：`cmake --build --preset linux-dev --target sicnu_geo_rs_cli sicnu_geo_rs` → 完成（过程含两次失败，见下文「构建事件时间线」）；Phase 6 修复后的最终重建 `--target sicnu_geo_rs test_mcp_http_entry test_cli_history_dispatch test_cli_outputs_crypto_dispatch`（`/tmp/wiring_build_r10.log`）→ `BUILD_EXIT=0`，13 步，改动的 4 个文件零 error / 零 warning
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

**最终（真实二进制在位，`mcp_bridge.ts` 含 D-14/D-15 与 Phase 6 的 STD-3/STD-4 重整；日志 `/tmp/wiring-node-r45.log`、`/tmp/wiring-node-suite.log`）**

- `node --test pi/test/r45_c_http_transport.test.mjs` → **9 pass / 0 fail / 0 skipped，退出码 0**（1.7 s）
  - ✔ endpoint parsing（回环三形接受；非回环 IP / 主机名 / https / 无端口 / 垃圾 / userinfo 伪装 / `0.0.0.0` / `localhost.` → typed 错误；根路径归一到 `/mcp`、显式路径保留）
  - ✔ misconfigured endpoint → `HTTP_ENDPOINT_INVALID`，spawn 计数 = 0（不落子、不回退 stdio）
  - ✔ env 未设置 → stdio 路径不变（spawn 恰 1 次 + tools/call 往返 + generations = 1）
  - ✔ HTTP 往返（**严格 stub**：仅 `/mcp`，其它路径照 C++ 契约回 404 `unknown endpoint`）：initialize 无会话头 → 200 + `Mcp-Session-Id`；tools/list 带会话头；notifications/initialized → 202；stop() → DELETE 带会话 id；请求路径集合恰为 `["POST /mcp", "DELETE /mcp"]`
  - ✔ 服务端 JSON-RPC 错误原样透传且会话保留
  - ✔ 超时 → `REQUEST_TIMEOUT` + `notifications/cancelled`
  - ✔ 服务端死掉 → `CHILD_EXITED`（retryable），下一次请求重新 initialize（generations 1 → 2）
  - ✔ 重定向被拒（回环 canary 0 命中）
  - ✔ **真实入口**：`sicnu_geo_rs --mcp-http 0`（隔离 `HOME`/`XDG_*`）+ 桥接 initialize + tools/list + 握手身份 + DELETE
- `node --test pi/test/no_drift.test.mjs` → **4/4 pass，退出码 0**（门禁 4 原文命令）；与 `bridge_parity.test.mjs` 合跑 7/7（传输单实现守卫、F-PI-1/F-PI-2 锚点、`failDesyncedStream` 恰 2 次出现均保持）
- 全量 `node --test --test-concurrency=1 pi/test/*.test.mjs`（门禁脚本 node 步的主套件，同一条命令）→ **151 tests：142 pass / 0 fail / 9 skipped，退出码 0**（89 s）。Phase 6 修复前（`24dddc94fa`，门禁日志 `/tmp/wiring-gate-full.log`）与修复后两次运行数字相同。r45 单跑 0 skipped，所以 9 个 skip 全部来自本 PR 未改动的测试文件；其中 3 个是 `r42_c_pending_namespace` 的 frozen 1.10.0 版本记录（`pi 1.10.0 devDependency missing (1.11.0) — NOT_EXECUTED here`，PR #2872 已记录的既有诚实 skip），完整清单见下方「全量套件 skip 清单」。
- 更早一次的 stdio 回归子集（`mcp_bridge`、`bridge_parity`、`prompts_bridge`、`resources_bridge`、`resources_subscribe_bridge`、r18×2、r21、r25_c、r29×2、r30×2、r42、r40、r43×3、r44、mcp_bridge 系列，共 19 个桥接套件文件）→ **106 tests：103 pass / 0 fail / 3 skipped**，退出码 0。

## C++ 门禁（最终接线版；二进制 12-26 10:14 重链）

环境：`QT_QPA_PLATFORM=offscreen`、`ctest --preset linux-dev -j1`，逐条按 GOAL 完成门禁原文的正则执行，日志 `/tmp/wiring-ctest/gate{1,2,3,5}.log`。

| 门禁 | 命令 | 结果 |
| --- | --- | --- |
| 1 (A) | `ctest -R 'test_cli_outputs_crypto_dispatch\|cli_outputs_crypto'` | **100% tests passed out of 4**，exit 0 |
| 2 (B) | `ctest -R 'test_cli_history_dispatch\|cli_history_export'` | **100% tests passed out of 5**，exit 0（含 `cli_history_export_fixture_setup`） |
| 3 (C) | `ctest -R 'test_mcp_http_entry'` | **100% tests passed out of 2**，exit 0 |
| 5 (既有路径) | `ctest -R 'test_output_crypto\|test_export_archive\|test_mcp_http_bridge\|test_run_record_export\|test_cli_outputs'` | **100% tests passed out of 45**，exit 0 |

新测试二进制直跑（同一批二进制）：`test_cli_outputs_crypto_dispatch` 3 cases / 90 assertions；`test_cli_history_dispatch` 3 / 170；`test_mcp_http_entry` 2 / 43（WARN 行记录冷启动到端口公告 **803–804 ms**，预算 ≤ 10 s）。

**Phase 6 修复后复跑**（重建 `/tmp/wiring_build_r10.log` → `BUILD_EXIT=0`；日志 `/tmp/wiring-ctest/gate{1,2,3,5}-r2.log`）：

| 门禁 | 结果 |
| --- | --- |
| 1 (A) | **100% tests passed out of 4**，`GATE1_EXIT=0` |
| 2 (B) | **100% tests passed out of 5**，`GATE2_EXIT=0` |
| 3 (C) | **100% tests passed out of 2**，`GATE3_EXIT=0` |
| 5 (既有路径) | **100% tests passed out of 45**，`GATE5_EXIT=0` |

`test_mcp_http_entry` 直跑：2 cases / **72 assertions**（原 43；新增 8 个被拒端口记号的表驱动断言与"SIGTERM 单独足够"断言），冷启动到端口公告 **703 ms**（子进程已跑在隔离 `HOME`/`XDG_*` 下）。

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

## Phase 6 交叉复核与修复

三只只读子代理各担一项职责，全部返回、无一为空（未动用"主代理内联完成"的兜底）。逐条发现与处置见 `REVIEW_LOG.md`（台账 24 条：P0/P1 = 0，P2 5 条全修，P3 19 条里 11 修 / 8 条写明不改的理由），决策依据见 `DECISIONS.md` D-16 – D-18。其中 SLF-1 是复验阶段主代理自查发现（见 REVIEW_LOG 末节）。

审查后的代码改动（全部在本 track 的 Write scope 内，`src/cli/CMakeLists.txt` 与 `CHANGELOG.md` 两处受裁文件除外）：

| 文件 | 改动 | 对应 |
| --- | --- | --- |
| `src/app/main.cpp` | `--mcp-http` 的端口记号只接受纯十进制字面量 | ADV-6 |
| `pi/mcp_bridge.ts` | `httpSelected` 单一传输谓词（六处统一）；`httpFetchInit` + `httpJsonHeaders`（`redirect: "error"` 进入类型，全类唯一 fetch 选项出口） | STD-3、STD-4 |
| `tests/test_mcp_http_entry.cpp` | `ScratchDir`（pid 唯一）/ `ChildGuard`（RAII 收子进程）/ `isolateHome` / 全部等待有界 / 端口记号表 | ADV-1、ADV-2、ADV-3、ADV-6 |
| `tests/test_cli_history_dispatch.cpp` | 目录名带 pid；`seedExit` 由用例体断言 | ADV-3 |
| `tests/test_cli_outputs_crypto_dispatch.cpp` | 目录名带 pid；诊断只记录不含 env 前缀的 invocation | ADV-3、ADV-5 |
| `pi/test/r45_c_http_transport.test.mjs` | 真实入口子进程隔离 `HOME`/`XDG_*`；SIGTERM 10 s 未退出升 SIGKILL | ADV-2、ADV-4 |
| `pi/test/r45_c_http_transport.test.mjs`（二） | 桌面二进制只按构建路径定位，不再把 `EXP_RS_MCP_BIN` 当首选候选 | SLF-1 |
| `pi/README.md`、`docs/headless/README.md` | `localhost` 经 OS 解析器的说明；端口形态与 `--mcp` / `--mcp-http` 优先级 | ADV-7、ADV-6 |
| `docs/adr/0213-run-history-record.md` | 删除落位段落末尾的出处句，与原文逐字一致 | AUD-4 |
| `CHANGELOG.md` | 顶部新增本 track 一节（受裁文件二） | AUD-1、D-16 |

**真实 HOME 零写入核对**：`touch` 时间标记 → 运行 `test_mcp_http_entry` → `find ~/.config ~/.local/share ~/.local/state ~/.cache -newer <标记> | grep -iE 'qgis|sicnu|exp-rs|Qt|\.pi/'` → **空**；`pgrep -af -- '--mcp-http'` → 空；`ls -d /tmp/mcp-http-entry*` → 空。

**Qt 端口记号探针**（对抗审查自述未能在 Qt 上钉死 `toULong` 对带符号 / 带空格记号的行为；主代理以独立小程序对本机 Qt 6.12.1 实测，`/tmp/wiring-qt-probe/probe.cpp`，`g++ -std=c++20 -I/usr/include/qt6 … -lQt6Core`）：

```
toULong("+80"     ) -> value=80                   ok=1
toULong(" 80"     ) -> value=80                   ok=1
toULong("-1"      ) -> value=0                    ok=0
toULong("0x50"    ) -> value=0                    ok=0
toULong("80abc"   ) -> value=0                    ok=0
toULong("65536"   ) -> value=65536                ok=1
toULong("0000080" ) -> value=80                   ok=1
toULong(""        ) -> value=0                    ok=0
```

即：收紧前的入口（`toULong(&ok)` + `> 65535` 判定）会接受 `+80` 与 `" 80"` 并绑到 80 端口（仍是回环；非提权端口，实际影响为零，但与"十进制端口字面量"的参数形态不符）；`-1`、`0x50`、`80abc`、空串本就被拒。收紧后的表驱动用例对 8 种记号逐一断言 `EXIT_FAILURE`（ctest 门禁 3）。

## local-gate（GOAL Tests 行 / 完成门禁 5 的第二子句）

命令：`bash scripts/local-gate.sh --fast`（脚本约定：退出码 0 全过 / 1 有失败 / 2 用法错误）。**按原文的"退出码 0"未达成**，如实记录如下。

| 轮次 | 代码态 | 命令 | 退出码 | 失败步 |
| --- | --- | --- | --- | --- |
| Phase 5 终态 | `24dddc94fa` | `--fast` | **1** | `node`、`translations` |
| Phase 5 终态 | `24dddc94fa` | `--fast --skip node,translations` | **0** | — |
| Phase 6 修复后终态 | `83ef4a2041`（日志 `/tmp/wiring-gate-final-full.log`） | `--fast` | **1** | `node`、`translations` |
| Phase 6 修复后终态 | `83ef4a2041`（日志 `/tmp/wiring-gate-final-skip.log`） | `--fast --skip node,translations` | **0** | — |

终态全量运行（`83ef4a2041`）逐步：`configure` PASS / `build` PASS（-j2）/ `ctest` PASS（定向 56 个测试）/ `node` **FAIL**（主套件 `151 tests / 142 pass / 0 fail / 9 skipped` = PASS；随后 `model-runtime-lifecycle: FAIL`）/ `translations` **FAIL**（17 problem(s)）/ `words` PASS / `github` PASS → `failed steps: node translations`，`exit=1`。终态 `--skip node,translations` → `exit=0`。这两轮运行期间主代理没有任何前台命令在跑（见下文"一次未复现的异常"）。

其余各步在每一轮都是 PASS：`configure`、`build`（-j2）、`ctest`（定向 56 个测试）、`words`、`github`。

**`node` 步为什么失败**（`/tmp/wiring-gate-full.log`、`/tmp/wiring-lifecycle-final.log`）：主套件 `node --test --test-concurrency=1 pi/test/*.test.mjs` 是 PASS（151 / 142 pass / 0 fail / 9 skipped）。失败的是门禁脚本随后**无条件**追加的 `node --test pi/product-runtime/test/model-runtime-lifecycle.test.mjs`（`scripts/local-gate.sh:231-237`：文件在树即跑，既不供给也不探测它的前置）：

```
AssertionError [ERR_ASSERTIONS]: Set SICNU_TEST_PI_NODE_MODULES to the locked node_modules root
```

该测试要求 `SICNU_TEST_PI_NODE_MODULES` 指向 vendored Pi SDK 的 node_modules 根；本机 `vendor/pi/node_modules` 不存在（`ls -d vendor/pi/node_modules` → No such file or directory），门禁脚本也不设置该变量。结果是：在一台没有安装 vendored node_modules、也没有导出该变量的宿主上，`local-gate --fast` 不论被测改动是什么都退不出 0。本 PR 对 `pi/product-runtime/**` 与 `vendor/pi/**` 的 diff 为空（两者都在本 track 的 Read-only 清单）。

**`translations` 步为什么失败**（`/tmp/wiring-translations-final.log`）：`python scripts/check_translation_freshness.py --repo-root .` → 退出码 1，`FRESHNESS GATE: FAIL (17 problem(s))`，按 context 计：`QObject` ×7、`sicnu::app::session::RecoveryDialog` ×4、`sicnu::agent::runtime::NativeConversationRuntime` ×2、`RsObiaMainWindow` ×2、`SpectralProfileWidget` ×1、`RunHistoryDialog` ×1、`DataDoctorDialog` ×1。

**两个失败步与本 PR 无关——可复现的命令证据**：

```
git diff --name-only origin/master -- src pi scripts | sort        # 本 PR 在 src/pi/scripts 下的 7 个文件
rg -l -e 'class NativeConversationRuntime' … -e 'class RecoveryDialog' … src | sort   # 失败 context 的源文件
comm -12 <(前者) <(后者)                                              # → 空
git diff origin/master -- src | grep -cE '^\+.*(tr|translate)\s*\('   # → 0
git diff --name-only origin/master -- pi/product-runtime vendor/pi     # → 空
```

失败的 context（`QObject` ×7 除外）定义在 `src/app/dialogs/data_doctor_dialog.h`、`src/app/dialogs/run_history_dialog.h`、`src/app/main_window.h`、`src/app/obia/rs_obia_main_window.h`、`src/app/session/recovery_dialog.h`、`src/app/widgets/spectral_profile_widget.h` 与 `src/agent/runtime/native_conversation_runtime.cpp`（:295 的那条 `tr()`）——与上面 7 个 PR 文件的交集为空。本 PR 在 `src/` 下新增的 `tr()` / `translate()` 调用为 0、删除的也为 0，所以 `QObject` context 的 7 条同样不可能来自本 PR。Phase 6 之前另在 `git archive origin/master` 导出的干净主干内容上复现过这两个失败（同一断言、同样的 17 条）。

**处置**：两处都是 Write scope 之外的既有缺陷（`scripts/local-gate.sh` 不在 Write scope；`pi/product-runtime/**`、`vendor/pi/**` 是 Read-only；`.ts` 翻译文件不在 scope）→ 不修，记入下方 `OUT_OF_SCOPE`，并在 PR_BODY 的"未达成 / 待裁"表声明门禁 5 的 local-gate 子句按原文未达成。`--skip node,translations` 下退出码 0。

### 一次未复现的异常（如实入档，根因 UNDETERMINED）

在终态之前的中间一轮全量门禁（树与 `83ef4a2041` 逐字节相同，当时的提交号是 `dae5148520`；日志 `/tmp/local-gate-146019-node.log`），node 主套件报 **`138 tests / 128 pass / 1 fail`**，而不是惯常的 `151 / 142 / 0`：`pi/test/mcp_bridge.test.mjs` 是**文件级失败**（`test at pi/test/mcp_bridge.test.mjs:1:1 ✖ … 'test failed'`，1826 ms）——该文件跑完前 8 个用例后，进程在第 9 个用例（"a desynced (unterminated >32MiB) stream is killed, not left as a zombie"，即 >32 MiB 溢出恢复用例）开始约 1.4 s 后整体终止，其余 13 个用例没有运行（151 − 138 = 13）。日志里没有任何断言错误；内核日志 11:05–11:16 无 OOM / 段错误记录；`mcp_bridge.ts` 与 `exp-rs-spatial.ts` 里没有任何让自身进程退出的路径（`process.exit` / `process.kill` 零命中）。那一轮运行期间，主代理正在前台手动重建并运行 `test_mcp_http_entry`（与 node 套件无共享资源：端口随机、目录独立）。

**复跑**（之后，**没有任何前台并发**）：

| 运行 | 结果 |
| --- | --- |
| node 全量套件探针 #1（`/tmp/wiring-node-probe-1.log`） | 151 / 142 pass / **0 fail** / 9 skipped，exit 0 |
| node 全量套件探针 #2（`/tmp/wiring-node-probe-2.log`） | 151 / 142 / **0** / 9，exit 0 |
| 终态全量门禁内的 node 主套件（`83ef4a2041`） | 151 / 142 / **0** / 9，PASS |

在此之前的默认环境全量运行（`24dddc94fa` 门禁、Phase 6 修复后一次、TAP 一次）也都是 151 / 142 / 0。即 7 次默认环境运行里出现 1 次，复跑 3 次 + 终态门禁 1 次均未复现。**结论**：一次性事件，根因未定（共享宿主上的外部干扰是候选解释之一，但本 track 无法证明）；`mcp_bridge.test.mjs` 不在本 PR 的改动内，它导入的 `mcp_bridge.ts` 在 stdio 路径上逐字未变（env 未设置时六个传输开关全部为假）。门禁 5 的判定以上表的终态两轮为准，这一轮不作为通过或失败的依据。

## 全量套件 skip 清单

`node --test --test-reporter=tap --test-concurrency=1 pi/test/*.test.mjs`（`/tmp/wiring-node-suite-tap.log`）→ 151 tests / 142 pass / 0 fail / 9 skipped，`NODE_TAP_EXIT=0`。9 个 skip 全部在**本 PR 未改动的测试文件**里（r45 单跑 0 skipped）：

| # | 用例 | skip 原因（测试自报） |
| --- | --- | --- |
| 1 | `r25_c_e2e_real_host`：real-binary E2E | `EXP_RS_MCP_BIN not set/missing` |
| 2 | `r40_c_e2e_pi_1_7`：1.7.0 CLI e2e | 该套件只在 `build-dev/`、`build/` 下找 `surface_mcp_host`（不看 `.build/linux-dev`），本机两个目录都不存在 |
| 3 | `r42_c_e2e_pi_1_10`：1.10.0 CLI e2e（resolve） | 1.10.0 CLI devDependency 缺失（当前 1.11.0） |
| 4 | `r42_c_e2e_pi_1_10`：1.10.0 CLI e2e（reject） | 同上 |
| 5–6 | `r42_c_e2e_pi_1_10`：loader 两条 | 同上（frozen 1.10.0 记录） |
| 7 | `r42_c_e2e_pi_1_10`：naming contract | 同上 |
| 8 | `r41_c_session_dir`：1.8.0 CLI e2e | 1.8.0 CLI 缺失 |
| 9 | `r41_c_session_dir`：1.8.0 session-dir | 同上 |

其中 #3–#9 是版本钉子（旧版 Pi CLI 的冻结记录，PR #2872 已登记的既有诚实 skip）。#1、#2 是**环境定位**问题而不是版本问题：`surface_mcp_host` 已编出（`.build/linux-dev/tests/surface_mcp_host`），只是这两条用例默认不去那里找。设置 `EXP_RS_MCP_BIN` 指向它后复跑，把这两条真实宿主 e2e 也跑到：

`EXP_RS_MCP_BIN=$PWD/.build/linux-dev/tests/surface_mcp_host QT_QPA_PLATFORM=offscreen node --test --test-reporter=tap --test-concurrency=1 pi/test/*.test.mjs`（`/tmp/wiring-node-suite-host2.log`）→ **151 tests：144 pass / 0 fail / 7 skipped，`NODE_HOST2_EXIT=0`**。多出来的 2 个通过项就是上表 #1（`r25_c_e2e_real_host`：real-binary E2E）与 #2（`r40_c_e2e_pi_1_7`：Pi CLI + 真实 `surface_mcp_host` 的 stdio 端到端）——它们跑的正是本 PR 改动过的 `mcp_bridge.ts` / `exp-rs-spatial.ts` 的 stdio 路径；剩余 7 个 skip 全是 #3–#9 的版本钉子。

同一条命令在 r45 定位修复（`c928727e36`）之前的第一次运行是 151 / 143 pass / **1 fail** / 7 skipped——失败的是 r45 的真实入口用例（SLF-1，见 REVIEW_LOG「复验阶段的自验发现」）。修复后 r45 单跑：变量未设 → 9/9（`/tmp/wiring-node-r45-c.log`）；变量指向替身宿主 → 9/9（`/tmp/wiring-node-r45-d.log`）。

`r44_c_e2e_pi_1_11`（Pi 1.11.0 CLI + 真实 `surface_mcp_host`，stdio）在默认路径下就会找到宿主并实跑——它覆盖的正是本 PR 改动过的 `exp-rs-spatial.ts` 与 `mcp_bridge.ts` 的 stdio 路径。

## OUT_OF_SCOPE（本 track 发现，不修）

- `outputs_crypto_commands.{h,cpp}` 顶部注释（"Dispatch wiring lands in cli_commands.cpp AFTER open PR #2863 merges …"）与 `tests/CMakeLists.txt:2249-2254` 的 shim 注释（"…the follow-up wiring swaps the shim for the real CLI…"）接线后已过时。前者所在文件 GOAL 限定"仅签名对齐；命令体不改"，后者限定"只追加注册行"，且注释更新非达成门禁所必需 → 不改。纯注释，无 P0/P1。
- `sicnu_geo_rs --help`（GUI 二进制）没有任何 help 处理，会直接启动 GUI；`--mcp` 同样不可经 `--help` 发现。既有现状，非本 track 引入；门禁 C 不含 help 要求。**探测此行为的代价**：一次 offscreen GUI 启动（被 `timeout 20` 终止）；已核对 `~/.config`、`~/.local/share`、`~/.cache` 零文件变更。
- `<cmd> --help` 对全部 CLI 3.0 命令都由全局 Unified Help 投影应答、到不了命令族（D-13 的 (a) 项）——待裁决策，非缺陷。
- `outputs_commands.cpp` 的族 usage 串与 `kKnownSubs` 不含 pack/unpack，故 `outputs frobnicate` 的 E-6 `expected` 里看不到这两个动词（`history` 族无此问题：`kHistoryUsage` 含 export/prune）。改它需动 `outputs_commands.cpp`（不在 Write scope）。P3。
- **`scripts/local-gate.sh` 的 node 步在一台没有 vendored node_modules 的宿主上必然失败**：脚本无条件运行 `model-runtime-lifecycle.test.mjs`（:231-237），该测试断言 `SICNU_TEST_PI_NODE_MODULES` 已设置（不设即 fail，不 skip），而脚本既不供给也不探测这个前置。详见上方「local-gate」。`scripts/local-gate.sh` 不在 Write scope，`pi/product-runtime/**` 与 `vendor/pi/**` 是 Read-only → 不修。对本仓库的含义：门禁 5 原文的"`local-gate.sh --fast` → 退出码 0"在本机对任何改动都不成立。
- **17 条未翻译字符串**（7 个 context，来自 autosave/crash-recovery、native conversation runtime、OBIA、光谱剖面、Data Doctor、运行历史等别的功能）。`.ts` 文件不在 Write scope，本 PR 在 `src/` 下 `tr()` 增删均为 0 → 不修。
- **`pathReduced` 标志未被 store 持久化写出**（#2872 PR_BODY 的 P2 master 观察："归属 #2863 之后的 track"）。`run_record_store.cpp` 的 `paramSummaryToJson` 不写这个 additive 标志，重启后的记录经 `rerunDrifts` 无法把 basename 值标注为"路径缩减"；值本身已缩减，导出脱敏不受影响。基线审计指出它既未被本 GOAL 覆盖也未被显式排除（D-18）：这是数据模型缺陷，不是入口接线欠账 → 不做，在此登记以免再次静默丢失。
- **进程内审计密码库引入**（#2873 DECISIONS D-1 的人工决策项）。基线审计同样指出未被覆盖/排除（D-18）：Autonomy default 7 不新增第三方依赖，且该项本就是人工决策 → 不做。现状：默认后端 = 系统 `openssl` 工具，不可用时类型化拒绝（E-5）。
- **`localhost` 形态的回环校验是对 URL 文本的校验**：名称由操作系统解析器解析，一台把 `localhost` 映射到非回环地址的主机不在桥接控制范围内（利用它需要对本机解析配置的写权限，而回环服务端本身就是按"接受本机回环连接"设计的）。对抗审查的"疑似"项 → 已在 `pi/README.md` 写明，在意时用 `127.0.0.1` 形态。

## 静态门禁断言（无需二进制，先行执行）

- 存在性断言两条（goal-template 原文命令）→ **输出均为空，exit 0**（无 MISSING）✓
- `grep -c '跨项目视图' docs/adr/0213-run-history-record.md` → **1**（≥1 ✓）
- `grep -c 'Pending ADR amendment' docs/adr/README.md` → **0**（exit 1 = 无命中 ✓）
- `grep -cE '\-\-password|\-\-passphrase' src/cli/cli_commands.cpp src/cli/outputs_crypto_commands.cpp` → **0 / 0**（✓）
- `grep -ciE 'QHostAddress::Any|0\.0\.0\.0' src/app/main.cpp src/agent/mcp_http_bridge.cpp` → **0 / 0**（✓）
- `git diff --name-only origin/master -- .github` → **空**（✓）
- Phase 6 修复后（`22da7c2c53`）全部复跑，结果相同：不可判定词 7 个 planning 文件各 0；`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → **0**；存在性断言两条 → **输出均为空**；`git status --short -- .github` → 空。

## `git status --porcelain`（runbook 第 3 步，补录）

runbook 要求每个工作包 commit 后把 `git status --porcelain` 的完整输出粘进本文件。**如实说明：WP A–D 提交当时没有执行这一步的粘贴**（遗漏）。等价信息——每个 commit 实际收入的文件清单（`git show --stat --format= <sha>`）——补录如下；每次 commit 之后工作树都是干净的（下一次改动开始前 `git status --porcelain` 为空）。

| commit | 收入的文件 |
| --- | --- |
| `0e5b530ddb` planning 骨架 | `.gitignore`；`.planning/wiring-debts-202612/{BASELINE,DECISIONS,EVIDENCE,GOAL,PLAN,PR_BODY,REVIEW_LOG}.md` |
| `6d4eb03c56` WP A | `src/cli/cli_commands.cpp`；`src/cli/CMakeLists.txt`（受裁，D-12）；`tests/CMakeLists.txt`；`tests/cli_outputs_crypto.py`；`tests/test_cli_outputs_crypto_dispatch.cpp`；`docs/cli/outputs.md`；planning ×5 |
| `db4542580e` WP B | `src/cli/cli_commands.cpp`；`tests/CMakeLists.txt`；`tests/cli_history_export.py`；`tests/test_cli_history_dispatch.cpp`；`docs/cli/history.md` |
| `85551b1d48` WP C | `src/app/main.cpp`；`tests/CMakeLists.txt`；`tests/test_mcp_http_entry.cpp`；`docs/headless/README.md`；`docs/agent/mcp-resources.md` |
| `3072bf895a` WP D | `docs/adr/0213-run-history-record.md`；`docs/adr/README.md`；`pi/README.md`；`pi/exp-rs-spatial.ts`；`pi/mcp_bridge.ts`；`pi/test/r45_c_http_transport.test.mjs` |
| `24dddc94fa` D-14/D-15 加固 | `pi/mcp_bridge.ts`；`pi/test/r45_c_http_transport.test.mjs`；`pi/README.md`；planning ×2 |
| `22da7c2c53` Phase 6 修复 | `src/app/main.cpp`；`pi/mcp_bridge.ts`；`pi/test/r45_c_http_transport.test.mjs`；`tests/test_mcp_http_entry.cpp`；`tests/test_cli_history_dispatch.cpp`；`tests/test_cli_outputs_crypto_dispatch.cpp`；`docs/adr/0213-run-history-record.md`；`docs/headless/README.md`；`pi/README.md`；`CHANGELOG.md`（受裁，D-16） |
| `c928727e36` r45 定位修复 | `pi/test/r45_c_http_transport.test.mjs` |
| `83ef4a2041` 端口记号表的等待上界 | `tests/test_mcp_http_entry.cpp` |

（`c928727e36` 与 `83ef4a2041` 在推送之前重写过一次提交说明——`c928727e36` 的初版说明里写了修复前的失败数字，措辞不准。做法是 `git reset --soft` 回 `22da7c2c53` 后按同样的两个文件重新提交；`git diff --stat <重写前的 HEAD> HEAD` 为空，树逐字节相同。此时分支尚未推送，不涉及 force push。）

`22da7c2c53` 提交前一刻的 `git status --porcelain`（即该 commit 暂存的 10 个文件 + 当时未暂存的 5 个 planning 文件）：

```
 M .planning/wiring-debts-202612/BASELINE.md
 M .planning/wiring-debts-202612/DECISIONS.md
 M .planning/wiring-debts-202612/EVIDENCE.md
 M .planning/wiring-debts-202612/PR_BODY.md
 M .planning/wiring-debts-202612/REVIEW_LOG.md
 M CHANGELOG.md
 M docs/adr/0213-run-history-record.md
 M docs/headless/README.md
 M pi/README.md
 M pi/mcp_bridge.ts
 M pi/test/r45_c_http_transport.test.mjs
 M src/app/main.cpp
 M tests/test_cli_history_dispatch.cpp
 M tests/test_cli_outputs_crypto_dispatch.cpp
 M tests/test_mcp_http_entry.cpp
```

此后只剩 planning 文件的提交；最终一次 `git status --porcelain` 在 push 之前记录于「收尾」。

## 收尾（push 之前的状态）

push 与建 PR 的执行结果（stderr 原文、退出码、PR URL）发生在最后一次提交之后，无法写进本文件；按 runbook 第 7 步在向用户的报告里给出。本节记录 push 之前可核对的事实。

- 分支 `zcode/wiring-debts-202612`，基线 `origin/master = 33dbcba457`；产品代码的最终提交是 `83ef4a2041`，终态门禁两轮即在该提交上运行（见「local-gate」）。其后只有 planning 文件的提交。
- 提交序列（`git log --oneline origin/master..HEAD`）：

```
83ef4a2041 test(mcp): keep the port-token table under the default ctest timeout
c928727e36 fix(pi): r45 finds the desktop binary by build path, not EXP_RS_MCP_BIN
22da7c2c53 fix(review): close the Phase 6 review findings — port token, test child ownership, HOME isolation, bridge fetch single source
24dddc94fa fix(pi): harden the bridge HTTP transport — refuse redirects, typed transport failures
3072bf895a feat(pi): bridge-side MCP HTTP transport + place ADR 0213 cross-project section (GOAL 01 WP D)
85551b1d48 feat(mcp): add the --mcp-http <port> program entry (GOAL 01 WP C)
db4542580e feat(cli): wire history export/prune into the real CLI dispatch (GOAL 01 WP B)
6d4eb03c56 feat(cli): wire outputs pack/unpack into the real CLI dispatch (GOAL 01 WP A)
0e5b530ddb chore(planning): wiring-debts-202612 — GOAL/BASELINE/PLAN/DECISIONS/EVIDENCE skeleton + gitignore whitelist
```

（其后一个提交是 planning 终稿——本文件所在的提交，哈希见 `git log`。）

- push 之前的 `git status --porcelain`（即最后一个 planning 提交收入之前）：

```
 M .planning/wiring-debts-202612/BASELINE.md
 M .planning/wiring-debts-202612/DECISIONS.md
 M .planning/wiring-debts-202612/EVIDENCE.md
 M .planning/wiring-debts-202612/PR_BODY.md
 M .planning/wiring-debts-202612/REVIEW_LOG.md
```

- `git fetch origin --prune`（push 之前）→ exit 0；`git log --oneline 33dbcba457..origin/master` → **空**（`origin/master` 仍为 `33dbcba457`，无需 rebase）。

- push 之前的静态断言：不可判定词 7 个 planning 文件各 0；`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → 0；`git diff --name-only origin/master -- .github` → 空。
- 受裁文件（Write scope 之外，均已声明）：`src/cli/CMakeLists.txt`（+2 / −0，D-12）、`CHANGELOG.md`（+27 / −0，D-16）。runbook 第 2 步要求的 `.gitignore` 白名单 +5。
- 按原文未达成的门禁子句（均已声明）：门禁 1 / 2 的 `--help` 子句（D-13）；门禁 5 的 `local-gate.sh --fast` 退出码 0（两个 Write scope 之外的既有缺陷，见「local-gate」）。
- `not-executed`：经 Pi 1.11.0 CLI 宿主走 HTTP 的 e2e（r45 覆盖的是桥接对真实服务端；Pi 宿主侧只有 stdio 的 e2e）。
