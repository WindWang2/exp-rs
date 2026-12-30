# EVIDENCE — mcp-http-network-posture-202612

证据纪律：每条能力声明 = 本地命令 + 退出码；`ctest -R` 先 `ctest -N -R` 记匹配数；令牌字节永不落盘；无 CI，一切验收来自本地命令。

## Phase 0（2026-12-30）

| 命令 | 退出码 | 结果摘要 |
| --- | --- | --- |
| `git fetch origin --prune` | 0 | 无新引用冲突 |
| `git rev-parse origin/master` | 0 | `08653f39d8`（GOAL 基线 `8ef6a2daa` 之后 12 提交，全属已合入的 #3019；明细见 BASELINE §1） |
| `gh auth status` | 0 | 已登录 WindWang2（keyring），无需重试 |
| `gh pr list --state open --limit 50 --json …` | 0 | 4 个开放 PR（#3020/3021/3022/3023）；对 track 相关路径过滤均 0 交集（BASELINE §2） |
| `ls docs/adr \| sort \| tail` | 0 | 最高号 `0222-mcp-http-sessions-and-auth.md` → 本 track ADR = 0223 |
| `grep -rn 'readOnlyHint\|destructiveHint\|idempotentHint' src/ \| wc -l` | 0 | `0`（工具目录无副作用标注 → 依据表手工建立，BASELINE §3） |
| `grep -rn -- '-3200[0-9]' src/agent/mcp_server.cpp src/agent/mcp_http_bridge.cpp` | 0 | `-32000`×8、`-32002`×3；`-32001` 空闲 → `kReadOnlyToolErrorCode = -32001` |
| `grep -rn 'mcp_http' --include='CMakeLists.txt' src/ cmake/` | 0 | app TU 宿主 = `src/app/CMakeLists.txt:328-332`；`src/agent/CMakeLists.txt` 无 mcp_http 行 → 不新增源文件即无登记需求（DECISIONS D-7） |
| `git worktree add ../exp-rs-mcp-http-network-posture-202612 -b zcode/mcp-http-network-posture-202612 origin/master` | 0 | 18263 文件检出，HEAD = `08653f39d8` |
| `git check-ignore -v .planning/mcp-http-network-posture-202612/GOAL.md; echo $?` | 1（期望） | 无输出（白名单生效，runbook 第 2 步通过） |

### 资源日志（Build resources 硬约束）

- 本宿主可测（Linux `ps`/`uptime` 可用）。Phase 0 无构建；构建期每 60 s 的 CPU/RSS 日志随各 Phase 追加。

## OUT_OF_SCOPE（Autonomy default #6 登记；Phase 0 起持续追加）

- **TLS 终止**：本 track 之后令牌在链路上仍可见；非回环暴露仅限可信二层网段或 TLS 终止反向代理（ADR 0222 §7 / network-boundaries R4 延续）。
- **OAuth / MCP Resource Server 形态**：仅记录不实现。
- **`resources/subscribe` 的网络化推送**。
- **Pi 默认后端切换**。
- **Pi 桥客户端的 loopback 限制**：`HTTP_LOOPBACK_HOSTS` 使 Pi 桥无法直连非回环端点——本 track 不改（客户端侧反代/隧道属部署话题）；r48 e2e 因此全部走 `127.0.0.1`。

## Phase 1（WP A：每令牌作用域）——进行中

| 命令 | 退出码 | 结果摘要 |
| --- | --- | --- |
| `cmake --preset linux-dev` | 0 | 首次 configure（worktree） |
| `cmake --build --preset linux-dev --target test_mcp_http_auth` | 0 | （首编一次 Entry 私有类型编译错误，改为 cpp 局部 `ParsedLine` 后通过） |
| `.build/linux-dev/tests/test_mcp_http_auth` | 0 | **14 test cases / 385 assertions 全绿**（原 9 + 新 5：单行 Full、多行作用域、关键字大小写/非法行/行上限、失败加载不动旧表、单行回落） |

- 兼容性裁定（DECISIONS D-6 追加）：单行文件先严格解析 `<token> [full|read-only]`，成功 → 安装该作用域；任何失败 → 回落 `installToken(整文件)`，既有拒绝措辞（`minimum token length` / `whitespace`）逐字保留——既有测试零改动通过。
- 资源采样（构建中一次）：load ≈ 4.2/16 核（< 1.5×），python 编译进程 RSS ≈ 2.4 GiB（宿主 62 GB）→ 维持 -j2。

### Phase 1–4 实现落点（等待构建验证中）

- WP A：`mcp_http_auth.{h,cpp}`（`Scope`/多行解析/令牌表/`authenticate{ok,scope}`）+ `mcp_http_limits.h`（`kReadOnlyTools`/`kReadOnlyMethods`/`kReadOnlyToolErrorCode=-32001`/`kMaxTokenFileLines`）+ 桥 `dispatchJson` 只读门 + 桥 401 门改 `authenticate` 并记录 `pendingReadOnly`；单测 14/14 绿（385 断言）。
- WP B：`McpHttpAuth`（`FileIdentity`/`fileChangedSinceLoad`/`reloadFromFileIfChanged`/撤销宽限 `authenticate(nowMs)`）；桥（`--mcp-http-token-grace` → `Options::tokenGraceMs`、`maybeReloadTokensForPeer` 每来源 1/s、重读失败保留旧表）；main.cpp 旗标（digits-only，0..86400）。
- WP C：`McpHttpThrottle`（Qt-free，注入时钟序列 0/100/200/400/800/1600/2000/2000，≤2000 ms，成功清零，1024 来源界）；桥（`answerAuthFailure` 排队 401、`kMaxConnectionsPerClient=8` 每来源槽 + 503/`Retry-After: 1`、`--mcp-http-max-sessions-per-client`（0=跟随全局）+ `Session::peerAddress` + 每来源会话 503）。
- WP D：桥（清单配置后 Origin 精确字节匹配/403、`corsHeaders` 注入 `finishResponse` 与 SSE 头、OPTIONS 预检 204 先于鉴权、无 `Allow-Credentials`）；main.cpp（`validateAllowedOrigin` + 入口级"非回环 + 令牌"门）；entry 测试 4 例。
- 测试：`tests/test_mcp_http_network_posture.cpp`（新，11 用例）+ `tests/test_mcp_http_auth.cpp`（+5 用例）+ `tests/test_mcp_http_entry.cpp`（+4 用例）+ `tests/CMakeLists.txt`（+37 行注册块，仅追加）。

### Phase 1–4 验证证据（2026-12-30）

| 命令 | 退出码 | 结果摘要 |
| --- | --- | --- |
| `QT_QPA_PLATFORM=offscreen ctest -N -R 'test_mcp_http_bridge\|test_mcp_http_auth\|test_mcp_http_sessions\|test_mcp_http_entry'` | 0 | **37** 匹配（含 entry 的 NOT_BUILT 占位；gate 1 要求 ≥ 27；sicnu_geo_rs 构建后 entry 注册 15 例） |
| `QT_QPA_PLATFORM=offscreen ctest -N -R 'test_mcp_http_network_posture'` | 0 | **11** 匹配（gate 2 要求 ≥ 6） |
| `QT_QPA_PLATFORM=offscreen ctest -j1 -R 'test_mcp_http_auth\|test_mcp_http_network_posture\|test_mcp_http_bridge\|test_mcp_http_sessions'` | 0 | **100% tests passed out of 47**（auth 14 / posture 11 / bridge 16 / sessions 6；既有 bridge 16 与 sessions 6 用例体零改动） |
| `node --test pi/test/r45_c_http_transport.test.mjs pi/test/r47_http_auth.test.mjs` | 0 | pass 13 / **fail 0**（real-entry 2 例待 sicnu_geo_rs） |
| `node --test pi/test/no_drift.test.mjs` | 0 | exit 0 |

调试期修复（均已回绿）：节流 wire 断言放行 Qt CoarseTimer ±5% 漂移（精确序列由假时钟单测钉住）；轮换用例显式 `maxSessions=8`（默认单会话表下无头 initialize 的僵尸替换属 #3017 逐字行为，非轮换语义）；"另一来源"以**源地址绑定 127.0.0.2**实现（Linux 全 127/8 本机可达，目标地址仍是监听口 127.0.0.1）；accept 时刻的 503+FIN 与 QTcpSocket 的 connect 完成事件同批竞速会丢缓冲（"Invalid socket descriptor"）→ 溢出探针改用 POSIX 原始套接字（`overflowProbe`，内核级读）。

资源日志（构建期两次采样）：load ≈ 2.4–4.2 / 16 核（< 1.5× 阈值），cc1plus RSS ≈ 0.6–2.4 GiB / 宿主 62 GB → 维持 `-j2`。

### git status --porcelain（WP A-D commit `862a3fec12` 时点，工作树其余为 planning/docs）

```
 M .planning/mcp-http-network-posture-202612/DECISIONS.md
 M .planning/mcp-http-network-posture-202612/EVIDENCE.md
 M docs/agent/mcp-resources.md
 M docs/development/pi-product-agent/acceptance-runbook.md
 M docs/headless/README.md
 M docs/security/network-boundaries.md
 M pi/README.md
 M scripts/pi_p4_acceptance.py
```

### Phase 5（WP E）验证证据（2026-12-30，sicnu_geo_rs 构建后）

| 命令 | 退出码 | 结果摘要 |
| --- | --- | --- |
| `cmake --build --preset linux-dev --target sicnu_geo_rs test_mcp_http_entry` | 0 | 应用二进制 118 MB + entry 测试 |
| `QT_QPA_PLATFORM=offscreen ctest -N -R 'test_mcp_http_bridge\|…\|test_mcp_http_entry'` | 0 | **51** 匹配（entry 15 例注册，含 4 例新 Origin 旗标门） |
| `QT_QPA_PLATFORM=offscreen ctest -j1 -R 'test_mcp_http_entry'` | 0 | **15/15 passed** |
| `QT_QPA_PLATFORM=offscreen ctest -j1 -R 'test_mcp_http_bridge\|test_mcp_http_auth\|test_mcp_http_sessions\|test_mcp_http_entry\|test_mcp_http_network_posture'` | 0 | **100% tests passed out of 62**（家族全量：36 既有零改动 + 15 entry + 11 posture） |
| `node --test pi/test/r48_http_network_posture_e2e.test.mjs` | 0 | **tests 3 / pass 3 / fail 0 / skipped 0**，5.1 s（gate 6：无跳过项）——用例：scopes+rotation+per-client caps over one server、per-client cap 1、allowed-origin 回环拒绝 |
| `node --test pi/test/r45_c_http_transport.test.mjs pi/test/r47_http_auth.test.mjs` | 0 | tests 15 / pass 15 / **fail 0 / skipped 0**（真入口用例实跑） |
| `node --test pi/test/no_drift.test.mjs` | 0 | exit 0 |
| `python3 -I scripts/pi_p4_acceptance.py --row mcp_http_network_posture` | 0 | **passed (1/1 passed, 0 failed, 0 not-executed)**；报告 `build-logs/pi-acceptance/rows/mcp_http_network_posture.json` |
| `python3 -I scripts/pi_p4_acceptance.py --preflight --json` | 0 | 输出含 `mcp_http_network_posture`：verdict passed / missing [] / checks 1 passed（与 gate 6 一致） |

r48 调试修复记录：轮换内容必须真正移除旧令牌（原稿误留 FULL → 永不进宽限撤销 → 宽限后 400 而非 401）；`writeTokenFile` 以目录为参（ro.token 直写用 writeFileSync）；**McpBridge 在构造期读两个 env**——env 晚于构造会静默走 stdio 路径（独立进程、无 HTTP 作用域门），env 必须先于 `new McpBridge`（探针复现 + 注释钉进测试）。

资源日志：应用构建 load 峰值 ≈ 4/16 核，cc1plus RSS 峰值 ≈ 2.4 GiB（宿主 62 GB）→ 全程 `-j2`。

### Phase 6（WP F）验证证据（2026-12-30）

| 命令 | 退出码 | 结果摘要 |
| --- | --- | --- |
| `bash scripts/local-gate.sh --fast` | **0** | configure PASS / build PASS / ctest PASS（默认家族 59 匹配）/ node PASS（全套件 162 tests：147 pass、0 fail、15 skipped——均为前置未满足的类型化跳过：r46 e2e 需 pi/node_modules、model-runtime-lifecycle 需 SICNU_TEST_PI_NODE_MODULES，与本 track 改动无关）/ translations PASS / words PASS / github PASS |
| `test -s docs/adr/0223-mcp-http-scopes-rotation-origins.md` | 0 | ADR 0223 存在（编号 Phase 0 复核确认：现最高 0222） |
| `rg -n 'mcp-http-allowed-origin' docs/headless/README.md docs/agent/mcp-resources.md` | 0 | 各 ≥ 1 命中（headless README 旗标表行、mcp-resources network-posture 小节） |
| 存在性断言（goal-template 两条） | 0/0 | 两条输出均为空（无 MISSING） |
| `git diff --name-only origin/master -- .github` | - | 无输出（0 文件） |
| `git diff --name-only origin/master -- src` | - | 仅 `src/agent/mcp_http_{auth,bridge}.{h,cpp}`、`src/agent/mcp_http_limits.h`、`src/app/main.cpp` |

### Phase 7 交叉复核证据（子代理 #3 本机复算，2026-12-30）

| 命令 | 结果 |
| --- | --- |
| `ctest -N -R 'test_mcp_http_bridge\|test_mcp_http_auth\|test_mcp_http_sessions\|test_mcp_http_entry'`（.build/linux-dev） | **Total Tests: 51**（gate 1 ≥ 27） |
| `ctest -N -R 'test_mcp_http_network_posture'` | **Total Tests: 11**（gate 2 ≥ 6） |
| `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" .planning/…/GOAL.md \| grep -vc "grep -E"` | **0**（gate 10） |
| `git diff --name-only origin/master -- src \| sort` | 6 文件（gate 8：仅 mcp_http_* × 5 + main.cpp） |
| `rg -n 'mcp-http-allowed-origin' docs/headless/README.md docs/agent/mcp-resources.md \| wc -l` | **3**（两文件各 ≥ 1，gate 7） |
| `git diff origin/master -- tests/test_mcp_http_bridge.cpp` / `-- …sessions` | 均为空（既有用例零改动，gate 1） |

### Phase 7 复核修复后终态验证（2026-12-30）

| 命令 | 退出码 | 结果摘要 |
| --- | --- | --- |
| `cmake --build --preset linux-dev --target <全部 mcp_http 目标 + sicnu_geo_rs>`（-32003 切换后） | 0 | 全部重编 |
| `QT_QPA_PLATFORM=offscreen ctest -j1 -R '<五家族>'` | 0 | **100% passed out of 62** |
| `node --test pi/test/r48_http_network_posture_e2e.test.mjs` | 0 | pass 3 / fail 0 / **skipped 0** |
| `node --test pi/test/no_drift.test.mjs` | 0 | exit 0 |
| `python3 -I scripts/pi_p4_acceptance.py --row mcp_http_network_posture` | 0 | passed (1/1) |
| `python3 -I scripts/pi_p4_acceptance.py --preflight --json` | 0 | 行 verdict=passed、missing=[]、checks 1 passed（与 gate 6 一致） |
| `git fetch origin && git rebase origin/master` | 0 | 无上游漂移（08653f39d8） |

| `bash scripts/local-gate.sh --fast`（复核修复后重跑） | **0** | 七步全 PASS（configure / build / ctest 59 / node / translations / words / github） |
