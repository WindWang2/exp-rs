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
| `grep -c "always binds\|refuses any non-loopback bind" docs/headless/README.md` | 0（命中 0） | 两句漂移表述已删除；改为按 `--mcp-http-host` 现实描述绑定姿态 |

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

（Phase 5 其余证据待填）

### Gate 7 — 验收矩阵 preflight（`python3 scripts/pi_p4_acceptance.py --preflight --json`）

- 退出码 0；`P4 acceptance preflight: 15 rows`；JSON 写入 `build-logs/pi-acceptance/matrix.json`（gitignored）。
- 新行：`{"row": "mcp_http_headless_execution", "verdict": "passed", "missing": []}`——与 gate 5（r50 exit 0、8/8、零跳过）一致。`regression` 行仍为既有 `partial`（Python 受管环境/云端凭据缺失，与本 track 无关，沿用既有登记）。
- `--row mcp_http_headless_execution` 的实跑记录在 C++ 目标构建与既有六族回归完成后追加（同一构建树串行）。

## Phase 6 — 交叉复核

（待填）

## Phase 7 — 修复 + Rebase + PR

（待填）

## OUT_OF_SCOPE

（按 GOAL Autonomy default #6 预登记；发现项追加）
- OAuth / MCP 规范的 Resource Server 形态
- 证书的自动轮换
- HTTP/2
- 服务端事件缓冲与可靠补发
- Pi 默认后端切换
- （构建系统，P2）本机构建树每次 `ninja` 调用都重建全部 PCH 使用者 TU（PCH `.gch` 每轮重建、单次构建约 30–40 分钟；判脏的上游输入未定位）。归属 `cmake/**`（同批 02）/构建基础设施，不在本 track Write scope。
- （范围外事实，已入轨修复）master `5dcd616996` 构建断裂（`slots` 宏）——见 Phase 0 的 `P0 (out of scope)` 节与 commit `e6493cc95b`。
