# EVIDENCE — pi-sdk-1-11-and-probe-readiness-202612

证据政策：每条能力断言映射到本地命令 + 退出码，或显式标注 `not-executed`。SDK 版本：**1.10.0 → 1.11.0**。No CI：本文件不引用任何远端运行/检查状态。

## Phase 0 — 基线审计 + 前置自检（2026-12-24）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| fetch | `git fetch origin --prune` | 0 | origin/master = `8de0c23f442541b1599363d40c254c8ed5978e65`，`git log 8de0c23f4..origin/master` 空 |
| gh 登录态 | `gh auth status` | 0 | OK（WindWang2） |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files` | 0 | 3 个（#2863/#2864/#2866）；重叠分析见 DECISIONS D1 |
| #2847 | `gh issue view 2847 --json number,title,state,body,assignees,labels` | 0 | OPEN、无 assignee、无 PR 认领 → 认领（D2） |
| npm 供应链 | `npm view @earendil-works/pi-coding-agent@1.11.0 dist.integrity dist.tarball dependencies --json` 等（存档 `.build/pi-1-11-research/npm-view-1-11-0.json`） | 0 | 见 BASELINE §3 |
| CHANGELOG | raw.githubusercontent `packages/coding-agent/CHANGELOG.md` @ main | 0 | [1.11.0] 无 Breaking Changes 节 |
| AuthContext 锚点 | tarball 解包 grep -c × 7 | 0 | 7/7 恰好一次（BASELINE §3） |
| pwsh | `command -v pwsh pwsh-preview powershell` | 1 | 不存在 → static 自测（D3） |
| worktree | `git worktree add ../exp-rs-pi-sdk-1-11-and-probe-readiness-202612 -b zcode/pi-sdk-1-11-and-probe-readiness-202612 origin/master` | 0 | 建立于 `8de0c23f44` |
| 白名单自检 | `git check-ignore .planning/pi-sdk-1-11-and-probe-readiness-202612/GOAL.md` | 1（无输出） | 通过（runbook 第 2 步；`-v` 形式显示否定模式命中属预期） |
| 凭据存在性 | bash 逐变量 `[ -n "${!v+x}" ]`（只判存在，不打印值） | 0 | 9 个变量全部 UNSET（逐字名见 BASELINE §7 的 `_TEST_ENV_NAMES` 记录：gate/language/real/evidence/key/endpoint/model/prefix/python_root 九个角色）→ P4 真实采样照旧 not-executed |
| stage 目录 | `ls -d build-managed ~/projects/rs-studio/pi18-stages build-logs/pi17-stages`（worktree 与主仓库均查） | 2 | 均不存在 → Phase 1 全新备齐；主仓库 `.build/linux-dev` 属 master checkout，不用于本分支 |

### git status --porcelain（Phase 0 首次 commit 前）

```text
（首次 commit 后由下文各阶段小节如实粘贴）
```

## Phase 1 — 工作包 A（WP A，2026-12-24）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| gate 1a 版本同步 | `rg -n '1\.10\.0' pi/product-runtime/*.mjs src/agent/runtime/pi_process.cpp cmake/PiRecipe.cmake` | **1（0 命中）** | 通过 |
| gate 1b 新版本 | `rg -n '1\.11\.0' pi/product-runtime/version.mjs src/agent/runtime/pi_process.cpp` | 0 | 3 命中（version.mjs:3、pi_process.cpp:265/:561） |
| 语法 | `node --check` × 25 个 wrapper/测试 mjs；`py_compile prepare_pi_runtime.py` | 0 | 全部通过 |
| 打包单测 | `python3 -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py'` | 0 | **25/25 OK**（首轮 10 errors 为 dist.patch 文件缺 dts 段——regen 脚本已修正并复跑） |
| stage 预热 | `python3 -I -B scripts/prepare_pi_runtime.py --destination build-managed/pi-sdk --cache-dir build-managed/pi-cache`（`build-logs/wp-a-prepare-warm.log`；首次 SSL EOF 重试一次，预算 14.7 s ≪ 15 min） | **0** | Pi 1.11.0 / Node 24.22.3；16,307 文件；patched_files 含 model-runtime.js + .d.ts；121 包、8 个 pi-* 全 1.11.0；notices（third-party-packages.json）随闭包重算，license 分布 MIT 59 / Apache-2.0 38 / BSD-3 13 / ISC 6 / BlueOak 4 / 0BSD 1 |
| **gate 2 离线重建** | `python3 -I -B scripts/prepare_pi_runtime.py --destination build-managed/pi-sdk-offline-check --cache-dir build-managed/pi-cache --offline --node-archive build-managed/pi-cache/node-v24.22.3-linux-x64.tar.gz`（7.2 s） | **0** | 通过 |
| 确定性 | 两 stage 全文件 sha256 对比 | 0 | **STAGES_IDENTICAL (byte-for-byte)** |
| 产品 stage | `prepare_pi_product.py --destination build-managed/pi-product --sdk-stage …` + `--verify-stage` | 0 / 0 | 五模块 + pi-product.json 绑定通过 |
| 合并前缀 | 手工合并（share/pi-runtime.json + pi-product.json、libexec/node、pi-agent、pi-product、share/pi 全真实复制，297 MB）+ `prepare_pi_product.py --verify-install build-managed/pi-install` | 0 | 完整安装完整性通过 |
| gate 2 后半 | `SICNU_TEST_PI_NODE_MODULES=… node --test pi/product-runtime/test/auth-context.test.mjs`（系统 node 24.21.0） | **0** | 1/1 pass——AuthContext 补丁在 1.11.0 上绿侧成立 |
| **gate 3 Node 全套件** | `SICNU_TEST_PI_NODE_MODULES=… SICNU_TEST_PI_PRODUCT_PREFIX=… build-managed/pi-sdk/…/node --test --test-concurrency=1 pi/product-runtime/test/*.test.mjs`（`build-logs/wp-a-node-suite.log`） | **0** | **68/68 pass，0 fail，0 skipped** |

### WP A 期间发现并修复的升级适应（记 DECISIONS D13）

1. `protocol.test.mjs`/`checkpoint-protocol.test.mjs`/`checkpoint-redaction.test.mjs` 中模型"当前运行时"的 `1.10.0` 字面量改为导入 `PI_VERSION` / `CHECKPOINT_PI_VERSION`（checkpoint-migrate.test.mjs 既有先例）；`breaking-changes-1-8.test.mjs` 的安装 SDK 版本断言改为与 `PI_VERSION` 交叉核对。
2. `checkpoint-migrate.test.mjs:121` "newer versions" 列表的 `"1.11.0"`（旧钉定版时的 newer 字面量）改为从 `pinned` 派生（`patch+1` / `minor+1` / `2.0.0`）——升级后 `1.10.1` 低于 pinned 会走 legacy 准入检查，旧列表语义失效。
3. Node 套件必须以 **staged node 24.22.3** 运行：`main.mjs:53` 要求 `process.versions.node === NODE_VERSION("24.22.3")`，系统 node 24.21.0 下 3 个 INSTALLATION_INVALID 失败；GOAL Tests 行的 `node --test` 以 staged node 满足（D14）。
4. relocated e2e 测试需 `SICNU_TEST_PI_PRODUCT_PREFIX` 合并前缀 → 已装配 `build-managed/pi-install` 并 `--verify-install` 通过。

### git status --porcelain（WP A 提交前）

```text
 M .planning/pi-sdk-1-11-and-probe-readiness-202612/{BASELINE,DECISIONS,PLAN,EVIDENCE,REVIEW_LOG}.md
 M cmake/PiRecipe.cmake
 M pi/product-runtime/README.md
 M pi/product-runtime/test/{breaking-changes-1-8,checkpoint-migrate,checkpoint-protocol,checkpoint-redaction,protocol}.test.mjs
 M pi/product-runtime/version.mjs
 M scripts/prepare_pi_runtime.py
 M src/agent/runtime/pi_process.cpp
 M tests/test_pi_runtime_packaging.py
 R vendor/pi/pi-1.10.0-runtime.lock.json -> vendor/pi/pi-1.11.0-runtime.lock.json
 M vendor/pi/package.json
 M vendor/pi/package-lock.json
 M vendor/pi/patches/{manifest.json,0001-model-runtime-auth-context.source.patch,0001-model-runtime-auth-context.dist.patch}
```

## Phase 2 — 工作包 B（WP B，2026-12-24）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| **AuthContext 红侧** | 未补丁夹具（stage 副本 + 从 npm tarball 还原两个文件，sha256 与 manifest `before_sha256` 逐一相等）+ `node --test pi/product-runtime/test/auth-context.test.mjs`（`build-logs/wp-b-auth-red.log`） | **1（预期失败）** | `Ambient OpenAI environment must not authorize a built-in provider: 39 !== 0`——未补丁 1.11.0 用环境探针授权内置 provider |
| **AuthContext 绿侧** | 补丁 stage + 同测试（WP A 已跑） | **0** | 1/1 pass——补丁在 1.11.0 上必需且有效（red/green 闭环） |
| 生命周期测试（新） | `pi/product-runtime/test/model-runtime-lifecycle{,.test}.mjs`（子进程夹具）+ `node --test …` | **0** | 1/1 pass；判定 JSON 8 项全 true：created / authContextUsed / credentialWriteSurvivedDispose / disposeResolved / rotatedKeyDurable（getProviderAuthStatus source=runtime）/ refreshStopsAfterDispose（`{aborted:true}`）/ stateReadableAfterDispose / secondDisposeResolved |
| gate 3 dispose 命中 | `rg -n 'dispose' pi/product-runtime/test/*.test.mjs` | 0 | ≥1 命中（model-runtime-lifecycle.test.mjs + protocol/checkpoint 既有 session.dispose 命中） |
| diagnostics 通道复验 | 68/68 Node 套件（WP A）含 `SettingsManager.drainErrors()` 空集断言 | 0 | 1.11.0 下无 diagnostics 泄漏 |
| directCallError 可见性 | `EXCLUDED_TOOLS`（codemode/mcp/read/bash/…全排除）+ host 工具未实现 `directCallError?` | — | **产品不可见** → 不补测试（D15）；签名记录于研究文档 §3 |

### git status --porcelain（WP B 提交前）

```text
 M .planning/pi-sdk-1-11-and-probe-readiness-202612/{DECISIONS,EVIDENCE}.md
?? docs/research/2026-12-23-pi-1-11-upstream.md
?? pi/product-runtime/test/model-runtime-lifecycle-fixture.mjs
?? pi/product-runtime/test/model-runtime-lifecycle.test.mjs
```

## Phase 3 — 工作包 C（WP C，2026-12-24）

| 检查 | 命令 / 位置 | 退出码 | 结果 |
| --- | --- | --- | --- |
| O1 修复 | `scripts/pi_p5_release_probe.ps1` delivery 段：`test_python_agent_mvp.exe` prepare 步骤（`'Python agent prepares an environment and delivers a verified NDVI change mask'`，15 min 预算，scrubbed console tail），env 集与 `.sh:373-386` 等价（PATH/QT_QPA_PLATFORM/HOME/USERPROFILE/SICNU_TEST_PYTHON_ENV_ROOT/SICNU_PYTHON_EXECUTABLE/SICNU_PYTHON_EXECUTION） | — | 代码就位 |
| O2 修复 | delivery filter 单一来源 `$script:DeliveryHarnessFilter = 'Approved Python GUI calls deliver*'`；报告 `harness` 字段保留全名 | — | 代码就位 |
| O4 修复 | `$driverEnv['SICNU_TEST_REQUIRE_PI'] = '1'`；delivery 后精确四图清单（`$script:RequiredScreenshotNames`）fail-closed（缺图 throw、多图 throw） | — | 代码就位 |
| O3 修复 | `Get-HostPlatform`（windows/linux/macos/unknown）→ `platform = Get-HostPlatform`；硬编码 `'windows'` 移除 | — | 代码就位 |
| `-SelfTest` 入口 | `[switch]$SelfTest`：filter 无逗号+通配、四图集合、REQUIRE_PI 强制（脚本自检）、managed-env prepare 存在、platform 无硬编码 | — | 代码就位 |
| **gate 5 静态自测** | `python3 -I -B build-logs/wp-c-selftest-static.py`（pwsh 不存在的替代执行入口；本地工具不入库） | **0** | `P5 probe STATIC self-test passed (verified-on: static; no pwsh on this host, no probe step executed).` |
| gate 5 grep | `rg -n 'SICNU_TEST_REQUIRE_PI' scripts/pi_p5_release_probe.ps1` | 0 | 3 命中（:97/:118/:401） |
| schema 守卫扩展 | `tests/test_pi_p5_probe_schema.cpp` 新 SECTION"windows form fail-closed invariants are locked"（O1/O2/O3/O4 + SelfTest 入口静态锁定） | — | ctest 结果见 Phase 5 |
| `.sh` 对照 | delivery 负载字段未变（`require_pi` 不新增，避免 `.sh` 越范围改动）→ schema 对齐自动成立 | — | D17 |

### git status --porcelain（WP C 提交前）

```text
 M scripts/pi_p5_release_probe.ps1
 M tests/test_pi_p5_probe_schema.cpp
```

## Phase 4 — 工作包 D（WP D，#2847，2026-12-24）

| 检查 | 命令 / 位置 | 退出码 | 结果 |
| --- | --- | --- | --- |
| 聚合字节上限 | `native_conversation_runtime.cpp`：content/reasoning 回调内 `m_responseBytes + bytes > m_responseByteLimit` → `exceedResponseLimit()`（默认 16 MiB；`SICNU_NATIVE_RESPONSE_MAX_BYTES` 正整数覆盖，idiom 沿用 `SICNU_LLM_TRANSFER_TIMEOUT_MS`） | — | 代码就位 |
| 总时长上限 | `m_responseTimer`（单次，每 `sendNextResponse` 重置）：超时 → `finishRun(false, "Native model response exceeded its total time limit.")`（默认 10 min；`SICNU_NATIVE_RESPONSE_DEADLINE_MS` 覆盖）；`finishRun` 停表 | — | 代码就位 |
| typed 错误路径 | 解析栈内只记录错误 + `m_client->cancel()`（abort 的 OperationCanceledError 被 client 抑制，typed 文案不被覆盖）+ `QTimer::singleShot(0)` 事件循环终态 | — | 无 reentry |
| 回归测试（新） | `tests/test_native_conversation_runtime_limits.cpp`（loopback SSE 夹具，3 用例）+ CMakeLists 注册块 | — | ctest 结果见 Phase 5 |
| 构建资源 | `build-logs/build-resource-monitor.log`（60 s 采样）：`-j2` 全程，load 峰值 < 8（16 核阈值 24） | — | 无降级触发 |
| configure | `cmake --preset linux-dev`（后台完成） | **0** | `build-logs/configure-1.log` |

### git status --porcelain（WP D 提交前）

```text
 M src/agent/runtime/native_conversation_runtime.h
 M src/agent/runtime/native_conversation_runtime.cpp
 M tests/CMakeLists.txt
?? tests/test_native_conversation_runtime_limits.cpp
```

## Phase 4b — 检查点准入表两档移动（自契约强制，2026-12-24）

| 检查 | 命令 / 位置 | 结果 |
| --- | --- | --- |
| 发现 | `grep -n 'kPinnedPiVersion' src/agent/runtime/conversation_checkpoint_store.cpp` → `:52 "1.10.0"`（自契约注释 `:50`"must move together with pi_process.cpp and the vendor lock"）；`pi_conversation_runtime.cpp:22`（自契约注释 `:20`）；GOAL 对 `conversation_checkpoint_store.*` 的"无需改动"假设被 Phase 0 复核推翻 | D18：与 1.10 track D-008 同型，移动属升级完整性义务 |
| 移动 | pinned `1.10.0 → 1.11.0`（full）、legacy `1.8.0 → 1.10.0`（history-only）；1.8.x 及更早落入 unsupported | 语义与 1.10 track 相同 |
| C++ 夹具同步 | `test_pi_process.cpp`（7 处字面量：synthetic receipt ×2、ready ×2、checkpoint envelope、断言 ×2）、`test_r31_t02_gui.cpp`（recipe 键列表锁名 + receipt ×2 + 内嵌 JS）、`test_conversation_checkpoint_store.cpp`（default 参数、legacy 夹具 ×3、pinnedForeign、期望表 newer=1.11.1/9.0.0、unsupported 增 1.10.1/1.8.0）、`test_pi_conversation_runtime.cpp`（legacy 夹具 1.8.0→1.10.0）、`test_conversation_list.cpp`/`test_conversation_fork_export.cpp`（wrapper 打戳夹具 →1.11.0） | `grep -rn '"1\.10\.0"' src/` → 仅两处 legacy 常量残留（合法） |
| 单一来源免改 | `test_python_agent_gui_delivery.cpp` 用 configure 注入宏 `SICNU_PI_SDK_VERSION`（CMAKE_CONFIGURE_DEPENDS 钉 version.mjs）→ 零编辑自动跟随 | `tests/CMakeLists.txt:22442-22449` |

## Phase 5 — 工作包 E（WP E，2026-12-24）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| 三阶段幂等备齐 | `bash scripts/ci/prepare_managed_env.sh`（`build-logs/wp-e-managed-env.log`） | 0 | `prepared: python-runtime`（CPython 3.12.16 + 离线 wheels）；`verified: pi-sdk`、`verified: pi-product` |
| MVP prepare 首轮 | `ctest -R 'test_python_agent_mvp::Python agent prepares'`（未设 `SICNU_TEST_PACKAGED_PYTHON`） | **8（失败）** | venv 由 `~/.local/bin/python3.12`（uv 符号链接 home）创建，`ensurepip` 失败于 "No module named 'encodings'"——test env 解释器钉值未被 staged python 覆盖 |
| opt-in reconfigure | `cmake --preset linux-dev -DSICNU_TEST_PACKAGED_PYTHON=<staged python3>`（`build-logs/configure-2.log`） | 0 | `SICNU_PYTHON_EXECUTABLE pin=…/build-managed/python-runtime/…/python3`（照 03 track 先例；失败 venv 已删，全新 prepare） |
| MVP prepare 终跑 | 同 ctest（`build-logs/ctest-mvp-prepare-2.log`） | **0** | venv `geospatial-v1-py312-06538e1d3e3c69e1`；`ready.json` → `bootstrap_interpreter=…/python-runtime/…/python3`（bundled，gate 1 义务） |
| **dev 四组合** | `SICNU_TEST_PYTHON_ENV_ROOT=… SICNU_TEST_PI_PRODUCT_PREFIX=…/pi-install SICNU_PI_P4_SCREENSHOT_DIR=… ctest -R 'python_gui::Approved Python GUI calls deliver' -j1`（`build-logs/ctest-gui-fourway.log`） | **0** | Passed（19.8 s）；**精确四图** `fourway-{en,zh_CN}-{native,pi}.png` 留存 `build-logs/pi-p5-screenshots/`（dev harness + 打包 Python + staged Pi 1.11.0；发布构建不在本 track 执行） |
| **gate 7 P4 fixture** | `python3 -I -B scripts/pi_p4_acceptance.py --language en --runs 1`（无 `--real`；`build-logs/p4-fixture-1.log`） | **0** | `status: passed`；report `pi_version == 1.11.0`（单一来源交叉断言通过）；1 run |
| **P4 本地服务驱动** | `python3 -I -B scripts/pi_p4_acceptance.py --local-service --samples 3`（`build-logs/p4-local-service-1.log`） | **0** | `status: passed`、`install_verified: true`、`pi_version: 1.11.0`；五类覆盖布尔全 true（multi_turn / streaming_tool_arguments / error_response / usage_reported / terminal_states）；真实产品进程链 main.mjs → controlled-session（1.11.0）→ protocol |
| 默认后端回归 | `ctest -R 'agent_backend::' -j1`（`build-logs/ctest-agent-backend.log`） | **0** | 2/2：native 默认 + 双向可达（默认不翻转） |
| **gate 6 #2847** | `ctest -R test_native_conversation_runtime_limits -j1`（TEST_PREFIX 注册后命令原样可用） | **0** | **3/3**：合法 ~2 MiB 分片响应逐字节送达；1 KiB 预算超限 typed 失败无二次请求；200 ms deadline 终止 stall 流 |
| gate 4 C++ | `QT_QPA_PLATFORM=offscreen ctest -R 'pi_process::|pi_conversation::|test_pi_p5_probe_schema|conversation_store::|r31_t02_gui::|Native ' -j1`（`build-logs/ctest-gate4-cpp.log`；GOAL 字面正则按本仓注册名适配——`pi_process::` 等 TEST_PREFIX 机制，见 D20） | **0** | **49/49，0 skip**（SICNU_TEST_PI_NODE + PRODUCT_PREFIX 注入后） |
| **gate 3 Node 终跑** | staged node `--test --test-concurrency=1 pi/product-runtime/test/*.test.mjs`（`build-logs/node-suite-final.log`） | **0** | **69/69，0 失败 0 跳过**（68 + 新 lifecycle 测试） |
| gate 4 Python 打包终跑 | `python3 -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py'` | **0** | **25/25 OK** |
| gate 1 终验 | `rg -n '1\.10\.0' pi/product-runtime/*.mjs src/agent/runtime/pi_process.cpp cmake/PiRecipe.cmake` → 0 命中；`rg -c '1\.11\.0' …` → 3 | 1 / 0 | 通过 |

### git status --porcelain（Phase 5 提交前）

```text
 M .planning/pi-sdk-1-11-and-probe-readiness-202612/{DECISIONS,EVIDENCE,PR_BODY}.md
 M docs/development/pi-product-agent/{implementation-ledger,model-validation,windows-packaging}.md
```

## 验收矩阵逐行（结论 ∈ {passed, partial, not-executed}，证据级别注明）

| 行 | 结论 | 证据锚点 |
| --- | --- | --- |
| SDK 与模型兼容 | **passed（local-service 驱动级，1.11.0）** | Phase 5 `report-local-service.json`：3 采样、五类覆盖全 true、install_verified、pi_version 1.11.0；真实 StepFun 另列 P4-REAL → not-executed |
| 默认行为收口 | **partial（Node 套件级，1.11.0）** | auth-context red/green 重做（红 39≠0 / 绿 exit 0）覆盖 ambient env/file 拒绝与仅内存凭据；`diagnostics()` 空集断言在 1.11.0 成立；"恶意项目扩展/只访问配置端点"行未在本 track 执行（前序 P0–P3 台账范围） |
| 宿主权威 | **partial（dev 四组合级）** | TaskCenter 任务行/完成态/资产/结果卡有四组合证据；进度/取消与完整资产通知未在本 track 执行 |
| 审批 | **partial（dev 四组合级）** | 正向审批门（审批前无任务 ID + 卡片点击）有证据；脚本/参数/目录变化、伪造授权等负例未在本 track 执行（前序台账） |
| 取消/故障 | **partial（C++ 回归级）** | Native 取消/失败路径由 `test_native_conversation_runtime(_limits)` 覆盖（取消终态、provider 错误、预算耗尽、deadline/stall、聚合超限）；模型流/环境准备/Python 长任务/Node 崩溃的 Pi 侧全矩阵未在本 track 执行 |
| NDVI | **passed（dev 四组合级）** | 四组合 9/4 oracle、NoData、EPSG:32648、GeoTIFF、血缘、双语断言全过（ctest-gui-fourway.log） |
| 结果界面 | **partial（dev 四组合级）** | 结果卡 output+assetId + Pi en 进程内恢复无重放；应用退出/重开仍可读、上图 click 未执行 |
| 双语 | **partial（dev 四组合级）** | en/zh 标签与 appliedLanguage 有证据；错误弹窗、保存语言后真实重启未执行 |
| 离线·搬迁 | **partial（离线重建级）** | `--offline --node-archive` 重建 exit 0 + 两 stage 逐字节一致 + `--verify-install` 通过；发布 ZIP/搬迁/PATH 隔离（P5 探针实跑）not-executed（无 pwsh/MSVC，不触发 dispatch） |
| 依赖/许可 | **passed（打包测试级）** | 25/25 打包测试 + receipt/notices（121 包 license 分布）+ verify-install；全文件 hash 链由 prepare/verify/install 三级覆盖 |
| 回归 | **partial（本 track 车道级）** | backend 2/2、schema 1/1、四组合全绿、Node 69/69、C++ 49/49 + limits 3/3、打包 25/25 有证据；方案第 9 节该行的"外部 Pi bridge surface/no-drift/wait/cancel 测试"子项未在本 track 执行（桥接只读，OUT_OF_SCOPE O1）→ 行结论如实降为 partial |

## default-flip 判定

**`default-flip: not-executed`** — 方案第 10 节双条件（Windows 证据 + P4 `accepted`）均不满足：Windows 实跑 not-executed（无 pwsh/MSVC；dispatch 不触发），真实云端 P4 not-executed（凭据九变量全 UNSET）。默认保持 Native：`agent_copilot_dock_widget.cpp:351` 未改，`agent_backend::` 2/2 证实双向可达。

## OUT_OF_SCOPE

| # | 发现 | 证据 | 级别/去向 |
| --- | --- | --- | --- |
| O1 | 桥接侧 `pi/package.json` devDependency 仍钉 `@earendil-works/pi-coding-agent@1.10.0`（产品运行时 1.11.0）——桥接为外部 Pi 扩展（ADR 0122），与产品运行时解耦，`pi/` 在本 track 只读 | `pi/package.json`；GOAL Read-only 列表 | P3（升级其 devDependency 属桥接维护 track） |
| O2 | `ctest -N` 列表对若干未构建目标打印 `Could not find executable …_NOT_BUILT`（如 `test_band_math_parser_limits_NOT_BUILT`、`test_r31_t02_core_NOT_BUILT`）——pre-existing 注册噪声，与本 track 无关 | `ctest -N` 输出 | P3（不影响 -R 选择性运行） |
| O3 | 03 track EVIDENCE 的 O1 行号锚点 `ps1:288` 在当前 worktree 实测为 `:298`（其 PR 后 `tests/CMakeLists.txt` 等改动使行号漂移）；本 track BASELINE §5 已按实测记录 | 子代理 #1 审计 | 记录（不改前序 track 文件） |
| O4 | 03 track 遗留的 Windows dispatch 作业（`platform-tests-optin.yml`）仍是 dispatch-only 且本 track 未触发——`.ps1` 脚本侧缺陷已修复，作业"pass-ready（脚本侧）"，Windows 证据仍需人工 dispatch | GOAL No CI 硬规则 | 如实声明（PR_BODY 未完成项） |

## 脱敏断言

- gate 7 脱敏扫描（原样命令见 Completion gate 表）：终态唯一命中为该检查命令自身所在行（GOAL "检查命令自身除外" 约定）；其余全部证据文件与 P4 报告 0 命中。
- P4 报告只含断言布尔/计数/usage；本地服务 origin 为 127.0.0.1 随机端口且不入证据文件；四组合截图为 dev harness 合成模型标签（未遮蔽的原始截图仅本地留存，PR 不含 build-logs）。

## 预算计量

| Phase | 结束时间 | 工具调用（约） | 备注 |
| --- | --- | --- | --- |
| 0 | 2026-12-24 03:15 | ~40 | 基线审计 + 子代理 #1 + 规划落盘 |
| 1（WP A） | 2026-12-24 03:35 | ~35 | lock/补丁/锁重生成/两轮 prepare/Node 套件 |
| 2（WP B） | 2026-12-24 03:55 | ~20 | red/green + lifecycle + 研究记录 |
| 3（WP C） | 2026-12-24 04:05 | ~12 | .ps1 四修复 + SelfTest + schema 锁 |
| 4（WP D） | 2026-12-24 04:45 | ~30 | #2847 实现 + limits 测试 + 准入表移动 + C++ 构建/ctest |
| 5（WP E） | 2026-12-24 05:10 | ~25 | 三阶段/四组合/P4 双模式/矩阵/台账 |
| 6–7 | 待 | — | 复核 + rebase + PR |

## Completion gate 检查

| Gate | 命令 / 检查 | 结果 |
| --- | --- | --- |
| 1 | `rg -n '1\.10\.0' pi/product-runtime/*.mjs src/agent/runtime/pi_process.cpp cmake/PiRecipe.cmake` → 0 命中；`rg -n '1\.11\.0' pi/product-runtime/version.mjs src/agent/runtime/pi_process.cpp` → 3 命中 | **通过** |
| 2 | `python3 -I -B scripts/prepare_pi_runtime.py --destination build-managed/pi-sdk-offline-check --cache-dir build-managed/pi-cache --offline --node-archive build-managed/pi-cache/node-v24.22.3-linux-x64.tar.gz` → exit 0；`SICNU_TEST_PI_NODE_MODULES=… node --test pi/product-runtime/test/auth-context.test.mjs` → exit 0 | **通过** |
| 3 | `rg -n 'dispose' pi/product-runtime/test/*.test.mjs` → ≥1；`node --test --test-concurrency=1 …`（staged node）→ **69/69，0 fail 0 skip** | **通过** |
| 4 | `QT_QPA_PLATFORM=offscreen ctest -R 'pi_process::|pi_conversation::|test_pi_p5_probe_schema|python_gui::' -j1`（GOAL 字面正则按本仓注册名适配，D20）→ **49/49 + python_gui 1/1**；`python -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py' -v` → **25/25 OK** | **通过** |
| 5 | pwsh 不存在 → 静态断言脚本 exit 0（`verified-on: static`）；`rg -n 'SICNU_TEST_REQUIRE_PI' scripts/pi_p5_release_probe.ps1` → 3 命中 | **通过** |
| 6 | `ctest -R test_native_conversation_runtime_limits -j1` → **3/3**（超限 typed 错误、总时长到期终止、合法长响应不截断；终验复跑落盘 `build-logs/ctest-native-limits.log`，与 schema 合计 4/4） | **通过** |
| 7 | `python3 -I -B scripts/pi_p4_acceptance.py --language en --runs 1` → exit 0、report `pi_version == 1.11.0`；脱敏 `rg -n -i 'sk-\|api[_-]?key\|Bearer ' EVIDENCE.md build-logs/pi-p4-real/` → 唯一命中为命令自身行 | **通过** |
| 8 | Windows 证据 + P4 accepted 双条件不满足 → `default-flip: not-executed`（原因见上节） | **通过（如实）** |
| 9 | PR_BODY 顶部声明"未使用 CI"；`git diff --name-only origin/master -- .github` → 空；`test -s docs/research/2026-12-23-pi-1-11-upstream.md` → exit 0 | **通过** |
| 10 | 三份独立审查写入 REVIEW_LOG.md（#1 基线 / #2 对抗 / #3 Standards 均已登记）；`grep -cE '\| P0 \|\|\| P1 \|.*open' REVIEW_LOG.md` → 0（全部 P0/P1 空、P2 1 fixed 1 justified、P3 8 fixed 余 noted/justified） | **通过** |
| 11 | GOAL 不可判定词扫描 → 0 命中 | **通过** |

## 存在性断言（runbook 第 5 步，2026-12-24 执行）

1. 技能引用存在性（goal-template 两命令之第一）：对 GOAL.md / docs/agents/*.md / .agents/AGENTS.md / CLAUDE.md 提取 `.agents/skills/[a-z-]+/SKILL.md` 全集逐一 `test -e` → **输出 0 行 MISSING**。
2. 文档/规划路径存在性（第二命令）：提取 `docs/agents/*.md` / `review/*.{md,csv}` / `.planning/*/[A-Z_]*.md` 全集逐一 `test -e` → **输出 0 行 MISSING**。

附加：`git diff --name-only origin/master -- .github` → 无输出（gate 9 ✓）；`test -s docs/research/2026-12-23-pi-1-11-upstream.md` → exit 0（gate 9 ✓）。
