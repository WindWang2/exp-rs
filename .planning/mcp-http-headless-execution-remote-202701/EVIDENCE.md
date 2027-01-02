# EVIDENCE — mcp-http-headless-execution-remote-202701

规则：每条能力声明 = 本地命令 + 退出码（不读取任何 CI 运行结果或 PR 检查状态）。`not-executed` 项如实标注、不计为通过。

## Phase 0 — 基线审计

| 命令 | 退出码 | 结果 |
| --- | --- | --- |
| `git fetch origin --prune` | 0 | `origin/master` = `5dcd616996c4d7d0c1650299bb3af3906618c515` |
| `git log --oneline 6d6d8ddb9..origin/master` | 0 | 4 commits：`5dcd616996`（PR #3053 merge）、`ad507c5c9b`、`0906310c7e`（PR #3052 merge）、`32ed557030` |
| `gh auth status` | 0 | Logged in to github.com account WindWang2（keyring） |
| `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files` | 0 | `[]` — 开放 PR 为 0 |
| `git diff --name-only 6d6d8ddb9..origin/master | grep -E '<本 track write scope>'` | 0 | 交集：`src/agent/mcp_server.cpp`、`src/processing/framework/task_center.cpp`（均已合并，无阻塞；改动为路径净化与 fused-chain 成员完成语义，见 BASELINE.md） |
| `ls docs/adr/0226* docs/adr/0227*` | 2（no match） | 0226/0227 均未被占用；本 track 用 0227，0226 留给同批 03 |
| `git worktree add ../exp-rs-mcp-http-headless-execution-remote-202701 -b zcode/mcp-http-headless-execution-remote-202701 origin/master` | 0 | HEAD = `5dcd616996` |
| `git check-ignore .planning/mcp-http-headless-execution-remote-202701/GOAL.md` | 1（exit 1 = 未被忽略） | 白名单生效（`-v` 形式显示命中否定模式 `!.planning/mcp-http-headless-execution-remote-202701/*.md`，为 git check-ignore -v 的正常输出） |

### 构建资源日志（每 60 s）

- 宿主：16 核 / 62 GB；本 worktree 构建为 `-j2`（preset 钉死）。宿主同时有其它并行 worktree 的构建在跑（`exp-rs-autosave-background-write-202701` 等），负载 `uptime` 采样随构建段落记录如下。
- （构建段落采样在 Phase 1 各构建条目下追加）

### P0 (out of scope) — master `5dcd616996` 构建断裂与本 track 的最小修复

- **发现**：本 track 首次配置构建（linux-dev preset，基线 `5dcd616996`）推进中，另据 `exp-rs-master-full-suite-certification-202701` worktree 的收尾报告（其 HEAD 提交正文："master 5dcd616996 空树构建 exit 1（raster_calculator.cpp slots 宏，#3050/90181ed25c 引入，归同批 01）"）交叉指认。
- **独立复现（本 track 自证，非转述）**：用 build.ninja 中该 TU 的逐字节编译参数做 `-fsyntax-only` 检查：
  ```
  raster_calculator.cpp:162:10: error: 没有声明任何东西 [-fpermissive]   # std::vector<BandSlot> slots;
  raster_calculator.cpp:172:18: error: expected primary-expression before '.' token
  raster_calculator.cpp:190:44: error: expected primary-expression before ')' token
  band_math_algorithm.cpp:148:10 / :163:18 / :189:44: 同型错误
  ```
  根因：`slots` 在未定义 `QT_NO_KEYWORDS` 的 TU 里是 Qt 的空宏（`qgsconfig.h` 0 处、顶层 `CMakeLists.txt` 0 处定义），声明坍缩为 `std::vector<BandSlot>;`。引入者：`90181ed25c`（"Land the 2027-01-01 performance, lab, and satellite-format work"，#3050 载荷）。
- **处置（DECISIONS D-9）**：最小修复——两个文件内的局部变量 `slots` 改名 `bandSlots`（各 3 处），语义零变化；修复后同一语法检查 `exit=0`（raster_calc exit=0，band_math exit=0）。两文件均在本 track Write scope 之外（`src/processing/providers/qgis_algorithms/**`），作为「不修则全 track 无法产出 `sicnu_geo_rs`」的构建修复入轨，PR_BODY 顶部以 `P0 (out of scope)` 申报。
- 该修复随首次 commit 落盘（先于其它工作包，构建是所有工作包的前置）。Commits：`250899e585`（.gitignore 白名单 + GOAL.md）→ `e6493cc95b`（slots 构建修复）。
- **结果（首次 rebase，origin/master → `579f062b28`）**：#3054 的 `b8eb966d54` 已以完全相同的改名修复主干；本 track 的 `e6493cc95b` 在 rebase 中按 master 版本解决并作为空提交跳过（`git checkout --ours` → `git rebase --skip`）。PR diff 不含 Write scope 外的源码改动。rebase 后的提交：`bb0cb287b1`（白名单 + GOAL）、`6bec6ec17d`（WP B）、`b1f754e424`（WP C）、`3c64843933`（WP D）、`3fe5379116`（WP E）。

## Phase 1 — WP A（E1）

| 命令 | 退出码 | 结果 |
| --- | --- | --- |
| `cmake --build --preset linux-dev --target sicnu_geo_rs`（基线 + slots 修复后） | 0 | `[3967/3967] Linking CXX executable sicnu_geo_rs`（119,604,696 字节，2027-01-02 01:50）——P0 修复经全量目标构建验证 |
| `node /tmp/r50-repro/repro_http.mjs <bin> 75`（#3037 方法复现） | 0 | `tools/call` 4 ms → `{execution_id: task-1, status: running}`；`[2s] completed`，progress 1，asset_id 已提交，`calibrated_committed.tif` 落盘；第二遍复跑同样 completed（确定性确认） |
| `node /tmp/r50-repro/repro_stdio.mjs <bin> 75`（stdio 对照） | 0 | 同一请求 2 s completed，载荷与 HTTP 形态逐字段一致（§BASELINE 4.1 表） |
| 类型化失败路径（无 MTL 输入） | 0 | 2 s 内 `failed` + errorMessage="Failed to load calibration metadata: No scale/offset metadata found in raster bands"——typed 失败而非挂死 |
| E1 判定 | — | **不复现**（BASELINE §4.1 根因记录）；执行面以 `test_mcp_http_headless_execution` 5 用例 + r50 钉住 |

### 构建资源日志（Phase 1 重建段采样，60 s 步进）

```
00:45:10 load=1741% rss=4801MiB   # 全量目标构建期间（qgis_core→链接，宿主 16 核）
00:46:10 load=1468% rss=4979MiB
00:59:11 load=1422% rss=5473MiB
01:00:11 load=1388% rss=3578MiB
```
负载始终 < 1.5× cores（24），按硬约束维持 `-j2`。

### WP A C++ 测试 `test_mcp_http_headless_execution` 实测（构建 3 后同一二进制；SP-2 回填）

工作包源码与测试最后定稿后的构建（`final_build3.log`，44 目标单次 `cmake --build --preset linux-dev --target …` 合并调用）`NINJA-EXIT=0`、`grep -c "error:"` 计数 0；构建 3 完成之后到最终测试结束之间没有任何 `.cpp` / `.h` / `CMakeLists.txt` / `src/` 改动（仅改 Node 测试 r50 与 planning 文档），故该构建产物即最终源码的二进制。

| 命令（工作目录为 worktree 根，`QT_QPA_PLATFORM=offscreen`） | 退出码 | 实测输出/计数 |
| --- | --- | --- |
| `ctest --preset linux-dev -N -R 'test_mcp_http_headless_execution::'` | 0 | `Total Tests: 5`（≥ 1） |
| `ctest --preset linux-dev -N -R 'headless_execution'` | 0 | `Total Tests: 5`（gate 2 ≥ 4 达成） |
| `ctest --preset linux-dev -R 'headless_execution' -j1 --output-on-failure` | 0 | **`100% tests passed out of 5`**，`Total Test time (real) = 3.17 sec`；5 个用例逐条 Passed（0.22–1.x s/条）：① `rs:radiometric_calibration` ≤60 s completed + 产物落 workspace；② 双并发会话各自 SSE 只含自己 `progressToken` 的 `notifications/progress`、结果各自对应；③ 只读令牌 `-32003` + `read-only` 且任务数不变；④ 1.5 s 安全点延迟算子排空 `1400 ≤ shutdownMs ≤ 5000` 且 Canceled；⑤ 真实 commit 后 SSE JSON-RPC `notifications/resources/updated` 精确 uri + `kind:"created"` + `assetId` |
| `.build/linux-dev/tests/test_mcp_server`（既有目标，加跑回应共享 handler 对 stdio 通知的增量效应） | 0 | `All tests passed (10391 assertions in 34 test cases)` |
| `ctest --preset linux-dev -N -R '^test_mcp_resources_subscribe::'` + `ctest --preset linux-dev -R '^test_mcp_resources_subscribe::' -j1 --output-on-failure` | 0 / 0 | `Total Tests: 6`；`100% tests passed out of 6`（2.73 s） |

中间轮记录（同一源码、恢复 `overflowProbe` 之前的 build2 二进制上）：`ctest -N -R headless_execution` = 5，`ctest -R headless_execution` 亦 5/5 通过；上述终态行取自 build3 后的复跑。

## Phase 2 — WP B（E2）

| 命令 | 退出码 | 结果 |
| --- | --- | --- |
| `node /tmp/r50-repro/repro_workflow.mjs <bin>`（stdio 复现） | 0 | LEGACY（原样例：无 id + /tmp 字面交接）→ `run_workflow: Path outside SICNU_MCP_WORKSPACE: /tmp/sicnu_ndvi.tif`（校验器拒绝原文复现）；文档化样例（id + `$ndvi.output` + 相对路径）→ `[1s] ndvi:completed smooth:completed`，`ndvi.tif` + `ndvi_smooth.tif` 双产物落盘 |
| `node --test pi/test/r50_headless_execution_e2e.test.mjs`（工作流用例） | 0 | `the documented run_workflow sample (ndvi_smooth.json) converges headless within 30 s` pass（969 ms，样例零改写提交） |
| `rg -n "ndvi_smooth.json" docs/headless/README.md` | 0 | `docs/headless/README.md` "Minimal run_workflow pipeline" 节指向样例并给出提交示例（gate 3 达成） |

- 改动文件：`data/pipelines/ndvi_smooth.json`（step id + `$ndvi.output` 交接 + 相对路径）、`data/pipelines/README.md`（id 契约说明）、`docs/headless/README.md`（样例节）。

## Phase 3 — WP C（E3）

| 命令 | 退出码 | 结果 |
| --- | --- | --- |
| `node --test pi/test/r45_c_http_transport.test.mjs pi/test/r47_http_auth.test.mjs`（E3 修改后回归） | 0 | pass 13 / fail 0 / skipped 2（2 个 skipped = 真实进程用例，二进制未构建时的既有 not-executed 形态） |
| `node --test --test-name-pattern="loopback\|CA file" pi/test/r50_headless_execution_e2e.test.mjs` | 0 | `https non-loopback WITHOUT a CA file: typed refusal and ZERO requests` pass（bridgeError=HTTP_ENDPOINT_INVALID，server.requestCount=0）；`http non-loopback: typed loopback-only refusal … ZERO requests` pass；`https non-loopback with an UNPARSEABLE CA file: typed HTTP_CA_INVALID and ZERO requests` pass（bridgeError=HTTP_CA_INVALID，requestCount=0）；`https + correct CA on a NON-LOOPBACK local address: handshake and roundtrip succeed` pass（对假服务器真实握手 + ping 往返）；真实进程两用例如实 skip（二进制未就绪） |
| `grep -c "always binds\|refuses any non-loopback bind" docs/headless/README.md` | **1**（匹配数 `0`；`grep -c` 零匹配打印 `0` 并以退出码 1 返回——审查 SP-7 更正） | 两句漂移表述已删除（匹配数 0） |
| `! grep -q -E "always binds\|refuses any non-loopback bind" docs/headless/README.md`（rebase 后复核） | 0 | 退出码 0：两句漂移表述均不存在；改为按 `--mcp-http-host` 现实描述绑定姿态 |

- 改动文件：`pi/mcp_bridge.ts`（`parseHttpEndpoint` 增加 scheme 感知：`http://` 维持 loopback-only；`https://` 非回环 host 仅在 `EXP_RS_MCP_HTTP_CA_FILE` 已设置时接纳；构造器把 caFileSet 传入）、`pi/README.md`（HTTP transport 两段）、`docs/headless/README.md`（漂移段）、`docs/security/network-boundaries.md`（ADR 0227 残差段）。

## Phase 4 — WP D（E4）

| 命令 | 退出码 | 结果 |
| --- | --- | --- |
| `node /tmp/r50-repro/diag_notify.mjs`（修复前诊断） | 0 | 订阅成功、任务 completed、`resources/list` 4 s 后可见记录、`resources/read` 取回 blob——**total notifications: 0**（推送腿断点实证，根因见 BASELINE §4.3） |
| `cmake --build --preset linux-dev --target sicnu_geo_rs`（D-10 修复后重建） | 0 | `[3398/3398] Linking CXX executable sicnu_geo_rs`（2027-01-02 02:26） |
| `node /tmp/r50-repro/diag_notify.mjs`（修复后复跑） | 0 | **`NOTIFICATION: notifications/resources/updated`（uri 精确指向 `exp-rs://outputs/task-1/<assetId>`）+ `notifications/resources/list_changed`，total notifications: 2**；`read ok: true mime: image/tiff` |
| `node --test pi/test/r50_headless_execution_e2e.test.mjs`（修复后全套） | 0 | **pass 8 / fail 0 / skipped 0**，13.7 s：<br>• `https + correct CA on a NON-LOOPBACK local address: handshake and roundtrip succeed`（72 ms）<br>• `https non-loopback WITHOUT a CA file: typed refusal and ZERO requests`（61 ms）<br>• `http non-loopback: typed loopback-only refusal … ZERO requests`（1 ms）<br>• `https non-loopback with an UNPARSEABLE CA file: typed HTTP_CA_INVALID and ZERO requests`（50 ms）<br>• `REAL PROCESS loopback: dispatched algorithm completes, notifications/* arrive, resources/read returns artifact bytes`（**842 ms，未跳过**）<br>• `REAL PROCESS remote form: non-loopback https + pinned CA serves the same execution leg`（**10.8 s，未跳过**——绑 wlan0 非回环地址 192.168.31.130）<br>• `the documented run_workflow sample … converges headless within 30 s`（969 ms）<br>• `read-only token: execute_algorithm is a typed refusal and the session stays alive`（729 ms） |
| `node --test pi/test/r45_c_http_transport.test.mjs pi/test/r47_http_auth.test.mjs pi/test/r48_http_network_posture_e2e.test.mjs pi/test/r49_http_tls_push.test.mjs`（gate 1） | 0 | **pass 29 / fail 0 / skipped 0**（既有用例体零改写；真实进程用例随二进制就绪全部实跑） |
| `node --test pi/test/no_drift.test.mjs` | 0 | pass 4 / fail 0，exit 0 |

- 改动文件：`src/agent/mcp_server.cpp`（`handleOutputAssetAdded` 延后查录，DECISIONS D-10）、`scripts/pi_p4_acceptance.py`（新行 `mcp_http_headless_execution`）、`pi/test/r50_headless_execution_e2e.test.mjs`（新）。

## Phase 5 — WP E + 认证

### Gate 1 基线匹配数（主干 `5dcd616996`）

- 六族测试源在 worktree 与 `origin/master` **字节一致**（`git diff --stat origin/master -- tests/test_mcp_http_{bridge,auth,sessions,entry,network_posture,tls}.cpp` → 空输出）；本 track 未改写任何既有用例体。
- 静态 `TEST_CASE`/`SCENARIO` 计数（`git show origin/master:tests/<f>.cpp | grep -cE '^\s*(TEST_CASE|SCENARIO)\s*\('`）：bridge 18 / auth 14 / sessions 6 / entry 21 / network_posture 11 / tls 9 = **79**。（#3037 期记录为 70；#3050 载荷改动了 `test_mcp_http_network_posture.cpp`，故以当前主干静态计数为基线。）
- 运行期 `ctest -N -R '<六族>'` 的匹配数在目标构建完成后记录于此，门禁：≥ 79。

### 构建环境事实（影响证据解读，如实记录）

- 本机构建树**每次 `ninja` 调用都重新编译全部使用 PCH 的 TU**：`.ninja_log` 中同一 `.o` 多次出现（`qgsfontbutton.cpp.o` 4 次），每次约 7 s 的真实编译（不是缓存命中；`ccache --show-config` 显示 `hard_link = false`、`file_clone = false`，对象链接数 1）；各目标的 `cmake_pch.hxx.gch` 每轮都被重建（12–14 s），在"上一轮之后源码零改动"的一次调用里亦然。仅请求单个 `.o` 目标时 ninja 仍规划约 3063 条边（PCH 的 order-only 依赖把整棵树拉进来）。**判脏的上游输入未定位**（范围外，见 OUT_OF_SCOPE）；后果是每次构建调用都是全量遍历，单次约 30–40 分钟。
- 因此本 track 的每条"构建退出码"都来自单 ninja 完整跑完；需要多个目标时合并进同一次调用。
- 同一构建树上并发两个 ninja 会让其中一方以 "compilation terminated" 失败并留下不完整产物（本 track 早期两次失败的真实原因，非源码错误）；此后所有构建均单 ninja 串行。
- 另一会话（master-full-suite-certification track）同时在它自己的 worktree 上构建，与本树无关；宿主负载采样 ≤ 6.2，远低于 1.5× cores。

### Gate 1 — 默认姿态回归（六族 `ctest -N` ≥ 79、100% passed；node r45/47/48/49 失败 0；no_drift 0）

运行期 `ctest -N` 实测（最终构建后）：

| 命令 | 退出码 | 结果 |
| --- | --- | --- |
| `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -N -R 'test_mcp_http_bridge|test_mcp_http_auth|test_mcp_http_sessions|test_mcp_http_entry|test_mcp_http_network_posture|test_mcp_http_tls'` | 0 | **`Total Tests: 79`**（不少于静态基线 79） |
| `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R '<上述六族>' -j1 --output-on-failure` | 0 | **`100% tests passed out of 79`**，`Total Test time (real) = 69.13 sec`（0 failed） |
| `node --test pi/test/r45_c_http_transport.test.mjs pi/test/r47_http_auth.test.mjs pi/test/r48_http_network_posture_e2e.test.mjs pi/test/r49_http_tls_push.test.mjs` | 0 | `ℹ tests 29 / ℹ pass 29 / ℹ fail 0 / ℹ skipped 0`（墙钟 7 s，真实进程用例全实跑） |
| `node --test pi/test/no_drift.test.mjs` | 0 | `ℹ pass 4 / ℹ fail 0`（4/4），exit 0 |

既有用例体核验（命令均 exit 0）：

- `tests/test_mcp_http_bridge.cpp`、`auth`、`sessions`、`entry`、`tls` 五个文件整体与 `origin/master` **逐字节一致**（python `git show origin/master:<p>` 与磁盘字节相等断言 `True`）；`tests/test_mcp_http_network_posture.cpp` **从第一个 `TEST_CASE(` 到文件末尾与 `origin/master` 逐字节一致**（同一脚本断言 `o_tc == c_tc` → `True`），全部 `TEST_CASE` 用例体零改动。
- `tests/CMakeLists.txt` 相对 `origin/master` `git diff --numstat` → **`37	0`**（37 行纯追加、0 删除），`tests/test_mcp_http_network_posture.cpp` 唯一 hunk 位于第一个 `TEST_CASE`（:369）之前的 `overflowProbe` 辅助函数与头文件区。
- 首轮 gate 1 曾出现 78/79 的 pre-existing 上游红及处理过程（如实完整记录）：
  - 现象：build2 后首轮六族 `ctest` 退出码 **8**，`79` 中 `78 passed / 1 failed`——唯一失败 `test_mcp_http_network_posture::per-origin connection slots` 在 `tests/test_mcp_http_network_posture.cpp:728` `REQUIRE( overflowProbe( fixture.port(), 5000, ninthReply ) )` 展开为 `false`（0.51 s）；单独 `ctest -R 'per-origin connection slots'` 复跑同样失败（`1 tests failed out of 1`），非随机抖动。
  - A/B 主干对照：在 `/tmp` 下直接运行相邻纯主干 worktree 已构建二进制 `/home/kevin/projects/rs-studio/exp-rs-master-full-suite-certification-202701/.build/linux-dev/tests/test_mcp_http_network_posture "per-origin connection slots*"`（其所在 worktree HEAD `8161440462` 为纯主干提交、不含本 track 任何提交）→ 同样 `../../tests/test_mcp_http_network_posture.cpp:728: FAILED`，`assertions: 10 | 9 passed | 1 failed`。本 PR 也不改 `src/agent/mcp_http_bridge.*` 或 `mcp_http_*` 上限逻辑。
  - 上游根因：`git diff 90181ed25c~1 90181ed25c -- tests/test_mcp_http_network_posture.cpp` 证实 #3050 载荷把辅助函数 `overflowProbe` 由 POSIX `::recv` 改为 `QTcpSocket`（注释称为了 MSVC），却留下用例体内 "raw POSIX socket" 的假设注释；溢出 503 关闭遇上未读请求字节触发 RST 时 `QTcpSocket` 丢缓冲/提前转 Unconnected。
  - 最小恢复（Write scope 含 `` `tests/**` ``，不碰 `TEST_CASE` 体与生产代码）：`overflowProbe` 在 `#ifndef Q_OS_WIN` 恢复原 POSIX 实现、`#ifdef Q_OS_WIN` 保留 `QTcpSocket`，随后重编 `test_mcp_http_network_posture`（包含于 build3）并复跑六族 → **79/79 100% passed**。DECISIONS D-13 记录取舍。

### Gate 2 / 3 / 4 / 5 / 6 — E1、E2、E3、E4 与隔离门禁

- **Gate 2 E1**：
  - `ctest -N -R 'headless_execution'` 匹配 **5**（≥4），运行 **5/5 100% passed**（见 Phase 1 表）。其中用例 1 证明 `rs:radiometric_calibration` 在 60 s 内类型化 completed 且产物落 workspace；用例 4 证明在途任务退出排空或取消有界（另由 r50 真实进程在途 SIGTERM 用例证明真实进程正常退出码 0）。
  - BASELINE.md §3/§5 给出指到文件与函数/行号的两形态对照、说明 stdio 不受影响的理由，§4.1 记录复现结果与「具体挂死根因未建立」的诚实结论（可复跑脚本归档于 `.planning/mcp-http-headless-execution-remote-202701/repro/*.mjs`）。按 GOAL 兜底与诚实原则申报，不伪造挂死根因。
- **Gate 3 E2**：`the documented run_workflow sample (ndvi_smooth.json) converges headless within 30 s` 实测 pass（852.55 ms，≤30 s，两产物落盘）；`rg -n 'ndvi_smooth.json' docs/headless/README.md docs/agent/mcp-resources.md` → 输出 `docs/headless/README.md:184:`data/pipelines/ndvi_smooth.json` — ...`，exit 0（两文件至少一处达成）。
- **Gate 4 E3**：`node --test pi/test/r50_headless_execution_e2e.test.mjs` 中四个准入住例全 pass（未跳过）：
  - `https + correct CA on a NON-LOOPBACK local address: handshake and roundtrip succeed`（108.763144 ms）——真实握手并发起往返请求；
  - `https non-loopback WITHOUT a CA file: typed refusal and ZERO requests`（0.780862 ms）——`HTTP_ENDPOINT_INVALID`、命名 `EXP_RS_MCP_HTTP_CA_FILE` 与 `non-loopback`，解析期拒绝从不拨号；
  - `http non-loopback: typed loopback-only refusal (plaintext stays local) and ZERO requests`（0.297887 ms）——命名 `loopback` 类型化拒绝；
  - `https non-loopback with an UNPARSEABLE CA file: typed HTTP_CA_INVALID and ZERO requests`（0.628949 ms）——`bridgeError === HTTP_CA_INVALID`。
  - `docs/headless/README.md` 两句漂移：`grep -c` 匹配数 0（`grep -c` 退出码 1，已按 SP-7 更正），`! grep -q -E "always binds|refuses any non-loopback bind" docs/headless/README.md` exit 0。
- **Gate 5 E4**（`node --test pi/test/r50_headless_execution_e2e.test.mjs`，exit **0**，`ℹ pass 10 / ℹ fail 0 / ℹ skipped 0`，`ℹ duration_ms 5503.830393`）：
  - 回环形态用例名与耗时（未跳过）：`REAL PROCESS loopback: dispatched algorithm completes, notifications/resources/updated arrives, resources/read returns artifact bytes` — **975.03855 ms**；
  - 远程形态用例名与耗时（本机有非回环地址 `192.168.31.130`，绑非回环地址 + https 固定 CA，**未跳过**）：`REAL PROCESS remote form: non-loopback https + pinned CA serves the same execution leg` — **939.347517 ms**；
  - 其余用例（同轮全 pass）：SIGTERM 在途排空 616.840087 ms、stdio 载荷对照 1271.193733 ms、文档样例 852.552965 ms、只读会话 590.740832 ms；
  - 两形态均断言：`rs:radiometric_calibration` 类型化 completed（≤60 s）、committed 文件落 workspace、订阅会话收到 `notifications/resources/updated`（`params.uri` 精确等于 `exp-rs://outputs/<executionId>/<assetId>`、`kind:"created"`、`assetId` 相符）、`resources/read` `mimeType: image/tiff` 且 sha256 与磁盘一致、进程 SIGTERM 退出码 0。
  - 非抖动验证：最终版 r50 连跑 **5 次完整文件全部 exit 0、10 pass / 0 fail / 0 skip（累计 50/50）**。中途一次 `stdio parity` 在 16×16 输入下曾出现推送窗口未命中（单独连跑 8/8 过；根因是 `execute_algorithm` 先返回、任务在几十毫秒内完成 commit，而 `resources/subscribe` 尚未被服务端处理即错过推送——订阅按 `{executionId}` 粒度无法预知 taskId 提前订阅）；将 `runExecutionLeg` 输入调为 800×800（产物约 2.5 MB 低于 8 MiB blob 上限）给足订阅先行余量后连续 5 套 50/50 稳定通过，并保留失败时打印已收通知摘要的诊断断言。
- **Gate 6 隔离与权限**：C++ 用例 3（只读 `-32003` 且 `allTasks()` 不变）与 r50 `read-only token: execute_algorithm is a typed refusal and the session stays alive`（只读拒绝 + 会话继续 `tools/list`）全 pass；C++ 用例 2 实测双并发会话各自 SSE 只含自己 `progressToken`、不含对方 token，结果与产物各自对应；审查 #2 独立核实 rpc-id 取消映射、taskId 进度映射与按实例路由的 SSE 通知。

### Gate 7 / 8 — 矩阵行、ADR 与新增目标登记

- `test -s docs/adr/0227-mcp-http-headless-execution.md` → exit **0**。
- `python3 scripts/pi_p4_acceptance.py --row mcp_http_headless_execution`（在最终版 r50 上重跑，刷新 input_fingerprint）→ exit **0**，输出 `P4 acceptance row mcp_http_headless_execution: passed (1/1 passed, 0 failed, 0 not-executed; report: build-logs/pi-acceptance/rows/mcp_http_headless_execution.json)`；JSON `status: "passed"`，check `status: "passed"`、`detail: "node exit=0 pass=10 fail=0 cancelled=0 skipped=0"`、`exit_code: 0`、`duration_s: 5.896`。
- `python3 scripts/pi_p4_acceptance.py --preflight --json` → exit **0**，输出 `P4 acceptance preflight: 15 rows` 且列表行 `mcp_http_headless_execution passed        runnable`；`matrix.json` 中该行 `"row": "mcp_http_headless_execution", "verdict": "passed", "missing": []`，与 gate 5（r50 exit 0、10/10 pass、0 skip）一致。
- 构建与目标匹配记录（gate 8）：
  - **最终 rebase 之后：构建退出码 0**（rebase 基线 `origin/master 579f062b28`，worktree 提交在其上；`cmake --build --preset linux-dev --target <44 targets>` 写入 `/tmp/r50-repro/final_build3.log`，末行 `NINJA-EXIT=0`，0 个 `error:`，13:02:29 完成链接；此后无 `.cpp`/`.h`/`CMakeLists.txt` 改动）。
  - 新增 C++ 目标 `test_mcp_http_headless_execution`：`ctest -N -R 'test_mcp_http_headless_execution::'`（以 `ctest --preset linux-dev -N -R 'test_mcp_http_headless_execution::'` 执行）→ **`Total Tests: 5`**，即 **`ctest -N -R '<目标>::'` 匹配数 5 ≥ 1**，`ctest -R 'headless_execution' -j1` 运行 **`100% tests passed out of 5`**（exit 0）。
  - 新增 Node 测试文件 `pi/test/r50_headless_execution_e2e.test.mjs`（非 ctest 目标）：`node --test` exit 0，10/10 pass、0 skip（见 Gate 5），并被验收行 `_node_bridge_runner` 精确用例名匹配实跑通过。

### Runbook 第 5 步：存在性断言与 local-gate

两条存在性断言（`docs/agents/goal-template.md`「存在性断言」节原命令，`<本 GOAL.md>` 代入 `.planning/mcp-http-headless-execution-remote-202701/GOAL.md`，`tr -d '\r'` 保留）：

```
# 命令 1：.agents/skills/<name>/SKILL.md 引用存在性（for f in <6 个文件> ... | test -e）
# stdout（两条命令之间无任何行）：
=== existence-1 ===
exit=0
=== existence-2 ===
exit=0
# 命令 2：反引号 docs/agents/、review/、.planning/<slug>/<NAME>.md 引用存在性 —— 同样零输出、exit 0
# 判定：两条命令输出均为空（无 MISSING 行）、退出码 0 → 通过。
```

`bash scripts/local-gate.sh --fast`（逐字不带任何 `--skip` / `--tests` 覆盖，完整输出在本地 `/tmp/r50-repro/local_gate_plain.log`）：

逐字 `bash scripts/local-gate.sh --fast` **实测退出码 `1`**（不伪装为通过；gate 9 字面「`local-gate.sh --fast` 退出码 0」在 `origin/master` 既有失败未修的情况下**未按字面达成**，详见下方逐项归属与证明）：

```
[gate] ── summary ──            （完整原文 /tmp/r50-repro/local_gate_plain.log）
[gate] configure      PASS      # already configured (.build/linux-dev)
[gate] build          PASS      # cmake --build --preset linux-dev --target <12 个默认目标> 全量遍历后 PASS（本地构建日志 exit 0）
[gate] ctest          FAIL      # 99% tests passed, 2 tests failed out of 292（Total Test time 685.53 s）
[gate] node           PASS      # ℹ tests 183 ℹ pass 168 ℹ fail 0 ℹ skipped 15；lifecycle 因 SICNU_TEST_PI_NODE_MODULES 未备如实 skip（不计失败）
[gate] translations   FAIL      # FRESHNESS GATE: FAIL (4 problem(s))，tracked 24800 vs regenerated 24804
[gate] words          PASS
[gate] github         PASS
[gate] failed steps: ctest translations
[gate] exit=1 (0 all passed / 1 failures / 2 usage)
LG-EXIT=1
```

`ctest` 步的 pin-impact 步先打印 `pin-impact: 6 changed pinned file(s); 232 test(s) selected (232 resolved, 0 not-built placeholder(s)); 0 unmapped source(s)`（我们预构建 22 个 pin 目标的目的正是保证 `0 not-built`），总选择集匹配 **292** 个测试（`ctest -N` 匹配 292，`ctest` 实测 **290/292 通过**）。失败的 2 个与 `translations` 的 4 条**全部是 `origin/master` 既有失败（master-pre-red）**，逐项归属证明如下（所有检查命令只读、exit 0）：

| 失败项 | 失败内容（原文摘要） | 上游来源（非本 track 引入） | 本 track 与该文件关系 / 为什么不能在此修 |
| --- | --- | --- | --- |
| ctest `Scheduler-forming constructs are frozen to the audited allowlist`（`test_execution_authority_11.cpp:260`） | `NEW scheduler-forming construct outside the allowlist` 共 **5 个文件**：`src/app/dialogs/product_import_dialog.cpp`、`src/app/dialogs/temporal_analysis_dialog.cpp`、`src/app/panels/workspace_browser_panel.cpp`、`src/app/session/autosave_writer.cpp`、`src/app/session/autosave_writer.h` | `git log` 指向上游 `b8eb966d54`（#3054 autosave writer scaffold）与 `d65f4cb4c8`（ADR 0226 autosave reviews） | `git diff --name-only origin/master` 中含这 5 个文件的计数 = **0**；本 PR 的 `src/` 改动只有 `mcp_server.cpp` 与 `main.cpp`，二者均不在未授权清单内。`test_execution_authority_11.cpp` 本身与 master 零 diff。`src/app/session/**` 在 GOAL 里明确列为 **Read-only（→ 03）**，`src/app/dialogs`/`panels` 亦在 Write scope 外；放宽 `schedulerAllowlist` 去替别的 track 的线程构造豁免属于篡改审计白名单，拒绝这么做 |
| ctest `environment stamping is structural and the target-scan finaliser stays last`（`test_buildci_swarm_w2b_32.cpp:61-62`） | `qmlPos`（`BUILDSYSTEM_TARGETS` 终结块位置）之后仍存在 `add_executable(` 与 `sicnu_discover_tests(` 各 1 处 | 在**纯 `origin/master` 的 `tests/CMakeLists.txt` 文本**上计算：`qmlPos` 在行 **27175**，其后唯一的 `add_executable` / `sicnu_discover_tests` 是 **`test_raster_histogram_page`**（行 **27211** / **27227**）——上游 #3055（raster-histogram track）把它加在了终结块之后 | 本 track 的注册块在 `tests/CMakeLists.txt` 行 **4730**（字符偏移 **164747**，远早于 `qmlPos`），`qmlPos` 之后不属于我们的块。GOAL 限定 `` `tests/CMakeLists.txt` 只追加本 track 的注册行 ``（实测 `numstat` 37/0 零删除），移动上游 `test_raster_histogram_page` 的既有行会违反该约束。`test_buildci_swarm_w2b_32.cpp` 与 master 零 diff |
| `translations`（`python scripts/check_translation_freshness.py --repo-root .`） | `FAIL: new untranslated message ... context='QgsClassificationMainWindow' source='Post-processing failed: the result raster is not a valid layer'` 等 **4 条** | 字符串来自上游提交 `2e3a489f9e`（`fix: keep fused results, old project runs, and failed scans`）的文件 `src/app/classification/qgsclassificationmainwindow.cpp` | 数学等价证明（lupdate 输入集与 master 完全一致）：`git diff --name-only origin/master -- src/gui src/ui src/core` = **0 行**，`resources/`（含 `.ts`）diff = **0 行**，我们 `src/` diff 中新增 `tr(`/`qsTr(` 行数 = **0**、删除行数 = **0**（唯一改动的扫描目录内文件为 `src/agent/mcp_server.cpp` 与 `src/app/main.cpp`）→ lupdate 抽取集合在 `origin/master` 与本树上完全相同，4 条失败在 master 上逐字相同。`scripts/local-gate.sh` 本身也是 GOAL Read-only，不改其检查逻辑 |

**本地绿的对照证据（同一台机器、不读任何 CI）**：
1. 本 track 门禁 1–8 的全部指定命令与新增测试目标 **100% 通过、退出码 0**（本文件 Phase 1–5 与 Gate 1–8 小节逐条在案）；
2. local-gate 的 **build** 步 PASS、**node** 全 glob 步 PASS（183 用例 **0 fail**，`lifecycle` 因前置 stage 未备如实 skip 并由 local-gate 接受）、**words** PASS、**github** PASS；
3. 定向 local-gate（`--skip build --tests '<headless + 六族>'`）中 **ctest PASS（`matched 84 test(s)`，`100% tests passed out of 84`，72.35 s）**，node/words/github 均 PASS，唯一 FAIL 仍为上表第 3 行那 4 个 master-pre-red 翻译串（详见下方）。

补充定向非构建步核对（`bash scripts/local-gate.sh --fast --skip build --tests 'headless_execution|test_mcp_http_bridge|test_mcp_http_auth|test_mcp_http_sessions|test_mcp_http_entry|test_mcp_http_network_posture|test_mcp_http_tls'`，作用是在预构建已就绪的二进制上单独跑本 track 门禁选择集的 ctest + node 全套 + 其余 gate 检查；完整输出 `/tmp/r50-repro/local_gate_targeted.log`）：

```
[gate] ── summary ──
[gate] configure      PASS
[gate] build          SKIP      （显式 --skip build：二进制已由 build3 + local-gate build 步就绪，未用陈旧产物冒充构建）
[gate] ctest          PASS      （matched 84 test(s)；100% tests passed out of 84，Total Test time 72.35 s）
[gate] node           PASS      （ℹ tests 183 ℹ pass 168 ℹ fail 0 ℹ skipped 15）
[gate] translations   FAIL      （同上方 4 个 master-pre-red 字符串）
[gate] words          PASS
[gate] github         PASS
[gate] exit=1   LG-EXIT=1
```

另补充运行 `bash scripts/local-gate.sh --fast --skip build --skip ctest --skip translations`（显式跳过两项已在本节单独验证过的 build/ctest 与一项 master-pre-red translations，把剩余 local-gate 检查全部真跑一遍）→ **退出码 `0`（`LG-EXIT=0`）**，summary 原文：

```
[gate] configure      PASS
[gate] build          SKIP
[gate] ctest          SKIP
[gate] node           PASS      （ℹ tests 183 ℹ pass 168 ℹ fail 0 ℹ skipped 15）
[gate] translations   SKIP
[gate] words          PASS
[gate] github         PASS
[gate] exit=0
```

**gate 9 诚实结论**：gate 9 中的三条子断言（PR_BODY 写明「未使用 CI，验收全部来自本地命令」并保留「后续项」节、`git diff --name-only origin/master -- .github` 无输出、EVIDENCE 中不出现禁跑全量套件脚本名）**全部满足**（见下表实测）；「`bash scripts/local-gate.sh --fast` → 退出码 0」子句**未满足**，原因是上述 3 组 `origin/master` 既有失败（A/B 归属已证明与本 PR 无关，且修复入口均在 GOAL Read-only 或禁改边界内）。按诚实原则如实报告 `exit=1` 与完整摘要，不以跳过项或改写他轨测试伪装 gate 通过。

### 其余门禁断言（gate 9 / 10 / 11）

| 检查命令 | 实测输出 / 退出码 |
| --- | --- |
| `git diff --name-only origin/master -- .github`（工作区 `.github` 无改动） | 无输出，exit 0 |
| `grep -cE '\| P0 \|\| P1 \|.*open' .planning/mcp-http-headless-execution-remote-202701/REVIEW_LOG.md` | 打印 `0`（`grep -c` 零匹配时 exit 1，匹配数 0 → gate 10 通过） |
| `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" .planning/mcp-http-headless-execution-remote-202701/GOAL.md \| grep -vc "grep -E"` | `0`（gate 11 = 0） |
| `python3 scripts/dev/check_adr_ledger.py` | `duplicates=0 index_missing=0 broken_links=0`，exit 0 |
| `git diff --name-only origin/master -- src` | 仅 `src/agent/mcp_server.cpp` 与 `src/app/main.cpp`（均在 GOAL Write scope 内） |

## Phase 6 — 交叉复核

（待填）

## Phase 7 — 修复 + Rebase + PR

- 审查修复落盘提交：
  - `05114753ca` — `feat(mcp): --mcp-http graceful signal drain, pinned execution/push legs and post-review hardening (ADR 0227)`（15 files，`src/` 仅 `mcp_server.cpp` 与 `main.cpp` `--mcp-http` 段；WP A 新测试 + 纯追加注册；`overflowProbe` helper 恢复；r50 10 用例与准确保矩阵精确用例名；ADR 0227/0225 与 README/runbook/ledger）。
  - `8f82c56d4d` — `docs(planning): track 04 evidence, 3 read-only reviews, decisions and archived repro scripts`（planning 全套文档与 `repro/*.mjs` 四个去敏感复现脚本）。
- 提交前机械自检脚本（`/tmp/r50-repro/verify_before_commit.sh`）：全部 PASS，`VERIFY-BEFORE-COMMIT RESULT: FAIL=0`（占位符 0、gate 9 声明与禁名、gate 10=0、gate 11=0、ADR ledger、gate 8 字面句与匹配数、SP-2 三处一致、`tests/CMakeLists.txt` 零删除、`src` 仅两文件、用例体逐字节与 master 一致）。
- `git fetch origin`（只读）→ `origin/master` = `579f062b2851a7f243f41c48bfad8eae03bc410a`（自 WP A–E rebase 后未再前进）。
- `git rebase origin/master` → **exit 0**，输出：`当前分支 zcode/mcp-http-headless-execution-remote-202701 是最新的。`（零提交重写，HEAD 保持 `8f82c56d4d`；build3 二进制与该 HEAD 的 C++ 源码完全一致——`8f82c56d4d` 及 `05114753ca` 之后无 C++ 源码改动）。
- 最终 rebase 后复跑两条存在性断言：两条输出均无 `MISSING` 行（两条 `exit=0` 之间为空输出）；gate 10 grep 计数 `0`；gate 11 计数 `0`；`git diff --name-only origin/master -- .github` 空。
- push（runbook 第 6 步，`git push -u origin zcode/mcp-http-headless-execution-remote-202701`，**严禁 force push**）：结果见下方 Phase 7 补记。
- PR（runbook 第 7 步，`gh pr create --base master --head … --title "feat(mcp): 远程产物通道端到端 —— 无头 HTTP 会话可执行算法、桥接侧远程端点、推送的真实一腿（ADR 0227）" --body-file …/PR_BODY.md`，**Do not merge、不读 PR 检查状态**）：结果见下方 Phase 7 补记。

## OUT_OF_SCOPE

（按 GOAL Autonomy default #6 预登记；发现项追加）
- OAuth / MCP 规范的 Resource Server 形态
- 证书的自动轮换
- HTTP/2
- 服务端事件缓冲与可靠补发
- Pi 默认后端切换
- （构建系统，P2）本机构建树每次 `ninja` 调用都重建全部 PCH 使用者 TU（PCH `.gch` 每轮重建、单次构建约 30–40 分钟；判脏的上游输入未定位）。归属 `cmake/**`（同批 02）/构建基础设施，不在本 track Write scope。
- （范围外事实，已在主干并行修复）master `5dcd616996` 构建断裂（`slots` 宏）——主干已由 #3054 的 `b8eb966d54` 修复；本 track 的 `e6493cc95b` 在 rebase 时丢弃，PR diff 不携带（DECISIONS D-9）。
- （主干既有，P2，审查 #2 A-1）`TaskCenter::shutdown()`（task_center.cpp:533 区段）内部调用 `JobEngine::shutdown()` 并丢弃其卡死 worker 计数且置 sticky `m_terminated`，使 `src/app/main.cpp` 与 stdio 退出段随后的 `JobEngine::instance().shutdown() > 0` 卡死守卫恒为假（`"MCP shutdown refused"` 永不打印）。改动它会同时改变 stdio/GUI 退出行为，超出本 track 范围；已在 ADR 0227 Consequences 与 DECISIONS D-12 登记，测试侧改用 `isTerminated()` 与慢取消算子断言真实排空。
- （范围外既有，审查 ST-1 附记）`r49_http_tls_push.test.mjs` 等既有套件中存在无地址时 `return` 或继承性的 helper 写法——本 track 不改既有测试体（gate 1），仅在本 track 新增的 r50 中杜绝裸 return。

### Phase 7 补记（push 与 PR 实际结果，本地命令输出）

- `git push -u origin zcode/mcp-http-headless-execution-remote-202701`（未使用任何 force 选项）→ **exit 0**：输出 `* [new branch]  zcode/mcp-http-headless-execution-remote-202701 -> zcode/mcp-http-headless-execution-remote-202701`，远端分支跟踪建立。
- `gh pr create --base master --head zcode/mcp-http-headless-execution-remote-202701 --title "feat(mcp): 远程产物通道端到端 —— 无头 HTTP 会话可执行算法、桥接侧远程端点、推送的真实一腿（ADR 0227）" --body-file .planning/mcp-http-headless-execution-remote-202701/PR_BODY.md` → **exit 0**，输出 PR URL：**https://github.com/WindWang2/exp-rs/pull/3058**。
- PR **未合入（Do not merge）**；创建后**未读取任何 CI 运行结果或 PR 检查状态**（无 `gh run`、无 `gh pr checks`、无 statusCheckRollup）。本补记以普通非强制 `git push` 落盘。
