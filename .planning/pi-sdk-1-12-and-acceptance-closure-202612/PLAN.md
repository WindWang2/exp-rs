# PLAN — pi-sdk-1-12-and-acceptance-closure-202612

预算 300,000,000 tokens；阶段分配见 GOAL。每阶段结束把 `时间戳 / 工具调用次数 / 触及文件数` 记入 EVIDENCE.md 预算节。

## Phase 1 — WP A：SDK 升级 1.12.0

1. 上游制品入研究缓存（已完成于 Phase 0）：tarball integrity MATCH、tag commit `145f6b3a…`、源归档 sha256、补丁面（dist/source 逐字节不变）。
2. `vendor/pi/pi-1.12.0-runtime.lock.json`（新）：由 1.11.0 lock 派生，更新 `pi_version`、`source.commit/archive_url/archive_sha256`、`package_integrity`。
3. `vendor/pi/package.json` dependencies `@earendil-works/pi-coding-agent` → `1.12.0`；`npm install --package-lock-only --ignore-scripts`（或等价）重生成 `vendor/pi/package-lock.json`；核对闭包：semver 7.8.6、pi-* 全 1.12.0、逐包 registry integrity。
4. `vendor/pi/patches/manifest.json`：仅 `upstream` 块四字段更新；两 patch 文件与全部 before/after/source/patched sha256 逐一核对（Phase 0 已证 dist/source 文件字节不变 → 哈希不变）。
5. 版本同步：`pi/product-runtime/version.mjs` → 1.12.0；`src/agent/runtime/pi_process.cpp` :265 收据 + :567 握手 → 1.12.0；`scripts/prepare_pi_runtime.py` :81/:133 锁名 → pi-1.12.0；`cmake/PiRecipe.cmake` :33 锁名 → pi-1.12.0；`pi/package.json` devDep → 1.12.0。
6. verify 文件集核对：`pi_process.cpp` verify() 走三根 + receipt；`prepare_pi_product.py` PRODUCT_FILES 与 `main.mjs` loadInstallation() expected 清单是否已含 version.mjs（1.10 track 已修，核对即可，不预期改动）。
7. stage 预热：`prepare_pi_runtime.py --destination build-managed/pi-sdk --cache-dir build-managed/pi-cache`（≤15 min，失败重试一次）；`--offline --node-archive` 离线重建 exit 0 + 两 stage 逐字节一致；notices（third-party-packages.json）随闭包重算。
8. AuthContext red/green 在 1.12.0 重做：红 = 未补丁夹具（stage 副本 + 从 npm tarball 还原两文件，before_sha256 核对）→ 期望非 0；绿 = 补丁 stage → exit 0。
9. 桥接测试对端同步：`pi/package.json` devDep 1.12.0 + lock 同步；新 `pi/test/r46_c_e2e_pi_1_12.test.mjs`（隔离 agent dir + 真实 `surface_mcp_host` e2e，照 r41/r42 先例）；旧版本 e2e 冻结记录沿用先例。
10. Node 套件（staged node）：`node --test --test-concurrency=1 pi/product-runtime/test/*.test.mjs` → 0 失败 0 跳过；测试夹具若钉版本字面量改为从 `PI_VERSION` 派生（1.11 track D13 已收口，预期零改动，异常时按需修）。
11. 研究记录 `docs/research/2026-12-26-pi-1-12-upstream.md`（照 2026-12-23-pi-1-11 先例）。
12. Python 打包测试 `unittest discover -p 'test_pi_*packaging.py'`（锁重生成后必须全绿——archive_sha256 钉值若在测试夹具中需同步）。

## Phase 2 — WP B：验收前置探测（--preflight + 矩阵 JSON）

TDD：先写 `tests/test_pi_p4_preflight.py`（unittest），再实现。

1. `scripts/pi_p4_acceptance.py` 新增 `--preflight` 子命令模式：
   - 逐行列出矩阵各行的前置清单：变量名（`_TEST_ENV_NAMES` 九个）、工具（node/pwsh/python3/node staged）、stage（pi-sdk/pi-product/python-runtime，按 `find_managed_stages` 与 `prepare_managed_env.sh` 布局探测）、二进制（test_python_agent_gui_delivery）。
   - 每个缺失前置给补齐命令（如 `bash scripts/ci/prepare_managed_env.sh`、设置哪个变量）。
   - `--json` 输出矩阵结论 JSON → `build-logs/pi-acceptance/matrix.json`，schema `sicnu.pi-acceptance/1`：`{schema, generated_utc, rows: [{row, verdict ∈ {passed,partial,not-executed}, evidence_level, missing:[{kind,name,remedy}]}]}`。
   - 退出码恒 0（无论前置是否满足）。
   - 脱敏：只输出变量名存在布尔，不输出值；复用 REDACTIONS 模式。
   - 不得把"变量已设置但无效"报为满足——存在性探测明确标注 `presence_only` 语义。
2. 自测 `tests/test_pi_p4_preflight.py`：注入受控 env（monkeypatch os.environ）验证 SET/UNSET 判定、JSON schema 键集、退出码 0、脱敏（输出不含变量值）。
3. `python -I -B -m unittest tests/test_pi_p4_preflight.py -v` → OK。

## Phase 3 — WP C：Linux 探针补齐

TDD：先写失败断言（对 .sh 静态检查新步骤存在 + 新 harness 注册），再实现。

1. 新 harness `tests/test_pi_p5_visible_rows.cpp`（写范围 `tests/test_pi_*`；注册进 `tests/CMakeLists.txt` —— 注册行属新增测试文件的必要伴随改动，记 DECISIONS）：
   - 双 phase（env 选择）：`SICNU_PI_P5_VISIBLE_PHASE=deliver|reopen`；`SICNU_PI_P5_VISIBLE_PROJECT=<path>`；`SICNU_PI_P5_VISIBLE_EVIDENCE=<dir>`。
   - deliver phase（en/zh × GENERATE）：真实交付（fourway 同款 loopback SSE fixture + 审批点击 + 完成等待，Pi 后端 + staged prefix）→
     a. 任务标题：Task Center 任务行标题本地化断言（en/zh 各自非空且 zh≠en）+ 截图 `visible-<lang>-task-titles.png`；
     b. 结果卡点击上图：按 main_window_docks.cpp:1025-1035 同一接线（displayAsset(id,true)），点击 `agentShowResult` → 断言画布层/范围变化 + 截图 `visible-<lang>-show-on-map.png`；
     c. 错误弹窗：破坏输出文件后再次点击 → displayAsset 失败 → QMessageBox::warning（模态 + QTimer 抓图关闭）→ 断言标题本地化 + 截图 `visible-<lang>-error-dialog.png`；
     d. 保存工程（ProjectContext::openWorkspaceStore）+ 写 asset 清单文件供 reopen phase。
   - reopen phase（新进程）：读工程 + workspace store → 断言结果资产在册且 GDAL 可读 → displayAsset 再次成功 + 截图 `visible-<lang>-reopened.png`。
2. `scripts/pi_p5_release_probe.sh`：交付段新增 visible-rows 步（fourway 之后）：两次进程 deliver(en/zh) + 两次 reopen(en/zh)；精确截图清单强制（fourway 四图 + visible 四图，缺图/多图 fail）；ROW_RESULT/ROW_BILINGUAL 按子项实况重判——不再因"无步骤"而 partial；仍不满足的子项在行文本中逐项列出；Windows-only 子步（本 track 无）标 `not-executed-on-this-host` 语义保留。
3. `scripts/pi_p5_release_probe.ps1`：仅报告字段与 .sh 对齐（acceptance_rows 同键集 + 新步骤键），保持 schema `sicnu.pi-p5-report/1` 兼容——检查 `tests/test_pi_p5_probe_schema.cpp` 的静态锁并同步扩展。
4. `tests/test_pi_p5_probe_schema.cpp`：扩展 SECTION 锁定新字段/步骤键与 fail-closed 不变量。
5. 本机实跑：`.build/linux-dev` 构建新 harness + 探针全链路（`--skip-build` 复用同一次 release 构建）。发布构建只执行一次（硬规则）。

## Phase 4 — WP D：验收手册

1. `docs/development/pi-product-agent/acceptance-runbook.md`（新）：矩阵 11 行 × 每行的 {前置、命令、判读、证据落点、当前结论}；任意新宿主重跑步骤（stage 准备 → 构建 → 各行驱动）；preflight/矩阵 JSON 用法。
2. `implementation-ledger.md`：新 2026-12-26 节（1.12.0 升级 + 矩阵补齐实况）。
3. `model-validation.md` / `windows-packaging.md`：1.12.0 重跑与探针可见行补齐的边界更新。

## Phase 5 — WP E：验证（gate 全量）

GOAL Completion gate 1–12 逐条本地执行，输出入 EVIDENCE.md。含：AuthContext red/green、Node 套件、r46 e2e、no_drift、P4 fixture + local-service、dev 四组合、C++ ctest battery、Python 打包、探针实跑、脱敏扫描、存在性断言。

Phase 5 终态回填清单（防漏）：
1. `scripts/pi_p4_acceptance.py::preflight_rows` 的记录结论/证据级别与 Phase 5 实跑结果一致化（result_ui/bilingual 若探针 passed → 行 verdict 改 passed；offline_relocation 维持 partial + Windows not-executed 子句）。
2. 重跑 `--preflight --json` 生成终态 matrix.json。
3. 台账新节"本地验证"段落数值落定。
4. EVIDENCE 矩阵逐行表 + P4-REAL 节 + default-flip + 脱敏断言 + 预算计量 + Completion gate 表。

## Phase 6 — 交叉复核

三只读子代理（各一职责、不再派生）：
- #1 基线审计：独立核对 1.12.0 差异表、矩阵现状表、探针缺口分析。
- #2 对抗审查：供应链闭合（integrity/SRI/patch hash/semver 7.8.6）、脱敏（报告/日志/截图）、preflight 误报面（变量设置但无效）、探针空过面（四图清单/REQUIRE_PI）、截图用户目录泄漏。
- #3 Standards/Spec：AGENTS.md 四准则 + 方案第 9 节逐行 + Completion gate 逐条。
子代理失败/返回空 → 主代理内联补审并记 EVIDENCE.md。

## Phase 7 — 修复 + Rebase + PR

复核发现修复 → 每 WP commit 后 rebase origin/master（冲突加载 resolving-merge-conflicts）→ 存在性断言 → `local-gate.sh --fast` → push → `gh pr create`（不合并、不读检查状态）。
