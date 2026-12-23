# PLAN — pi-sdk-1-11-and-probe-readiness-202612

## 工作包 → 文件映射

| WP | 触碰文件（全部在 GOAL 写范围内） | 验证 |
| --- | --- | --- |
| A SDK 升级 | `vendor/pi/pi-1.11.0-runtime.lock.json`（新；删 1.10.0 锁）、`vendor/pi/patches/manifest.json`（upstream 块 + 全部 hash）、`vendor/pi/patches/0001-*.source.patch`、`vendor/pi/patches/0001-*.dist.patch`、`vendor/pi/package.json`、`vendor/pi/package-lock.json`（重生成）、`scripts/prepare_pi_runtime.py:81,133`、`src/agent/runtime/pi_process.cpp:265,561`、`cmake/PiRecipe.cmake:24`、`tests/test_pi_runtime_packaging.py:26,29`、`pi/product-runtime/version.mjs` | `prepare_pi_runtime.py --destination … --offline --node-archive …` exit 0；`prepare_pi_product.py --verify-install`；Node 套件 |
| B 新 API | `pi/product-runtime/test/model-runtime-lifecycle.test.mjs`（新）、`pi/product-runtime/test/auth-context.test.mjs`（既有，重验证）、`pi/product-runtime/controlled-session.mjs`（仅当 1.11.0 行为变化需要）、`docs/research/2026-12-23-pi-1-11-upstream.md`（新） | `node --test --test-concurrency=1 pi/product-runtime/test/*.test.mjs` 0 fail 0 skip |
| C 探针修复 | `scripts/pi_p5_release_probe.ps1`（O1/O2/O3/O4 + `-SelfTest`）、`scripts/pi_p5_release_probe.sh`（仅 schema 对齐，若涉及）、`tests/test_pi_p5_probe_schema.cpp`（若 schema 断言需同步） | `-SelfTest` 静态断言 exit 0；`ctest -R test_pi_p5_probe_schema` |
| D #2847 | `src/agent/runtime/native_conversation_runtime.{h,cpp}`（聚合上限 + 总时长）、`tests/test_native_conversation_runtime_limits.cpp`（新）、`tests/CMakeLists.txt`（注册块） | `ctest -R test_native_conversation_runtime_limits -j1` 100% |
| E 矩阵与台账 | `docs/development/pi-product-agent/{implementation-ledger,model-validation,windows-packaging}.md`、`.planning/.../EVIDENCE.md`（矩阵逐行） | P4 夹具 exit 0 且 `pi_version==1.11.0`；dev 四组合 |
| 交叉复核 | 只读子代理 #2/#3（#1 已用于 Phase 0） | REVIEW_LOG.md |

## 顺序

Phase 0（commit 1：.gitignore + GOAL + BASELINE + DECISIONS + PLAN + EVIDENCE 骨架）→ Phase 1 WP A → Phase 2 WP B → Phase 3 WP C → Phase 4 WP D → Phase 5 WP E → Phase 6 复核 → Phase 7 rebase + PR。

每个 WP 后：commit + `git fetch origin && git rebase origin/master`（runbook 3/4 步）。

## 关键实现要点

- **WP A**：lock 字段沿用 `sicnu.pi-runtime-lock/1` schema；`package_integrity` 用 npm dist.integrity；`validate_npm_lock` 要求所有 `@earendil-works/pi-*` 闭包版本一致为 `pi_version`；`apply_patches` 要求 `before` 恰好一次命中（已验证 7/7）；notices（third-party-packages.json）随 prepare 重算。
- **WP C**：O1 = 在 delivery 前用 `$TestBuildDir\test_python_agent_mvp.exe` 以 `.sh:373-386` 等价 env 集 prepare managed-env（Windows 上 RUNTIME_OUTPUT_DIRECTORY 位置需实测确认）；O2 = filter 改 `'Approved Python GUI calls deliver*'`；O4 = driverEnv 设 `SICNU_TEST_REQUIRE_PI='1'` + 四图精确集合 fail-closed；O3 = platform 按 `$IsWindows/$IsLinux/$IsMacOS` 取值；`-SelfTest` 开关执行三断言后 exit 0/1。
- **WP D**：聚合上限在 token lambda 内以 UTF-8 字节数累加判断（QByteArray 尺寸），16 MiB 超限 → 终止 reply、`finishRun(false, tr(...))` typed 文案；总时长 `QElapsedTimer` 自请求开始计 10 min，到期同路径终止；`SICNU_LLM_*` env 不新增（YAGNI）。测试用 loopback SSE 夹具发小行流（合法长响应不截断）与超限流。
