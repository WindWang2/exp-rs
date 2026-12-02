# BASELINE — pi-p4-p5-acceptance-default

记录时间：2026-12-03（worktree `../exp-rs-pi-p4-p5-acceptance-default`，分支 `zcode/pi-p4-p5-acceptance-default`）。

## 1. master 状态

- `git fetch origin --prune` 完成；`origin/master` = `c728cf9a8026d3f03070a6b755652cbc1a4e591e`（与 GOAL 基线一致）。
- `git log --oneline c728cf9a..origin/master` 输出为空（0 个新提交）。全文粘贴：

```text
（空输出）
```

## 2. 03（pi-sdk-1-7-integration）状态

- `rg -n '1\.7\.0' src/agent/runtime/pi_process.cpp` → exit 1（0 命中）。`src/agent/runtime/pi_process.cpp:250-251` 仍锚定 `pi_version "1.5.2"`、`node_version "24.22.3"`。
- `origin/zcode/pi-sdk-1-7-integration` 不存在于远端（`git rev-parse --verify` 失败）。该分支仅存在于本地（worktree `../exp-rs-pi-sdk-1-7-integration`，HEAD `10ee82ff46`，领先 origin/master 3 个提交：`788956b7ed` 基线、`0b4ca6a355` 锁定 1.7.0 + Linux 验证、`10ee82ff46` wrapper 适配）。
- **按 GOAL Phase 0 第 1 条备选：未合入且 `origin/...` 分支不存在 → 按 1.5.2 常量先执行，所有结果标注 SDK 1.5.2。**（DECISIONS D1）

## 3. 开放 PR 清单（gh 已认证，WindWang2）

| PR | head | 触及文件（与写范围相关部分） | 与本 track 写范围重叠 |
| --- | --- | --- | --- |
| #2252 | codex/fix-cli-workflow-execution | src/cli/*（5）、`tests/CMakeLists.txt`、tests/cli_workflow_execution.py | **tests/CMakeLists.txt 行级重叠** |
| #2251 | codex/fix-lab-grading-grid-alignment | src/agent/lab_grader_kernels.*、output_verifier.cpp、tests/test_lab_grader_kernels.cpp | 无 |
| #2250 | codex/fix-affine-terrain-and-zonal-counts | rs operators、processing/algorithms、tests/test_rs_operators.cpp | 无 |
| #2249 | codex/fix-workspace-save-as | main_window_project.cpp、project_context.*、governance | 无（main_window_* 为本 track 只读） |
| #2248 | fix/task-center-budget-heap | src/jobs/job_engine.*、tests（job engine/task center） | 无 |
| #2247 | merge/reviewed-fixes-20261201 | 根 CMakeLists.txt、cmake_templates/qgsconfig.h.in、recipes、temporal meta、contract_graph | 若本 track 触碰根 CMakeLists.txt 则重叠；本 track 的 CMake 修改限于 `tests/CMakeLists.txt` 与既有 `cmake/PiRuntime.cmake`/`cmake/Bundle.cmake`（若需要），不触碰根 CMakeLists.txt |
| #2245 | fix/study-reaper-bounded | src/app/CMakeLists.txt、experiment_studio、main.cpp、`tests/CMakeLists.txt` | **tests/CMakeLists.txt 行级重叠**；src/app/CMakeLists.txt 仅在 CPack 缺口时才可能触及（目前不需要） |
| #2244 | fix/plugin-host-crash-code | tests/fixtures/isolation_plugin、tests/test_plugin_host_process.cpp | 无 |
| #2243 | fix/qgis-wms-provider | 根 CMakeLists.txt、qgsconfig.h.in、WMS providers | 同 #2247 |
| #2242 | fix/temporal-derived-input | recipes、temporal meta、contract_graph | 无 |
| #2241 | fix/approval-trusted-clock | src/agent_ops/*、tests（agent ops） | 无 |

结论：11 个开放 PR 全部为 fix/merge，无一覆盖本 Mission ≥ 50%；tests/CMakeLists.txt 与 #2252/#2245 为局部行级追加重叠（rebase 时按行合并，不需从写范围剔除）。无剔除项。（DECISIONS D2）

## 4. 验收矩阵（`docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` 第 9 节，全文粘贴）

| 范围 | 必须观察的结果 |
| --- | --- |
| SDK 与模型兼容 | 实际 Pi loop 调用本地 OpenAI 兼容服务，覆盖多轮/流式工具参数、错误、usage、终态；真实 StepFun 另列，不混算 |
| 默认行为收口 | 注入虚假的 AWS/ADC/其它 provider 环境、用户 `.pi`/认证文件和恶意项目扩展，断言未探测/加载；只访问配置端点；升级补丁后继续验证 |
| 宿主权威 | GUI 自己的任务行、参数、进度、取消和资产通知出现；不另起私有 `--mcp` DataManager |
| 审批 | 脚本/参数/目录变化、伪造授权、未知工具、路径越界、remote 拒绝、schema 漂移均不执行；明确批准的单调用保留现交付路径 |
| 取消/故障 | 模型流、待审批、环境准备、Python 长任务、工作流、Node 崩溃/宿主退出；原生终态、未发布 staging、无孤儿进程与不重放是 oracle |
| NDVI | 固定 4×3 oracle：9 有效、4 变化；全部12像元、NoData、EPSG:32648、输出 GeoTIFF、2输入血缘、assetId 与脚本/环境身份核对 |
| 结果界面 | 单击结果卡加载主图；结果写入当前工程；正常退出/重开仍可读取。用户文字和脚本不被翻译 |
| 双语 | 中文、英文分别验证审批按钮、运行状态、错误弹窗、Python 环境/脚本任务标题；保存界面语言后重启生效 |
| 离线/搬迁 | 新 ZIP 完整解压到仓库外带空格/中文路径；PATH 不含系统 Node/npm/Python；禁止 npm/PyPI/运行时下载；本地模型 fixture 下使用随包 Node/Python/23 wheels、GDAL 双导入顺序通过 |
| 依赖/许可 | payload 全文件 hash、架构/ABI、native/WASM/动态资源、Node 与 Pi/传递依赖 notices；缺失/损坏在安装与启动明确失败 |
| 回归 | 原生对话后端、外部 Pi bridge surface/no-drift/wait/cancel 测试、原有 Python GUI 交付与语言启动测试保持通过 |

第 10 节规则（全文粘贴）：「每阶段独立 PR，功能开关初期默认原生；发布验证通过后将 Pi 设为默认，保留一个迁移周期的原生回退。回退只能发生在尚未提交任务的新会话/启动阶段，不能在进行中的轮次静默换引擎并重放 prompt。保留 `LlmStreamingClient` 其它调用者，稳定后再单独审查可删除的旧循环代码。」

本 track 验收矩阵四行 = 「SDK 与模型兼容 / 离线·搬迁 / 结果界面 / 双语」（GOAL Mission 指定）。

## 5. 台账 P4/P5 关键摘录（`docs/development/pi-product-agent/implementation-ledger.md`）

- P4 行（L23）：`| P4 真实模型、分阶段默认 | 历史候选版的只读模型调用通过，完整云端 NDVI 待验 | 验证真实模型提出并执行工具调用，记录像元、资产血缘和资源与成本指标 |`
- P5 行（L24）：`| P5 合并后 master Windows 发布 | 历史包自动化通过，当前版本可见双语交付待验 | 在无系统 Node/npm/Python 环境下，使用当前包完成可见任务与资产交付 |`
- 采样语义（L181）：「只有启用 tracing 的轮次产生 `agent.run.metrics`；Native 也只在该轮显式请求 SSE usage，未启用时保持原请求体。Pi 在现有模型调用预算边界报告 request attempt，包含压缩及失败」。
- 脱敏与费用（L183）：「统计只含固定状态和数值，不含 profile、endpoint、模型文本、工具内容或凭据。费用固定为 `unpriced/null`，不把 SDK 默认 cost 0 当作实际免费。」
- 两次停止：`c60328e03467` 候选 → `stopped-for-review.txt`（L210）；`1e271e7c126e` 候选 → `stopped-for-language-recovery-review.txt`（L214）。
- Release 约束（L228）：「Release 测试缓存原本关闭 `ENABLE_TESTS`，开启会改变共享 `qgsconfig.h` 并使 1,920 个步骤失去增量缓存……发布仍使用原 Release / `ENABLE_TESTS=OFF` 配置。」
- 证据命名惯例：`build-logs/pi-pN-<topic>[-final|-run1].log`、`build-logs/release-<short-sha>/...`、`build-logs/pi-windows-release-draft/`、`build-logs/pi-p5-live-model-preflight.json`。

## 6. 采样字段（`src/agent/runtime/conversation_metrics.cpp`，schema `sicnu.agent-metrics/1`）

快照字段（L105-122）：`schema`、`backend`、`status`、`model_request_attempts`、`usage_reports`、`invalid_usage_reports`、`usage_coverage`、`token_source`、`tokens`（input/output/cacheRead/cacheWrite/totalTokens）、`elapsed_us`、`first_model_delta_us`、`run_error_count`、`cost_status="unpriced"`、`cost=null`。

**首 token 延迟（`first_model_delta_us`）、总时长（`elapsed_us`）、token 用量（`tokens`）全部已存在 → `conversation_metrics.{h,cpp}` 无需新增字段**（DECISIONS D11）。

## 7. 默认后端常量定位

- 无命名常量。权威默认值是 `src/agent/agent_copilot_dock_widget.cpp:204` 的内联字面量：
  `QSettings().value( "agent/conversationBackend", "native" )`。
- 组合框项（L202-203）：`"native"`（tr "Native agent"）、`"pi"`；运行时选择 `isPiBackend()` L545-547；写回 L211。
- `src/app/preferences*` 不存在。读取 `agent/conversationBackend` 的测试：test_r32_t05_agent_dock、test_agent_copilot_ui、test_agent_catalog_locale、test_r31_t02_gui、test_python_agent_gui_delivery、test_bilingual_delivery_ui。
- 若四行验收全过：翻转点 = `agent_copilot_dock_widget.cpp:204` 的 `"native"` 字面量一行（DECISIONS D10/D12）。

## 8. 密钥/配置来源（`src/agent/llm_config_manager.{h,cpp}`，只读）

- API key **不经环境变量**：QtKeychain（service `"exp-rs"`，entry `"llm-api-keys"`）优先，QSettings 明文回退（组 `AI_AgentProfiles`）。active profile：QSettings `AI_Agent/activeProfileId`，默认 `"deepseek"`。
- 预置 provider 硬编码于 cpp L221-271，含 stepfun `https://api.stepfun.com/step_plan/v1` / `step-5-preview`。
- 环境变量仅有 `SICNU_LLM_KEYCHAIN`（回退开关）与 `SICNU_LLM_KEYCHAIN_TIMEOUT_MS` —— **不存在产品级密钥环境变量**。GOAL Phase 0 第 5 条的「变量名从 llm_config_manager 读出」探测对象即上述两个开关变量；密钥环境变量由本 track 自定义（`SICNU_PI_P4_API_KEY` / `SICNU_PI_P4_BASE_URL` / `SICNU_PI_P4_MODEL`），只探测存在、不打印值（DECISIONS D7）。

### 密钥环境变量探测（存在性，2026-12-03）

| 变量 | 状态 |
| --- | --- |
| SICNU_PI_P4_API_KEY | UNSET |
| SICNU_PI_P4_BASE_URL | UNSET |
| SICNU_PI_P4_MODEL | UNSET |
| SICNU_LLM_KEYCHAIN | UNSET |
| SICNU_TRACE / SICNU_TRACE_DIR | UNSET |
| SICNU_TEST_PI_PRODUCT_PREFIX | UNSET |
| SICNU_TEST_PYTHON_ENV_ROOT | UNSET |
| STEPFUN_API_KEY / OPENAI_API_KEY | UNSET |

→ 本机无任何可用密钥 → P4 真实模型采样终态 `not-executed`（除非 track 期间出现密钥）。

## 9. 夹具与驱动（写范围文件的现状）

- `tests/test_python_agent_gui_delivery.cpp`（492 行）：进程内 `QTcpServer`（loopback 临时端口）SSE 夹具；请求 1 → `python_run_script` tool_calls，请求 2 → "NDVI result delivered"；profile 经 `LlmConfigManager::setActiveProfile` 注入 `http://127.0.0.1:<port>/v1`；语言经 QSettings `preferences/uiLanguage`；后端经 `agent/conversationBackend`；env：`SICNU_TEST_PYTHON_ENV_ROOT`（必需，缺失 SKIP）、`SICNU_TEST_PI_PRODUCT_PREFIX`（Pi 组必需，缺失 SKIP，除非 `SICNU_TEST_REQUIRE_PI=1` FAIL）；4×3 oracle 断言 L419-436（9 有效掩膜 `{1,0,255,1,0,1,0,1,0,255,255,0}`、NoData 255、Byte、grid、EPSG:32648、2 输入血缘、assetId、脚本/环境身份）。注册于 `tests/CMakeLists.txt:20736-20740`（TIMEOUT 2200，LABELS LONG_RUN，RUN_SERIAL，TEST_PREFIX `python_gui::`）。
- `tests/test_r31_t02_gui.cpp`（792 行，只读参考）：Linux 宿主 Node 分阶段前缀（宿主 node 二进制写入 `node.exe` 文件名 + 受控 `main.mjs` 导入真实 `pi/product-runtime/protocol.mjs`/`checkpoint.mjs`，receipt `pi_version 1.5.2`/`node_version 24.22.3`/recipe digest 匹配编译期 `SICNU_PI_RECIPE_DIGEST`）→ 产品 `PiProcess` 在 Linux 运行真实 `sicnu.pi/1` 协议；审批按钮 `agentApproveOperation` → TaskCenter 提交 `rs:spectral_index` NDVI → 12 像元 0.5 → 结果卡 assetId + `agentShowResult` → RingTraceSink 观察 `agent.run.metrics`（backend=pi、tokens.totalTokens=36、无密钥/提示词泄漏）→ checkpoint 恢复无重放；en+zh 双语。
- `scripts/stage_windows_application.ps1`（407 行）：参数 `-BuildDir -RuntimeStage -PackageRoot [-QtDir -QcaDir -KeychainDir -Cmake]`；从 `CMakeCache.txt` 读取依赖路径；要求 Release + `SICNU_EMBED_PYTHON=OFF` + `SICNU_BUNDLE_PYTHON=ON` + dumpbin；ZIP 写到 PackageRoot 同目录 `<PackageRoot>.zip`，SHA-256 sidecar；拒绝已存在 ZIP；`tests/test_r31_t03_guide_packaging.py:56` 与 `tests/test_r31_t03_desktop_delivery.cpp:888` 解析其文本（修改时注意）。

## 10. 主机能力评估（Linux，cachyos，2026-12-03）

| 能力 | 状态 | 证据 |
| --- | --- | --- |
| pwsh / PowerShell | **不可用** | `which pwsh powershell` 均 not found |
| Windows 工具链（dumpbin/MSVC/CRT） | **不可用** | 平台为 Linux |
| 系统 Node | v24.21.0 | `node --version` |
| 系统 Python | 3.14.10（osgeo.gdal + numpy 可导入；**rasterio 缺失**） | `python3 -c "import numpy, osgeo"` OK；`import rasterio` ModuleNotFoundError |
| CPython 3.12（任何形式） | **不可用** | python3.11/3.12/3.13 均不存在 |
| 受管 Python 环境（geospatial-v1） | **不可离线准备** | `src/operators/runtime/python_environment.cpp:473` 强制 CPython 3.12；wheelhouse 需 `scripts/prepare_python_runtime.py` 预置；本机无 wheelhouse、Autonomy #5 禁止下载 |
| 模型密钥 | **不可用** | 第 8 节探测全 UNSET |
| FetchContent 缓存 | 可复用主 checkout `build-dev/_deps`（Catch2 fa43b774 = pin v3.7.1） | 本地复制，无网络 |
| OpenCV | 主 checkout `.scratch/ui-build-deps/opencv`（5.0.0 预置树） | `CMakeCache.txt:624` |

推论（详细决策见 DECISIONS.md）：
1. P5 探针（Windows Release → ZIP → 搬迁 → 冷启动 → 截图）在本机 **not-executed**；交付可运行的 Windows 专用脚本 + 非 Windows 宿主 guard。
2. P4 真实模型采样 **not-executed**（无密钥；真实分支还需 Windows 宿主的 SDK/product/python 三 stage）。
3. Python NDVI mask oracle（9 有效/4 变化、NoData 255、2 输入血缘）在本机不可运行 → 本机夹具驱动使用 Pi 后端 `rs:spectral_index` NDVI（12 像元、EPSG:32648、assetId、血缘、metrics unpriced 全部可断言）；python mask oracle 映射到 Windows 宿主路径（既有夹具测试）。
4. 默认切换按第 10 节规则需要四行全过 → 预期 `default-flip: not-executed`（以 Phase 4/5 实际证据为准）。
