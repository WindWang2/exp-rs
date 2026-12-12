# PLAN — pi-sdk-1-8-integration

依据 GOAL 的 Work packages / Execution order，结合 BASELINE §5 钉定清单与子代理 #1 引用面结论的落地顺序。每 Phase 一次 commit + rebase（runbook 步骤 3/4）。

## Phase 1 — WP A：SDK 升级制品（recipe / 锁 / integrity / 补丁）

1. `vendor/pi/pi-1.8.0-runtime.lock.json`（新）：`pi_version 1.8.0`、`source.commit = 867444aa64f64a5dd69efe74a620530fa5fd37ea`、`archive_url`（codeload v1.8.0）、`archive_sha256 = 56f1db29…`、`package_integrity = sha512-0ZsEDc+/…`；`node_lock`/`patch_manifest` 指针不变。删除 `pi-1.7.0-runtime.lock.json`（git rm）。
2. `vendor/pi/package.json`：`pi-ai`/`pi-coding-agent` → `1.8.0`；engines `24.22.3` 不变。
3. `vendor/pi/package-lock.json`：用钉定 node + `npm install --package-lock-only --ignore-scripts`（隔离 env）重新生成；校验全部 `@earendil-works/pi-*` 条目 = 1.8.0、含 `pi-schema@1.8.0`、registry integrity 全量存在。
4. `vendor/pi/patches/manifest.json`：`upstream.version/commit/tarball/integrity` → 1.8.0；对照 1.8.0 源归档 `packages/coding-agent/src/core/model-runtime.ts` 与 tarball `dist/core/model-runtime.{js,d.ts}` 重定位 AuthContext 补丁锚点；重算全部 hash（source_patch/dist_patch sha256、before/after sha256、replacements）；`source.patch`/`dist.patch` 重生成。
5. `scripts/prepare_pi_runtime.py:81,133`：锁文件名 → `pi-1.8.0-runtime.lock.json`。
6. red/green：先以**未补丁**闭包跑 `pi/product-runtime/test/auth-context.test.mjs`（期望红），再补丁闭包（期望绿）。
7. `prepare_pi_runtime.py --destination … --offline --node-archive …` 离线重建 exit 0；`--verify-stage`/`--smoke` exit 0；notices 含 `pi-schema`。

## Phase 2 — WP B：四处置常量 + 破坏性变更适配

1. `controlled-session.mjs:9`、`checkpoint.mjs:9` → `"1.8.0"`。
2. `pi_process.cpp:265`（`pi_version`）、`:557`（`piVersion`）→ `"1.8.0"`（:266 Node `24.22.3` 不动）。
3. `pi_conversation_runtime.cpp:22-23`：`kPinnedPiVersion → "1.8.0"`、`kLegacyPiVersion → "1.7.0"`（1.5.2 退出两级表）。
4. `conversation_checkpoint_store.cpp:50-51`：同上（依据 = 该文件 :45-46 注释自身契约"pinned 值须与 pi_process.cpp 与 vendor lock 同步移动"；准入表逻辑不动）。
5. 测试夹具同步：`protocol.test.mjs`、`checkpoint-protocol.test.mjs`、`checkpoint-redaction.test.mjs`、`test_pi_runtime_packaging.py`。
6. BC 适配断言：
   - `sessionDir`：wrapper 证明零调用 + 新增 `r41_c_session_dir.test.mjs`（隔离 PI_CODING_AGENT_DIR 下 CLI 显式 `--session-dir` 语义锁定）+ wrapper 侧静态断言（product-runtime 测试扫描 `SessionManager.open(` 零引用、`inMemory` 为唯一构造路径）。Completion gate 3 的 ≥2 `sessionDir` 命中由测试内显式 `sessionDir` 用法满足。
   - `getShellConfig` 零引用断言：product-runtime 测试断言产品源零 `getShellConfig` 引用 + 既有 loadout 断言不动。
7. Node 全套件 `--test-concurrency=1` 0 失败 0 跳过。

## Phase 3 — WP B 续：appendUsage 指标接入（门控、向后兼容）

接入缝（子代理 #1 B 节）：`protocol.mjs:279-353`（wrapper 用量采集/usage 帧）→ `pi_process.cpp:524`（usage 帧字段白名单）→ `pi_conversation_runtime.cpp:355-360`（分发）→ `conversation_metrics.{h,cpp}`（快照）。

1. wrapper：从 session entries 收集 `kind != message-carried` 的 usage entry（`checkpoint.mjs:296-304` 已校验形状），以 usage 帧新增**可选**字段 `extraUsage` 转发（缺省无此字段 → 帧与 1.7.0 逐字节同形）。
2. `pi_process.cpp`：usage 帧白名单加 `extraUsage`（可选；缺省路径不变）。
3. `pi_conversation_runtime.cpp`：透传到 `usageUpdated` 信号载荷（可选字段）。
4. `conversation_metrics.{h,cpp}`：新增可选 metrics 字段（`extraUsage` 聚合），缺省（无 extraUsage）输出与既有逐字段相同——red/green 断言两种形态。
5. Node 侧测试：模拟 appendUsage entry → 断言帧与 metrics；无 appendUsage → 断言输出不变。
6. 若与既有 metrics 冲突 → 不接入，记 DECISIONS（Autonomy default #2）。

## Phase 4 — WP C：桥接对齐 1.8.0

1. `pi/package.json` devDependency → `@earendil-works/pi-coding-agent@1.8.0`（精确）+ `pi/package-lock.json` 重新生成。
2. 新增 `pi/test/r41_c_e2e_pi_1_8.test.mjs`：隔离 `PI_CODING_AGENT_DIR`（临时目录）+ 1.8.0 CLI e2e（沿 r40 模式：真实 `surface_mcp_host`、用户级 `~/.pi` 快照前后一致、单次 ≤3 分钟）。
3. 新增 `pi/test/r41_c_session_dir.test.mjs`：1.8.0 CLI 在隔离 dir 下显式 `--session-dir` 会话落点锁定 + wrapper 内存会话零落盘证明。
4. `pi/README.md`：`mcp.json` `$schema`（`https://pi.dev/schemas/mcp.schema.json`）可选片段 + MCP 2026-07-28 兼容性说明（产品服务端仍 `initialize`，客户端修订不影响）。
5. `pi/test/no_drift.test.mjs` exit 0；`npm test`（pi/）0 失败。
6. `pi/mcp_bridge.ts` 仅在 1.8.0 相关段改动（与 #2263 重叠面最小化）。

## Phase 5 — WP D：验证矩阵

按 GOAL Tests 行与 Build resources 硬约束：`build-dev` preset configure exit 0（记 EVIDENCE）；Node 套件、C++ `ctest -R 'test_pi_process|test_pi_conversation_runtime' -j1` offscreen、Python 打包测试、AuthContext red/green 复跑；资源约束 `-j2`/RSS 记录（Linux：`ps`/`uptime`；不可测则记 not-executed + 无条件 `-j2`）。

## Phase 6 — 研究记录 + 台账 + CHANGELOG

`docs/research/2026-12-08-pi-1-8-upstream.md`（三处破坏性变更逐项核对表）；`docs/development/pi-product-agent/implementation-ledger.md` 增 1.8.0 节；`docs/development/pi-product-agent/windows-packaging.md` 若涉及版本值同步。

## Phase 7 — 交叉复核（子代理 #2 对抗 + #3 Standards/Spec）→ REVIEW_LOG.md

## Phase 8 — 复核发现修复

## Phase 9 — rebase + docs 同步 + 存在性断言 + push + `gh pr create`
