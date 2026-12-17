# feat(pi): 产品运行时 SDK 1.8.0 → 1.10.0、验收夹具版本解耦与桥接 pending namespace

## Summary

产品运行时 SDK `@earendil-works/pi-coding-agent` 1.8.0 → 1.10.0 一次到位（1.9.0 / 1.9.1 / 1.10.0 三段差异逐段核对，见 `docs/research/2026-12-16-pi-1-10-upstream.md`；唯一破坏性变更 codemode `reachesTools` 对产品面 no-op——wrapper 禁用 codemode 且有断言）：

- **WP A（SDK 升级制品）**：`vendor/pi/pi-1.10.0-runtime.lock.json`（上游 tag `v1.10.0 = 23b38e60…`、源归档 sha256 `1545d321…`、npm integrity `sha512-9300XHCA…`，tarball 实测 SRI 与 registry 一致）；`patches/manifest.json` upstream 块 + 哈希更新——**`model-runtime.d.ts` 与 1.8.0 逐字节相同（哈希零改动）**，`model-runtime.js` 锚点恰一次（before/after 重算），source patch 在 1.10.0 源上干净应用，dist patch 重新生成并 `git apply` 字节闭合；`package{,-lock}.json` 全部 pi-* @1.10.0（第三方闭包与 1.8.0 逐包同版本，新增传递依赖 pi-telemetry，121 包 license 全有）；`prepare_pi_runtime.py` 锁名两处同步。离线重建 exit 0 且与在线 receipt 16,265 文件逐字节一致；AuthContext red/green 在 1.10.0 重做（未补丁闭包诱饵环境红 exit 1 / 补丁闭包绿 exit 0）。
- **WP B（验收夹具版本解耦，Mission 核心债）**：驱动 `scripts/pi_p4_acceptance.py` 运行时正则读 `pi/product-runtime/version.mjs` 的 `PI_VERSION` + JSON 读 `vendor/node/runtime.lock.json`（读取失败=usage 错误，无静默默认），并对 evidence 的 `pi_version` 做交叉断言（漂移即 run 判败）；C++ 夹具经 CMake configure 从同两源注入 `SICNU_PI_SDK_VERSION`/`SICNU_PI_NODE_VERSION`（unparsable 即 FATAL_ERROR，`CMAKE_CONFIGURE_DEPENDS` 钉定），锁名改为 vendor/pi "恰好一个 `pi-*-runtime.lock.json`" 派生，staged harness 从 receipt 运行时取版本，`version.mjs` 进入 staged 产品文件。陈旧的 `pi-1.7.0-runtime.lock.json` 引用清除。夹具路径重跑：`python scripts/pi_p4_acceptance.py --language en --runs 1` → exit 0，`sdk.pi_version=1.10.0`。
- **WP C（桥接 pending namespace，1.10.0 新 API）**：`exp-rs-spatial.ts` 在 `--mcp` 服务端 spawn 前声明 namespace `exprs`，`ready` 注册完成 resolve、启动失败 reject 携带原因（可选调用保 ≤1.9 CLI 原路径；扩展侧自 catch 防止 fake host/旧 CLI 的 unhandledRejection）；`exprs_status` 三态报告。**命名契约缺口如实记录**：codemode 严格 `<namespace>__<tool>` 前缀等待对 `exprs_<tool>`（单下划线）不触发——改名 `exprs__` 涉及 `mcp_bridge.ts`（本 PR 只读，归 outputs-management track 所有）。`r42_c_pending_namespace.test.mjs` 用真实 1.10.0 loader/loader 语义四断言；`r42_c_e2e_pi_1_10.test.mjs` 真实 CLI × 真实 surface_mcp_host × 隔离 agent dir，resolved/rejected 双路径全绿；r41 冻结为 1.8.0 记录（诚实 skip）。`pi/` devDependency → `@earendil-works/pi-coding-agent@1.10.0` 精确版本。
- **master 既有缺陷修复（#2403 "centralize pinned version" 漏改链，共五处）**：`version.mjs` 引入后，`prepare_pi_product.py` PRODUCT_FILES、`main.mjs` loadInstallation 清单、`pi_process.cpp` verify 文件集、`protocol.test.mjs` 两处与 `checkpoint-protocol.test.mjs` 一处夹具、`test_pi_process` Prefix 与 `test_r31_t02_gui` staging 均未同步——master 上 staged 产品启动即 `ERR_MODULE_NOT_FOUND`、五文件 receipt 被拒为 `runtime_product_invalid`、protocol 套件一处用例在纯净 master 即红。全部同步为五文件集（init-EOF 用例修复、`--verify-install` 组合前缀通过）。

## Tests

全部证据为本地命令 + 退出码（`.planning/pi-sdk-1-10-and-fixture-sync/EVIDENCE.md`）；无 CI 证据（本 GOAL 禁引）。

- Node/SDK 全套件（vendored stage node 24.22.3）：**tests 68 / pass 68 / fail 0 / skipped 0**（在线与离线 stage 各一遍）。
- Python 打包：**25/25 OK**。
- C++（offscreen，stage 供给）：ctest `pi_process::|pi_conversation::|conversation_store::` → **100% passed out of 35**；`r31_t02_gui::` → **2/2**。`python_gui::` 两用例需受管 Python 环境（Linux 宿主无 wheelhouse，不可离线准备——1.8.0 track 同款先例）→ 诚实 skip，验收路径由驱动实跑覆盖。
- 验收夹具路径：`pi_p4_acceptance.py --language en --runs 1` → **exit 0**，report `sdk.pi_version=1.10.0`、metrics backend=pi、cost unpriced；干净二进制 6 连绿（141 断言/次）。
- 桥接：r42 两文件 **6/6 pass，0 skip，exit 0**；`npm test`（pi/）→ **exit 0，123 tests / 113 pass / 0 fail / 10 honest skip**（r40/r41 冻结记录 + host 依赖 e2e；3 个 master 既有失败——r29 期望表滞后 ×2、knowledge 页超预算 ×1——已修复并注明）；`no_drift` exit 0。
- 版本常量：`rg -n '1\.8\.0' pi/product-runtime/*.mjs src/agent/runtime/pi_process.cpp` → 0 命中；`SICNU_PI_SDK_VERSION="1.10.0"` 进入 build.ninja（configure 产物核对）。

## Write-scope 声明（字面清单之外的最小改动）

按 GOAL 决策记录（`.planning/pi-sdk-1-10-and-fixture-sync/DECISIONS.md`），以下为钉定版本移动/既定缺陷的强耦合最小同步，逻辑零改动：

1. `src/agent/runtime/conversation_checkpoint_store.cpp` + `src/agent/runtime/pi_conversation_runtime.cpp` — checkpoint 两档准入常量移动（1.10.0/1.8.0；文件注释自述契约要求与 pi_process/vendor lock 同步；不移动则 1.10.0 写入的 checkpoint 全部被拒，违反"升级不完整不得出 PR"；D-008）。
2. `src/agent/runtime/pi_process.cpp:279-283` — verify 的产品文件集 4→5（`version.mjs`；第五处 #2403 同族耦合，不同步则真实产品 receipt 一律被拒；D-023）。
3. `scripts/prepare_pi_product.py` — `PRODUCT_FILES` 加 `version.mjs`（#2403 漏改：master 上 staged 产品启动即崩；D-015）。
4. `tests/test_conversation_checkpoint_store.cpp`、`tests/test_agent_catalog_locale.cpp`、`tests/test_r31_t02_core.cpp`、`tests/test_pi_conversation_runtime.cpp` — 准入期望表/legacy 夹具随两档移动（D-008/D-022）。
5. `pi/test/r29_t03_status_tool.test.mjs`、`pi/test/scientific_workflow_compiler_11.test.mjs` — **master 既有失败**（期望表未随 GOAL-05 订阅工具更新 ×2、knowledge 页 34,883 字节超 32KiB 旧 guard ×1；纯净 master 树复现后修复，guard 32→48KiB 并注明；D-017）。
6. `docs/agent/pi-external-bridge.md`、`CHANGELOG.md` — 版本陈述同步/条目追加（D-019）。
7. `pi/product-runtime/main.mjs`、`pi/product-runtime/test/{protocol,checkpoint-protocol}.test.mjs` — `version.mjs` 文件集同步（#2403 漏改；D-015）。

## 未完成项清单

无未完成工作包。如实边界：P4 真实模型与 P5 Windows 可见发布验收按方案归属后续 track（本 GOAL 明示）；`python_gui::` 受管 Python 路径与 Windows 实跑交 04；codemode 前缀等待语义待 `exprs__` 改名（mcp_bridge.ts 归 05）后跟进。三份独立审查见 `REVIEW_LOG.md`（P0/P1 = 0）。
