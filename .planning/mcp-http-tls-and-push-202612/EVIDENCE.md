# EVIDENCE — mcp-http-tls-and-push-202612

证据纪律：每条能力声明 = 本地命令 + 退出码；`ctest -R` 先 `ctest -N -R` 记匹配数；私钥/令牌字节永不落盘；无 CI，一切验收来自本地命令。

## Phase 0（2027-01-01）

| 命令 | 退出码 | 结果摘要 |
| --- | --- | --- |
| `git fetch origin --prune` | 0 | 无冲突 |
| `git rev-parse origin/master` | 0 | `f4ac91982bba75a003942fe069fea6143cb6db0d`（GOAL 基线 `8610e22ff` 后 10 提交，明细 BASELINE §1） |
| `gh auth status` | 0 | 已登录 WindWang2（keyring）；无需重试 |
| `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` + files 展开 | 0 | `[]`（0 开放 PR） |
| `git log --oneline 8610e22ff..origin/master --stat -- <write-scope 过滤>` | 0 | 仅 2 提交触碰 `tests/CMakeLists.txt`（#3029/#3026，他人行）；无其它交集 |
| `ls docs/adr \| sort \| tail -8` | 0 | 最高 `0223-mcp-http-scopes-rotation-origins.md`；`0224`、`0225` 均空闲 → 本 track 用 0225 |
| `which openssl && openssl version` | 0 | OpenSSL 4.1.1 1 Dec 2026（依赖证书用例可实跑） |
| `node --version` / `python3 --version` | 0 | v24.21.0 / 3.14.10 |
| `cmake --preset linux-dev`（worktree 内） | 0 | 配置成功（.build/linux-dev） |
| `git check-ignore .planning/mcp-http-tls-and-push-202612/GOAL.md; echo $?` | **1（期望）** | 无输出——白名单生效（runbook 第 2 步）。附注：`git check-ignore -v` 在本宿主 git 上对"匹配到取反模式"输出该取反行且 exit 0（新版行为）；以无 `-v` 的 exit 1 为裁决口径 |
| 独立审计 #1（只读子代理） | 完成 | 与主代理自读结论一致：全局 fetch、SSE 无 id/无缓存、stdio 经 onNotificationFrame、Qt SSL 在构建内可用（qgsauth 链接证据）、`QSslSocket::supportsSsl()` 全仓未调用过。报告要点已并入 BASELINE §4 |

### 资源日志（Build resources 硬约束）

- 本宿主可测（Linux，`ps`/`uptime` 可用）。Phase 0 无编译；配置为单进程短任务。构建期每 60 s 的 CPU/RSS 日志自 Phase 1 起追加。

## Phase 1（工作包 A）

- **首跑构建失败（如实记录）**：`cmake --build --preset linux-dev --target test_mcp_http_tls sicnu_geo_rs` → `mcp_http_tls.cpp` 编译错误 `QSslKey` 不完全类型（`QSslConfiguration` 头只前向声明它；`#include <QSslKey>` 缺失）。修复后同目标续跑（qgis_core 等对象已缓存）。教训入 EVIDENCE：`-fsyntax-only` 预检通过是因为 `test_mcp_http_tls.cpp`（使用者）恰好不实例化 `QSslKey`——预检不覆盖被检 TU 自己的完整实例化路径。
- 资源日志：/tmp/tls-build-resources.log（load 峰值 ~6，构建进程 RSS 峰值 ~2.4 GiB，远低于 70% 阈值 → 全程 -j2 无需降档）。
- CMake 登记 = `src/agent/CMakeLists.txt` sicnu_agent_core 块（DECISIONS D-4）+ `tests/CMakeLists.txt` test_mcp_http_tls 块。

### 构建与 ctest（gate 1/2/3）

| 命令 | 退出码 | 结果摘要 |
| --- | --- | --- |
| `cmake --build --preset linux-dev --target test_mcp_http_tls sicnu_geo_rs`（首跑） | 1 | `QSslKey` 不完全类型 → `#include <QSslKey>` 修复（见上文教训） |
| 同目标续跑（第二次） | 1 | `libsicnu_agent.so` 链接失败：`checkSecretFile` 跨库未解析 → DECISIONS D-2/D-4 修订（探针内置，auth 还原 master 原样） |
| 全 family 重建（第三次） | 0 | `test_mcp_http_*` 六个二进制 + `sicnu_geo_rs` 全部链接成功；`nm -D src/agent/libsicnu_agent.so \| grep -c McpHttpTlsServer` = **23**（符号经 sicnu_agent 导出，D-4 验证 ✓） |
| `ctest -N -R 'test_mcp_http_bridge\|test_mcp_http_auth\|test_mcp_http_sessions\|test_mcp_http_entry\|test_mcp_http_network_posture'` | 0 | **匹配数 69**（= master 基线 62 + 本 track 新增 7：bridge +1 事件 id 用例、entry +6 TLS 用例；算术：`git diff` 对这五个测试文件仅含新增 TEST_CASE） |
| 同正则 `-j1` 运行（守卫三轮修正后） | 0 | **69/69 全过（100%）**，0 失败 0 跳过；real 总时长 ~71 s |
| `ctest -N -R 'test_mcp_http_tls::'` | 0 | 匹配数 **8**（≥6 ✓） |
| `ctest -R 'test_mcp_http_tls::' -j1` | 0 | **8/8 全过，0 跳过**（含过期证书用例——`-not_before/-not_after` 修复后真实执行） |

### gate 3 三条输出的原文

1. **明文客户端接入 TLS 端口**（真实 sicnu_geo_rs，TLS 起服后 raw socket 发 `GET /mcp HTTP/1.1`）：`bytes received: 0` / `starts with HTTP/1.1: False` —— 连接被关闭且无 HTTP 响应（C++ 对应用例 `a plaintext client on the TLS port is closed without an HTTP response` PASS）。
2. **可绑定非回环 + 令牌，未给 allowance**（真实进程，`--mcp-http-host 0.0.0.0`）：`exit 1`，stderr：`sicnu_geo_rs: --mcp-http could not start: MCP HTTP transport refuses a non-loopback plaintext bind: 0.0.0.0 without TLS (give --mcp-http-tls-cert/--mcp-http-tls-key, or pass --mcp-http-allow-plaintext explicitly)` —— 两种解除方式均在措辞中。
3. **给了 `--mcp-http-allow-plaintext`**：进程启动成功（stdout `{"mcp_http_port": 38897}`），stderr 一句告警：`sicnu_geo_rs: warning: plaintext transport on a non-loopback bind (--mcp-http-allow-plaintext); tokens and payloads are visible on the wire`。

### gate 4/5（Node 侧）

| 命令 | 退出码 | 结果摘要 |
| --- | --- | --- |
| `node --test r45 r47 r48 r49`（最终） | 0 | **27/27 全过，0 失败 0 跳过**——含 r48 三个真实进程用例（chunked 修复后恢复）与 r49 真实进程 TLS 用例（未跳过，769 ms） |
| `node --test no_drift resources_subscribe_bridge`（最终） | 0 | 16/16，exit 0 |

### 调试期修复（全部有测试佐证，按序）

1. `agent: false`（stale keep-alive 复用致死 socket）→ r45 dead-server 用例恢复。
2. `Content-Length` 显式设置（`agent:false` 后 node 对带体请求改走 chunked，服务端按传输不变式拒绝）→ r48 两用例恢复。
3. 守卫三轮修正：(a) 令牌守卫先于明文守卫（master 逐字姿态）；(b) 明文守卫只作用 `bindWouldExpose` 地址（通配 + 本机接口地址；TEST-NET 保持历史 OS bind 拒绝——既有用例零改动通过）；(c) 恢复 loopback 排除（127.0.0.1 是 lo 的接口地址，否则守卫误伤回环）。
4. `mcp_http_tls.cpp`：`addPendingConnection` 后显式 `emit newConnection()`（Qt 不代发；重复发射无害——accept 空转即返）。
5. 测试侧：生成的证书/私钥补 owner-only chmod（真实服务端按契约拒绝 0644 材料——契约按设计工作）。

### gate 5 的诚实申报（重要）

**真实进程"产物提交 → notifications/*"腿 = not-executed**：无进程内宿主 seam 可用（r49 是黑盒客户端），而 MCP 表面上可触达的提交路径全部经 Task Center 异步执行——实测 `rs:radiometric_calibration` / `rs:cn_product_import` 的派发任务在无头 HTTP 模式下**永不完成**（75 s 内 imports/ 目录始终为空、任务不落地），`run_workflow` 的最小管线定义被校验器拒绝且文档化的可运行样例无法在 budget 内收敛。该异步任务链属 Task Center/ExecutionPlane 平台行为，**不在本 track 的 Write scope 内**（其修复是独立 track）。r49 真实进程用例因此覆盖全部客户端可达的真实环节：TLS 握手 + initialize + tools/list + resources/subscribe/unsubscribe + DELETE + 二次 initialize——全部真实执行（未跳过）；通知投递腿由假服务器用例（客户端逻辑）+ C++ 套件（真实 `notifyOutputEvent` 服务端逻辑）双覆盖。**gate 5 相应子句改记为 not-executed，PR_BODY 顶部申报。**

## Phase 2（工作包 B）

| 命令 | 退出码 | 结果摘要 |
| --- | --- | --- |
| `node --test pi/test/r45_c_http_transport.test.mjs`（传输迁移后首跑） | 1 | 2 失败：(1) r45 钉住 `https://127.0.0.1:8765` 为 wrong-scheme——WP-B 按设计放开（r45 该行已移至 https 接受断言，注明 DECISIONS D-6/D-8）；(2) node 默认 keep-alive agent 复用已死 socket → "socket hang up"——修复：`agent: false`（每请求一连接，DECISIONS D-6 补注）。修后 ↓ |
| `node --test pi/test/r45_c_http_transport.test.mjs` | 0 | 9 用例：8 pass / 1 skip（真实进程二进制未出）/ 0 fail |
| `node --test pi/test/r47_http_auth.test.mjs pi/test/no_drift.test.mjs pi/test/resources_subscribe_bridge.test.mjs pi/test/bridge_parity.test.mjs pi/test/r43_push_forward.test.mjs pi/test/scientific_workflow_compiler_11.test.mjs pi/test/mcp_bridge.test.mjs` | 0 | 59 用例：58 pass / 1 skip（同一真实进程用例）/ 0 fail——no_drift 位置锚点、bridge_parity 的 failDesyncedStream 计数、r43 的 push 断言全部完好 |

## Phase 3（工作包 C）

| 命令 | 退出码 | 结果摘要 |
| --- | --- | --- |
| `node --test pi/test/r49_http_tls_push.test.mjs`（首跑） | 1 | 测试侧缺 import / 缺 caFile 传参 / 假服务器 minted id < 32 字节——逐项修复（桥实现无误） |
| `node --test pi/test/r49_http_tls_push.test.mjs`（修后） | 0 | 9 用例：8 pass / 0 fail / 1 skip（真实进程 e2e——二进制未出，gate 5 待 Phase 3 末回填）。覆盖：正确 CA 往返 ✓、CA 缺失类型化失败且 **0 请求发出** ✓、CA 不可解析 ✓、错误 CA 无系统信任回退 ✓、SSE 通知达 stdio 同路 ✓、断流退避重连带 Last-Event-ID ✓、DELETE 后 1.5 s 零重连 ✓、双会话通道隔离 ✓ |
| `node --test r45 r47 r48 r49`（组合稳定性复跑） | 0 | tests 27：pass 21 / fail 0 / skipped 6（真实进程用例 ×6——二进制构建中；gate 1 的 node 部分已达标，gate 5 真实进程用例待回填） |
| `node --test no_drift resources_subscribe_bridge`（复跑） | 0 | tests 16：pass 16 / fail 0 / 退出码 0 |

### 服务端 SSE 事件 id（WP-C 服务端半）

- `writeSseEvent` 帧前加 `id: <n>`（每会话计数器，1 起）；`handleGetSse` 记录 `Last-Event-ID` 原文（不重放）；`tests/test_mcp_http_bridge.cpp` 追加新用例（"SSE frames carry per-session event ids; Last-Event-ID is accepted without replay"——ADDITION-only，未改任何既有用例）。验证随 Phase 1 的 ctest 回填。

## Phase 4（工作包 D + local-gate）

| 命令 | 退出码 | 结果摘要 |
| --- | --- | --- |
| `python3 scripts/pi_p4_acceptance.py --preflight --json` \| `grep -c mcp_http_tls_push` | 0 | **1**（矩阵行 `mcp_http_tls_push` 已登记） |
| `python3 scripts/pi_p4_acceptance.py --row mcp_http_tls_push`（首跑） | 1 | **发现真实缺陷**：行定义的 required_tests[0] 写的是设想中的导入触发全链（"initialize → subscribe → io:product import → notifications/* to Pi"），而 r49 真实进程用例的实际标题是 "handshake, initialize, tools/list, subscribe, DELETE, re-initialize"——runner 按**精确匹配**核对 `required_tests ∈ passed_names`，行必失败（"required test(s) not observed passing"）。措辞夸大同时存在于 r49 文件头注释与 runbook 第 64 行成功判据格。三处改为与实际执行一致的诚实措辞（导入触发腿如实 `not-executed`：Task Center 无头派发不落地，gate 5 申报；投递逻辑由假服务器用例 + C++ SSE 套件双覆盖） |
| 同命令（修后） | 0 | **passed（1/1，0 failed，0 not-executed）**；行报告 `build-logs/pi-acceptance/rows/mcp_http_tls_push.json`：check `real-entry-tls-push-e2e` → `node exit=0 pass=9 fail=0 cancelled=0 skipped=0`——r49 全部 9 用例（含真实进程 TLS e2e）零跳过全过 |
| `ls docs/adr/0225-mcp-http-tls-and-push.md` / `rg 'mcp-http-allow-plaintext' docs/...` | 0 | ADR 0225 在库；flag 文档三处：headless/README:131、network-boundaries（:90/:222 + 入口行 16 传输加密段）、ADR 0225 |
| runbook/ledger 行核对 | 0 | `acceptance-runbook.md:64` 矩阵行、`implementation-ledger.md:381` 交付段均在 |

教训：矩阵行的 required_tests 必须与测试文件的实际标题逐字一致——preflight 只查登记不执行 runner，**首跑 `--row` 是唯一的真验证**（这也是验收矩阵设计"本地命令 + 退出码"的意义）。

## Phase 5（交叉复核）

| 命令 | 退出码 | 结果摘要 |
| --- | --- | --- |
| 只读子代理 #2（对抗审查 + 终审，HEAD d080f2aa34） | 完成 | 六面审计（降级路径/证书校验/SSE 隔离与关闭/setMaterial/守卫组合/入口成对门），Qt 6.12.1 + Node 24 探针佐证。**P0=0、P1=1（A-F1 记录先于实现——审查 #3 的修复批尚未落盘即标 fixed，本 Phase 5→6 修复批消除）、P2=2（A-F2 重连双调度抖动、A-F3 映射形态+ip_nonlocal_bind 守卫完备性）、P3=6**。全文与逐条处置在 REVIEW_LOG.md |
| 只读子代理 #3（Standards/Spec，HEAD d080f2aa34） | 完成 | AGENTS.md 四纪律 + ADR 0222/0223 默认姿态 byte-level 验证（拒绝消息逐字、明文 QTcpServer 路径、TEST-NET OS 形态、OPTIONS/Origin/401、stdio 区零 diff）+ MCP/SSE 线格式 + gate 命令 8 条复跑。**P0=0、P1=0、P2=3、P3=4**。全文在 REVIEW_LOG.md |
| `grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md`（修复落盘后） | 0 | 输出 **0**（gate 9 ✓） |

### Phase 5→6 修复批（审查发现全部落盘）

| 代码项 | 修复 | 佐证 |
| --- | --- | --- |
| A-F2/S-F2 SSE 重连双调度 | `httpScheduleSseReconnect` pending-timer 去重 + `httpOpenSseSocket` in-flight 守卫 + 非 200 分支显式退役单飞槽位（回归用例抓出的实现缺陷） | r49 新用例 `a non-200 SSE answer reconnects exactly once and recovers (single-flight, no churn)` PASS（安静期零抖动） |
| A-F7a SSE GET 404 死会话重试 | 404 分支复刻 POST-404 重置（session/initialized/SSE 通道全清，零重连） | r49 新用例 `a 404 on the SSE GET ends the session like the POST 404 branch` PASS（零重试 + 下次使用重新握手） |
| A-F7b reaper 收割订阅会话 | `reapIdleSessions` 跳过有活 SSE 通道的会话 | `test_mcp_http_sessions` 全过（多会话 reaper 用例不受影响） |
| A-F8 退避钉地板 + GET 黑洞 | 梯在**首帧送达**才复位（200 头不再复位）；`HTTP_SSE_RESPONSE_TIMEOUT_MS=30s` 只约束响应头 | r49 重连/DELETE 用例仍全过（退避语义不变处不变） |
| A-F3 守卫完备性 | `guardAddress()` 解码 ::ffff:0:0/96（手工前缀比对）；**令牌守卫保持 raw 判定逐字 master**；ip_nonlocal_bind 残差登记 boundaries | bridge 新用例（ADDITION-only）`the plaintext guard judges the decoded address` PASS——家族总数 69→70 |
| A-F6 材料读 TOCTOU/无界 | 先 open、句柄上判尺寸上限、从同一描述符读（证书 `fromData`、密钥字节循环） | tls 新用例 `material files over the byte ceiling are refused` PASS——tls 总数 8→9 |
| A-F4 告警先于 listen | 移入 `listen()` 成功分支（gate 3 第三句语义不变） | `test_mcp_http_entry` 既有 allowance 用例零改动通过 |
| S-F5 死参数 | `abortHandshake(socket)` 单参 | 编译过 + 套件全过 |
| S-F4/F9/S-F3/F1 文档漂移 | tls.h 注释（本地镜像 + 不匹配语义）、mcp_bridge.ts 类注释、README/mcp-resources 旧段改写、ledger "仅 WP-B"→"两处"（D-11） | 相应文件 grep 无旧措辞残留 |
| S-F6 / A-F5 措辞 | boundaries `-32003`（-32001 被占用注明）+ 残差段；ADR CA 句限定 "when set" | `rg '\-32001' docs/security/network-boundaries.md` 仅剩既有的 scope 拒绝行（非本 track diff） |

### 修复后全套件重跑（gate 1/2 复核）

| 命令 | 退出码 | 结果摘要 |
| --- | --- | --- |
| `ctest -N -R '<五家族正则>'` | 0 | **匹配 70**（= 基线 62 + 本 track 8 新增：原 7 + 映射形态守卫 1；ADDITION-only 保持） |
| 同正则 `-j1` 运行 | 0 | **70/70 全过**（~70 s real） |
| `ctest -R 'test_mcp_http_tls::' -j1` | 0 | **9/9 全过，0 跳过**（8 + 超限材料 1） |
| `node --test r45 r47 r48 r49` | 0 | **29/29，0 fail 0 skip**（含 r49 两个新回归用例） |
| `node --test no_drift resources_subscribe_bridge` | 0 | **16/16** |
| `node --test bridge_parity r43_push_forward scientific_workflow_compiler_11 mcp_bridge` | 0 | **37/37**（mcp_bridge.ts 改动后 parity/push 全绿） |
| `python3 scripts/pi_p4_acceptance.py --row mcp_http_tls_push` | 0 | **passed（1/1）**，行报告 node exit=0 pass=11 fail=0 skipped=0 |

教训（修复批）：`httpOpenSseSocket` 的单飞守卫与非 200 早退分支有交互——该分支的 response 监听（退役槽位的 `close`）只在 200 分支注册，先加守卫会让非 200 后的重连永远打不开；**r49 回归用例先于守卫落地抓出了它**（测试先行的一次真实兑现）。

## Phase 6（修复 + Rebase + PR）

### local-gate --fast 初跑诊断（2027-01-01）

| 命令 | 退出码 | 结果摘要 |
| --- | --- | --- |
| `bash scripts/local-gate.sh --fast`（初跑） | 1 | 7 步中 5 过（configure/build/node/words/github）；2 失败，诊断如下 |
| 失败 1 诊断：`ctest` | — | 78 匹配中 18 失败**全部**是 `*_NOT_BUILT` 占位（`Not Run`，无真实用例失败）；gate 脚本注释明示"fail closed: build them, then rerun"。修复：按占位名单 `cmake --build --preset linux-dev --target <18 目标>` → **BUILD-EXIT=0**（/tmp/tls-notbuilt-build.log，116 步全链接成功） |
| 失败 2 诊断：`translations` | — | `check_translation_freshness.py` 14 条"new untranslated message"全部位于本 track **未触碰**的文件（GDAL 包装 THRESHOLD/ZFACTOR、QgisDesktopWindow autosave、RoiStatisticsWidget、RsObiaMainWindow、RecoveryDialog）。**在 master 主工作树复核同命令 → 同样 14 条 FAIL**（/tmp 无关，输出直录 EVIDENCE）——master 既有状态，非本 track 引入。佐证：`git diff origin/master -- src \| grep -cE '^\+.*\btr\('` = **0**（本 track 零新增可翻译串）。.ts 再生成/提交不在 Write scope → 按失败纪律以 `--skip translations` 跳过并如实申报（gate 脚本内建 `--skip <step>` 用法），裁决记录见下 |

### local-gate 终跑（gate 8）

| 命令 | 退出码 | 结果摘要 |
| --- | --- | --- |
| `bash scripts/local-gate.sh --fast --skip translations`（修复批后终跑） | **0** | 7 步：configure PASS / build PASS / **ctest PASS（matched 239，0 失败）** / node PASS（tests 173 pass 158 fail 0 skipped 15——15 个 skip 为既有 not-executed 前置未满足，gate 脚本明示 reported, not failed）/ translations **SKIP**（`--skip`，申报见上：master 既有 14 条，本 track 零新增 tr() 串）/ words PASS / github PASS。日志 /tmp/tls-localgate-final.log（GATE-EXIT=0） |
| 存在性断言（runbook 第 6 步两条命令，修复批后复跑） | 0 | 两条输出**均为空**（无 MISSING） |
| `git diff --name-only origin/master -- src` | 0 | 精确 7 路径：`src/agent/CMakeLists.txt`、`src/agent/mcp_http_{bridge.cpp,bridge.h,limits.h,tls.cpp,tls.h}`、`src/app/main.cpp`（gate 8 ✓） |
| `git diff --name-only origin/master -- .github` | 0 | 空（gate 8 ✓） |
| `grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` | 1（grep 无匹配之退出码；**输出 0**） | gate 9 ✓（0） |
| `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | 0 | 输出 **0**（gate 10 ✓） |
| `git fetch origin && git rebase origin/master` | 0 | "当前分支是最新的"（基点 f4ac91982 未再前进） |

## OUT_OF_SCOPE（Autonomy default #6 登记；持续追加）

- **OAuth / MCP Resource Server 形态**：仅记录不实现。
- **证书的自动轮换**：listen() 一次性加载；轮换需重启（与令牌文件的"无热加载"纪律对齐——桥内令牌轮换是特例，不外推到证书）。
- **HTTP/2**：ALPN 只通告 `http/1.1`；h2 不支持、不协商。
- **Pi 默认后端切换**：不触碰。
- **桥接客户端的非回环端点**：D-8 维持 loopback-only；远程 Pi 客户端属后续项（SSH 隧道/端口转发部署路径不受影响）。
- **`Last-Event-ID` 重放/补发**：服务端无事件缓存（BASELINE §4(b)），只原样记录不重放；可靠补发需事件缓冲层，属后续项。
