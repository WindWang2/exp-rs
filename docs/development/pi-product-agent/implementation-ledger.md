# Pi 产品 Agent 实施记录

基线：`8d36bfd243476a445a89551d4fa18b5f7a0b5e9f`。实施方案：`docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md`。

用户已授权按方案实施。按 P0 → P5 顺序推进，阶段通过后继续，不把仅能回答文本或独立 MCP 产物当作产品闭环完成。

## SDK 1.11.0 → 1.12.0 升级（semver 安全更新）+ 验收矩阵补齐（pi-sdk-1-12-and-acceptance-closure-202612，2026-12-26，基于 `origin/master@8e5b6a368`）

按"专门 PR 升级"条款执行。上游 1.12.0（2026-12-25）CHANGELOG 仅 `### Changed`（2 条）与 `### Fixed`（2 条），无 Breaking Changes、无 New Features/Added（全文见 `docs/research/2026-12-26-pi-1-12-upstream.md`）；升级动机是供应链安全：`semver` 7.8.5 → 7.8.6 修复版本范围解析的中等 ReDoS（GHSA-rfgr-cjwv-66j6）。供应链值：npm `dist.integrity sha512-DI7YaoRn…`、GitHub lightweight tag `v1.12.0 = 145f6b3a1f9239e82e587ad60a17290227ae1b55`（type=commit）、源归档 sha256 `d4da29df…`；Node 维持 24.22.3（engines `>=22.19.0` 不变）；lock 闭包包集零增减，版本变化仅 8 个 pi-* 包（含传递 pi-telemetry）与 semver（lock 122 条）。AuthContext 补丁面：dist `model-runtime.js`/`.d.ts` 与 source `model-runtime.ts` 的 sha256 均与 1.11.0 manifest 记录逐字节相同 → **两个 patch 文件与其全部哈希零改动**，manifest 仅更新 upstream 块；red/green 在 1.12.0 上重做（红 exit 1 / 绿 exit 0）。

行为适配（决策记录见 `.planning/pi-sdk-1-12-and-acceptance-closure-202612/DECISIONS.md`）：

1. **版本同步**：`version.mjs`、`pi_process.cpp` 收据（:265）与握手（:567）、`prepare_pi_runtime.py` 两处锁名、`PiRecipe.cmake` 锁名、桥接 `pi/package.json` devDependency → 1.12.0（lock 同步；桥接测试对端 `pi/test/r46_c_e2e_pi_1_12.test.mjs`，r44 冻结为 1.11.0 记录）。
2. **checkpoint 准入表移动**（D11，对 GOAL 只读清单的显式例外，自契约注释强制）：store 与 runtime 的 pinned → 1.12.0、legacy → 1.11.0（1.10.0 落 unsupported）；五个 C++ 测试夹具与打包钉值测试同步。
3. **验收前置探测**（WP B）：`pi_p4_acceptance.py --preflight [--json]` 恒 exit 0，逐行列出矩阵各行（+ P4-REAL 独立行）的记录结论（含证据锚点）、本机可执行性（实时探测）与所缺前置（kind ∈ env/tool/stage/binary + 补齐命令）；`--json` 写 `build-logs/pi-acceptance/matrix.json`（schema `sicnu.pi-acceptance/1`）。凭据变量 presence-only、值与变量名不落盘；"变量已设置但无效"不计为满足。自测 `tests/test_pi_p4_preflight.py` 6/6。
4. **Linux 探针可见行补齐**（WP C）：新 harness `tests/test_pi_p5_visible_rows.cpp`（deliver/reopen 双相进程；结果卡 `agentShowResult` 点击 → shell 同款 `displayAsset(id,true)` 接线上图；跨进程退出/重开读工程再上图；双语错误弹窗（`Add to Display` / `Cannot add the data assets to the current view.` ↔ `添加到显示` / `无法将数据资产添加到当前视图。`）；Python 环境与脚本两条任务经 Tool Call Dispatcher 进入 Task Center，在**真实 `RsJobPanel`** 上断言行标题（`Run Python script` / `Python environment` ↔ `运行 Python 脚本` / `Python 环境`）并截取任务表；画布离屏 `show()` 后等待自身 `renderComplete` 再抓图，并**逐格对照交付掩膜文件**（空图/陈旧图必然失败）。链接产品同款 `sicnu_geo_rs_shell`。探针 `.sh`/`.ps1` 新增 `visible_rows` 生命周期步 + 12 图强制清单 + 行判定子项驱动——`result_ui` 行不再因"无步骤"而 partial；schema 锁 `test_pi_p5_probe_schema` 扩展（步名、payload 键集、双形态锚点、fail-closed 清单）。重跑手册 `docs/development/pi-product-agent/acceptance-runbook.md`（新）覆盖矩阵全部行。

**Linux 发布探针实跑（2026-12-27，`build-logs/pi-p5-final-57405d7e5e`）：exit 0，status passed**——四行验收全部 passed：`sdk_model_compatible`、`offline_relocation`、`result_ui`（上图 click + 第二进程重开均以画布渲染的掩膜格为证）、`bilingual`（任务标题 + 错误弹窗 en/zh）；12 图精确清单；合并前缀 `PI_VERSION = "1.12.0"`。同一完成态发布构建仅一次（104 min，宿主争用下超出探针 90 min 预算守卫 → 构建成功后以 `--skip-build` 续跑，报告 `build.mode=reused`，DECISIONS D15）。

本地验证（全部数值见 `.planning/pi-sdk-1-12-and-acceptance-closure-202612/EVIDENCE.md`）：Node/SDK 套件 69/69（staged node，wrapper 零改动）；r46 e2e 2/2、no_drift 4/4；Python 打包 25/25；离线重建 exit 0 且两 stage 逐字节一致；`--verify-install` 通过；AuthContext red/green 如上；preflight 实跑 12 行（自测 6/6）；P4 夹具 `pi_version 1.12.0`、本地服务驱动行 coverage 五项 true；C++：schema 1/1、gate-4 battery 49/49（0 Skipped）、dev 四组合 1/1、backend 2/2；visible harness 四段（en/zh × deliver/reopen）deliver 94 断言 / reopen 39 断言。Windows 实跑与真实云端 P4 仍 `not-executed`（无 pwsh、凭据九变量 UNSET），默认后端保持 Native（`default-flip: not-executed`）。

已知后续项（本 track 不修，见 EVIDENCE `OUT_OF_SCOPE`）：`pi/README.md` 仍述 "r44 pins the current 1.11.0 CLI"（Write scope 之外）；`displayAsset(…, zoomToLayer=true)` 在画布 extent 为空时不自行调度渲染（产品主画布不受影响）；共享 Python 运行时收据含解释器生成的 `__pycache__` 字节码，stage 对非 `-B` 的解释器运行脆弱。

## 2026-12-21 宿主无关化验收（`origin/master@07758c42c`，SDK 1.10.0）

Track `zcode/pi-acceptance-host-agnostic-202612` 在 Linux 宿主把可执行的 P4/P5 验收全部实跑，并交付 Windows 证据通道：

- **WP-A（通过）**：`SicnuTestEnv.cmake` 新增 `SICNU_TEST_PACKAGED_PYTHON` opt-in，未设时行为不变；设钉后 ctest 的 `SICNU_PYTHON_EXECUTABLE`/`PYTHONEXECUTABLE` 指向打包 CPython 3.12.16。三 stage（Pi 1.10.0 / Node 24.22.3 / CPython 3.12.16 + 23 wheels）由 `prepare_managed_env.sh` 备齐；MVP prepare E2E 预置受管 env root 后，`python_gui::Approved Python GUI calls deliver…` 的 en/zh × Native/Pi 四组合 **100% passed**（33.48 s），9 有效/4 变化、NoData、CRS、grid、GeoTIFF、2 输入血缘、审批门、结果卡与双语标签全部断言通过，4 张离屏截图留存。期间发现并修复合并 Pi 前缀使用符号链接被 `pi_process.cpp` 全量 receipt 校验拒绝的问题，改为真实复制完整 SDK 载荷。
- **WP-B（通过，local-service 行）**：新 `openai_server_acceptance.mjs` + `pi_p4_acceptance.py --local-service` 驱动真实产品 `main.mjs`/SDK 1.10.0/私有协议，启动前以 `prepare_pi_product.py --verify-install` 校验完整自包含安装前缀；3 采样覆盖多轮、流式工具参数重组、HTTP 429 错误、usage 与终态，五类覆盖布尔全 true，`sdk.pi_version=1.10.0`。真实 StepFun 仍 `not-executed`（凭据/端点/模型变量未设，驱动 exit 3，0 次真实调用），不与本地服务混算。
- **WP-C（Linux 形态实跑，result_ui partial）**：新 `pi_p5_release_probe.sh` 实跑 Release 构建 → 安装 → ZIP → 仓库外空格+中文搬迁 → 最小 PATH（系统 Node/npm/Python 均不可解析）→ 冷启动 → 受管 env 预置 → 四组合交付，最终 exit 2（验收不完整、报告完整），`executed:true`、`path_isolated:true`；SDK/离线搬迁/双语三行 passed，结果界面行 `partial`（结果卡/资产/掩膜 oracle 已覆盖，上图 click 未覆盖），4 张已遮蔽截图为 dev harness + 打包 Python + staged Pi。首次构建实际 107 分钟、超过 90 分钟预算，失败报告独立归档；随后按纪律用同一构建 `--skip-build` 续跑。修复 ZIP 未保留 Unix 执行位/符号链接、Catch2 含逗号测试名 filter、截图布局遮蔽与失败分类后完成当前证据链。Linux 包按 `PiRuntime.cmake` 设计不含 Node/Pi，Pi 段使用真实 staged 1.10.0 前缀，报告已明示边界。
- **WP-D（静态就绪，运行 not-executed）**：`platform-tests-optin.yml` 新增 dispatch-only `pi-p5-release-probe`（windows-latest），自备依赖/stage、运行 `.ps1` 探针、上传报告/截图 artifacts 并写 job summary；YAML 静态校验通过，本 track 不触发。Windows 实际证据仍 `not-executed`。
- **WP-E（默认不翻转）**：Windows 证据与真实云端 P4 均未执行 → 方案第 10 节条件不满足，默认保持 Native，`default-flip: not-executed`；`test_agent_backend_default` 2/2 通过（native 默认 + 显式 pi/native 双向可达）。

## 2026-12-08 基线 / 2026-12-09 实跑对照（`master@2ce21996`，SDK 1.7.0）

Track `zcode/pi-p4-p5-execution-and-default-flip` 在当前 master 上复核 #2254 的四项未完成项，并实跑 Linux 宿主可执行的路径（03 `pi-sdk-1-8-integration` 未合入，按 1.7.0 执行）：

- **P4 夹具（通过，2026-12-09）**：发现并修复 #2256（1.7.0 升级）与 #2254 验收夹具之间的版本漂移——夹具仍钉 1.5.2/旧 lock 名（`vendor/pi/runtime.lock.json` 已删）/Windows target，而产品 verify/handshake 已钉 1.7.0 与平台 target；红跑在 `piAcceptanceReadFile` 的 `REQUIRE(file.open)` 失败（测试二进制 exit 42），修复 10 处后 en/zh_CN 双绿。证据：`build-logs/pi-p4-real/report-{en,zh_CN}.json`（`status: passed`、SDK 1.7.0、`cost_status: unpriced`/`cost: null`、tokens 36、9 布尔 oracle + assetId）与 8 张离屏截图（`QWidget::grab()`）。
- **P4 真实模型（not-executed）**：凭据/端点/模型/product-prefix/python-root 五前置全缺；`--real` 驱动 exit 3 写出 `not-executed` 报告，0 次真实调用（不伪造采样）。
- **P5（运行 not-executed；本机 Linux 无 pwsh/MSVC）**：三 stage 以 Linux 形态备齐（Pi 1.7.0 / Node 24.22.3 / CPython 3.12.16，receipt 齐全；Python stage smoke 的 9 有效/4 变化/2 连通域 oracle 在本机首次实际通过）；探针 Windows 全链路仍不可执行（解释器缺失；非 Windows guard exit 3 设计不变）。Windows 形态 stage 与 ZIP/搬迁/冷启动/可见双语交付均未执行。
- **默认后端（not-executed）**：矩阵「离线·搬迁」行未执行 → 默认保持 Native（`agent_copilot_dock_widget.cpp:245` 未改动）；`test_agent_backend_default` 2/2 通过（文档化默认 native + 显式 pi/native 双向可达）。
- 范围外：`src/agent/CMakeLists.txt` 的 `CMAKE_CONFIGURE_DEPENDS` 残留旧 lock 路径（功能无损）；`cmake/SicnuTestEnv.cmake:159-165`（#730）钉 `SICNU_PYTHON_EXECUTABLE` 使打包 3.12 运行时无法经 ctest 验证（GUI 四组合在本机因此不可运行）。

## 2026-12-03 对照（`master@c728cf9a`）

P4/P5 验收驱动与发布探针已在 track `zcode/pi-p4-p5-acceptance-default` 落地，验收矩阵四行中三行取得本地通过证据、一行如实 `not-executed`，默认后端因此保持 Native：

- **P4 夹具路径（通过）**：`scripts/pi_p4_acceptance.py --language en|zh_CN --runs 1` 驱动产品内 Pi 后端（分阶段宿主 Node 前缀 + 真实 `pi/product-runtime` 协议/checkpoint 模块，SDK 1.5.2）完成 `rs:spectral_index` NDVI 交付。两语言均断言：4×3 全部 12 像元 NDVI=0.5、EPSG:32648、grid 保留、GeoTIFF、assetId、输入血缘、审批门、结果卡上图动作、checkpoint 恢复无重放；`agent.run.metrics`（backend=pi、cost_status=unpriced、cost=null、first_model_delta_us>0、elapsed_us>0、usage_coverage=reported、tokens 36）。两语言退出码均 0，截图（`QWidget::grab()`）8 张见 `build-logs/pi-p5-screenshots/`。该夹具 NDVI 是 `rs:spectral_index` 单输入场景；python 变化掩膜 oracle（9 有效/4 变化、NoData 255、2 输入血缘）需要受管 CPython 3.12.16 环境，Linux 宿主无 wheelhouse 不可离线准备，该部分在 Windows 宿主映射到既有 `test_python_agent_gui_delivery` 四组合路径，本次 not-executed。
- **P4 真实模型（not-executed）**：凭据环境变量在本机全部未设置（`llm_config_manager` 无产品级密钥环境变量；track 自定义变量名只探测存在性、不落值）。`--real` 驱动以退出码 3 写出 `not-executed` 报告；测试分支以 SKIP 列明缺失前置。0 次真实调用，不伪造采样。
- **P5 发布探针（脚本交付，运行 not-executed）**：`scripts/pi_p5_release_probe.ps1` 交付完整 Windows 链路（Release 构建复用/单次全量 → `stage_windows_application.ps1` → 空格+中文仓库外搬迁 → 最小 PATH 下系统 Node/npm/Python 不可解析探测 → 离屏冷启动 → 双语 NDVI 交付 → `probe-report.json` 与截图；非 Windows 宿主 guard 写 `executed:false` 并以退出码 3 结束）。当前主机无 PowerShell 解释器与 MSVC 工具链，未执行；不把历史候选包的自动化结果当作当前 master 发布证据。
- **默认切换（not-executed）**：按方案第 10 节，默认后端仅在 P5 可见交付通过后翻转。矩阵「离线·搬迁」行未执行 → 默认仍为 Native（`agent_copilot_dock_widget.cpp` 组合框回退值未改动），Native 回退路径经新测试 `test_agent_backend_default` 断言双向可达（2 用例通过）。`default-flip: not-executed`。

## 2026-11-23 对照（`master@d9920efafe80`）

P0–P3 的实现与测试已合入。当前默认后端为 Native，Pi 可在副驾驶中显式选择。按方案，P5 可见交付通过后才将 Pi 设为默认，并保留一个迁移周期的 Native 回退。参见[现行架构入口](README.md)。

以下为本地留存的分版本验证记录。

- 11 月 16 日，候选版 `8f6e97ee925e` 使用真实 StepFun `step-5-preview`，Native 与 Pi 都在界面中完成 `get_tool_schema` 查询 `python:environment` 并返回最终答复。记录仅覆盖只读查询。见 `build-logs/pi-p5-live-model-preflight.json`。
- 11 月 17 日，Windows 包 `5ff15400047a` 使用本地模型夹具，在英文 Native 界面观察到审批、任务成功、临时结果资产和掩膜上图，像元核对为 9 个有效、4 个变化。重启后中文界面已显示。该次保存时结果资产仍为临时状态，已保存工程的资产持久化校验失败。见 `build-logs/release-53412c86/gui-observed-5ff154.md`。
- 11 月 18 日，`c54de1c5719c` 的 Windows ZIP 通过搬迁、冷启动与双语启动验证。使用包内运行时和本地模型夹具的离屏 Qt 测试覆盖中英文 × Native/Pi 四组合 NDVI，327 条断言通过。见 `build-logs/release-53412c86/windows-probe-budget-final-four-way/summary.json` 与同目录上一级的 `windows-probe-budget-final-validation-driver.log`。

| 阶段 | 当前状态 | 验证要求 |
| --- | --- | --- |
| P0 固定 SDK、认证隔离与兼容验证 | 已通过并合并 | 固定依赖、认证透传 red/green、受控模型/工具/取消/会话、本地服务；不使用真实密钥 |
| P1 随包 Node/Pi、私有协议和 CMake | 已验证并合并 | 严格 receipt、离线准备、安装/搬迁、损坏负例、进程生命周期 |
| P2 当前 Qt 宿主工具与对话接口 | 已验证并合并 | 同一 GUI Task Center/DataManager、审批与取消、无重复执行 |
| P3 双语 Python NDVI 产品闭环 | 已合并，确定性验证通过；可见发布验收待 P4/P5 | 两语言真实 Python 像元、任务、资产、地图与退出保留 |
| P4 真实模型、分阶段默认 | SDK 1.10.0 本地 OpenAI 兼容服务驱动已实跑通过（2026-12-21，3 采样、五类响应覆盖）；真实云端 NDVI 仍 `not-executed`（凭据/端点/模型变量未设）；默认保持 Native | 验证真实模型提出并执行工具调用，记录像元、资产血缘和资源与成本指标 |
| P5 合并后 master Windows 发布 | Linux 形态发布探针已实跑（2026-12-21，ZIP 搬迁/PATH 隔离/冷启动/离屏四组合，exit 2：result_ui partial，报告完整）；Windows dispatch 证据通道已交付但本 track 未触发，Windows 实跑 `not-executed`；默认后端保持 Native | 在无系统 Node/npm/Python 环境下，使用当前包完成可见任务与资产交付 |

## 已固定的准备条件

- Pi SDK 候选 `1.5.2`，上游提交 `b4afdddf44e059c67ccf5097e5317d913521b470`。
- Node Windows x64 `24.22.3` 官方 ZIP 已下载并核对 SHA-256：`e612af99f626ab415ea225af6bce5c971feb448cb5cae250bb1c3fa50c5f7d9f`。
- 编写测试的公开接口已随方案获准：`ModelRuntime.create/registerProvider`、受控会话 prompt/tool/abort、运行时 prepare/verify-stage；不测试私有字段。
- 只由主任务运行 C++ 构建与整套测试；本机构建并行上限 2、测试串行，使用 `resource_guard.py`。
- SDK 准备禁止 npm 生命周期脚本；真实用户 provider、Pi 配置、认证文件和密钥不用于 P0。

## 阶段记录

### P0

#### 决策与实测（2026-11-15）

选择完整 Pi SDK 1.5.2，保留真实会话压缩和生命周期；暂不采用 core + ai，避免在产品中重新实现这些能力。公开 `AuthContext` 透传小补丁已通过原版失败、补丁通过验证：原版在诱饵环境下发现 44 个 OpenAI 模型，受控配置期望 0；补丁阻断 ambient env/file 探测。源码、发行 JS/d.ts、前后 hash 与上游身份一起锁定。默认不传该选项时保持上游行为。补丁的上游提案尚未提交，不计为已上游接受。

生产闭包共 123 个包、15,541 个文件、209,703,676 字节（约 200 MiB），保留 3 个 WASM、6 个 native prebuild 及依赖许可证/资源。该体积是未压缩 Node + SDK payload，不是 Windows ZIP 增量。元数据未发现缺失 license 字段，不代表完成逐包人工许可证审计。

| 实测项目 | 结果与边界 |
| --- | --- |
| Node / SDK | 24.22.3 Windows x64 / Pi 1.5.2，官方归档和 npm integrity 固定 |
| 缓存离线重建 | `--offline` 重建到 `build-logs/Pi Offline Relocation`，成功；不使用 npm 生命周期脚本 |
| 搬迁 receipt + 导出 smoke | 逐文件校验及 SDK/ai 公开导出通过；不创建模型会话。该次进程日志首末时间相差约 419 秒，主要包含 15K 文件的全量校验，不当作模型延迟 |
| 无网络会话初始化 | 3,563.9022 ms；RSS 132,612,096 字节，峰值 RSS 132,620,288 字节，JS heap used 59,714,112 字节；空工具、无 prompt、0 模型请求，单次基线，非长期/冷盘保证 |
| SDK 行为 | 本地 Chat Completions fixture 的真实工具循环、分段参数、结构化结果、usage、拒绝/默认资源隔离、模型/工具取消、真实 SDK 压缩与禁止自动重试；与真实 StepFun/NDVI/GUI 分开记账 |
| 打包负例 | 14 项通过，含 receipt/recipe/目标漂移、SRI、归档路径、patch hash、额外资源、目录联接越界 |
| 原生基线 | `test_agent_copilot_ui` 构建通过，13 个 Catch2 用例 / 50 个断言通过 |

#### P1/P2 将强制的初始预算

以下为本次确定的产品默认值，P0 尚不具备私有进程协议，因此只有 SDK 结果大小（512 KiB）与禁止自动重试已在 P0 执行。其余必须随 P1/P2 的对应接口实施并测试，P4 再记录真实模型数据；不把候选值写成已实现的安全保证。

| 项目 | 初始值 / 计数方式 |
| --- | --- |
| 运行时准备 | 全量 receipt 校验独立异步阶段，15 分钟上限，可取消；SDK ready/握手 120 秒，启动自动重试 0 |
| 协议数据 | 每帧 2 MiB UTF-8；用户 prompt 64 KiB；工具参数 1 MiB；结构化工具结果 512 KiB；stderr 尾部 256 KiB，单行 64 KiB |
| 调用与并发 | 宿主工具串行；待处理上限 16；每工程同时一个可写 agent 会话（不限制用户手动 Task Center 工作） |
| 单轮运行 | 最多 16 次模型 completion、32 次工具尝试（含未知/拒绝调用）；模型空闲 120 秒，运行执行时间 15 分钟，等待用户审批暂停执行计时 |
| token | 初始 context 32,768 / 单次 output 4,096；单轮累计 usage 131,072 / output 16,384，按 SDK usage 统计；不是 StepFun 最大上下文声明 |
| 重试 | SDK session retry 关闭，provider retry 0；未知执行结果先对账，不自动重放宿主写任务 |
| 资源 | Node V8 heap 512 MiB；Windows WorkerProcessGuard 初始 process committed-memory 限额 1 GiB；RSS 与 heap 单独报告，不称为文件/网络沙箱。Python 沿用自己的进程限额，不与 Node 合算 |

产品 wrapper 使用随包 `.mjs` ESM，不要求用户安装 TypeScript 编译器或 jiti。不可变第三方 SDK receipt 与可更新的第一方 wrapper receipt 分开，后者必须绑定前者 hash，避免每次编辑 wrapper 重建依赖闭包。

#### 可重复命令与证据

使用已核验的 Node/Python 绝对路径，先 `scripts/prepare_pi_runtime.py --destination <prefix> --cache-dir <cache> --offline --node-archive <official-zip>`，再 `--smoke <prefix>`。设置 `SICNU_TEST_PI_NODE_MODULES=<prefix>/libexec/sicnu-geo-rs/pi-agent/node_modules` 后，用随包 Node 执行：

```text
node.exe --test --test-concurrency=1 pi/product-runtime/test/auth-context.test.mjs pi/product-runtime/test/controlled-session.test.mjs
node.exe pi/product-runtime/test/session-metrics.mjs
python.exe -I -B -m unittest discover -s tests -p test_pi_runtime_packaging.py -v
```

原始日志：`build-logs/pi-p0-auth-red-recheck.log`（有效失败）、`pi-p0-sdk-final-tests.log`、`pi-p0-packaging-final-tests.log`、`pi-p0-offline-rebuild.log`、`pi-p0-relocated-smoke.log`、`pi-p0-metrics.json` 与 `pi-p0-native-baseline-*.log`。它们不含真实模型密钥、用户 profile 或真实模型请求。正式测试结论和 PR 在复核通过后追加；尚未声明 Qt 接入、Python NDVI、真实 StepFun 或最终 Windows 发布通过。

P0 退出：SDK 8/8、打包 14/14、原生 13 用例/50 断言、离线重建与搬迁 smoke 均通过。独立 Standards 0 项；Spec 提出的 usage 和资源/预算记录两项已关闭，最终 0 项。可重复 metrics 探针第二次为 4,632.0068 ms / RSS 126,291,968 字节（日志 `pi-p0-metrics-repro.json`），不取两次最低值作性能保证。

[PR #2066](https://github.com/WindWang2/exp-rs/pull/2066) 已合并为 `c28bbb17c183281f0be07e915844477943e709dd`，本地 master 已同步。按用户已确认的本地验证合并条件执行；合并前远端快照：两项 Python 打包和四项平台 CI 运行中，macOS Python 打包已取消，未称全部远端通过。

### P1

实现中：不可变 SDK 与三文件 product wrapper 分开准备/安装。Wrapper receipt 绑定 SDK recipe digest 及 SDK receipt 原字节 SHA-256；Qt 启动前异步全量校验，编译时绑定预期 vendor recipe。私有 JSONL 只开放 initialize、prompt、tool.result、cancel、shutdown；schema、会话/generation/run/call、序号、大小和预算在两侧验证。此阶段尚未接入 Dock，不声称已在产品 GUI 运行。

预算分工：P1 的 `executionMs` 仅限制 Node/模型活跃时间，等待任意宿主 `tool.result` 时暂停（包括审批和执行）。它不等于 P0 预算表中完整产品运行的 15 分钟上限。P2 当前 Qt 工具宿主须对整个运行另计时，仅暂停用户审批等待，超时后取消并等待其拥有的原生任务/提交终态；本项仍待 P2 实现，不把 P1 的工具等待当作无限制的产品执行许可。

完整 Windows staging 纳入 `scripts/stage_windows_application.ps1`，从配置的依赖位置部署 DLL、Qt 与翻译资源，保留原 Python/Pi receipts，并检查 Windows x64 `.node` 的 PE 依赖。Node 官方 exe 与当前 Windows x64 native prebuild 的实际 import 表已检查，仅导入 Windows 系统 DLL；其它平台资源仍完整保留并由 hash 约束。归档改用随包 Python 标准库，逐项读取 manifest 而不依赖 PowerShell 对隐藏文件/长路径的归档行为。正式 P1 构建/安装/搬迁结论待验证后追加。

#### 已完成的 P1 验证

- 最终受控 Node/SDK 套件 22/22 通过、0 跳过（`pi-p1-sdk-installed-final-tests.log`）：包含实际 SDK 自动压缩、压缩只调用 `result()` 的活动计时、全部模型/工具预算和已安装入口真实 JSONL 工具循环。修复了压缩事件名及 result-only 流活动监测；不二次消费 SSE。
- 原生两个目标构建通过。完整 `test_pi_process` 8 用例 / 720 断言通过（`pi-p1-native-process-final-tests.log`），包含 15K 文件完整安装 SDK 的生产校验、Qt 启动、Job 约束、ready 与 closed，无模型请求。进一步收紧相对路径和关闭超时 oracle 后，两个受影响用例 / 71 断言通过（`pi-p1-native-oracle-tests.log`）。原副驾驶回归 13 用例 / 50 断言通过（`pi-p1-native-copilot-regression.log`）。
- Windows 测试夹具用 `resolve(m.cwd)` 比较 Node/Qt 的路径，避免把反斜杠与正斜杠差异误判为环境泄漏；使用产品已有的 120 秒冷启动预算。曾观察一次 10 秒夹具超时，实际成功握手测得 7,669 ms；不把测试专用的更短时限当作产品性能要求。所有临时 DEBUG 记录已从源码移除，保留失败时的脱敏诊断。
- 实际生产 CMake 模块 configure 和独立 PiRuntime/PiProduct 组合安装通过。旧 wrapper 在源码变化后被 configure/install 拒绝（`pi-p1-cmake-v2-stale-negative.log`、`pi-p1-installed-v3-stale-negative.log`）；不是使用 stale 载荷继续发布。
- 实际 CPack 成功（`pi-p1-cpack.log`）：组件验证 ZIP 70,966,977 字节，SHA-256 `703476b2d729c538c72af8dc1facced3b38f5c5946428a8c7f136c0840bc682e`。该 NONE-language CMake fixture 产生的文件名为 `sicnu-pi-runtime-1.5.2-win32.zip`；实际载荷目标仍是已核验的 Windows x64，文件名不充当架构证明。这不是完整 GUI 应用发布包。
- ZIP 完整解压至仓库外带空格/中文的新目录；临时移走选定的原 SDK/wrapper stages 后，全量组合 receipt 校验、包内 Node/SDK initialize/shutdown 以及本地模型驱动的私有工具循环均通过（`pi-p1-outside-*.log`，工具循环 1/1、0 跳过）。源 stages 已恢复，记录 `pi-p1-relocation.json`。子进程 PATH 为空或含会报错的替代命令，不需要全局 Node/npm/Python。此处“离线”证明依赖与本地 fixture 可用；没有宣称真实 StepFun 可断网推理。

最终退出记录：纯打包测试 14 + 10 + 2 项全部通过（`pi-p1-final-*-tests.log`）。在成功 configure/CPack 之后，分别破坏自有 wrapper stage 的入口、SDK stage 的 WASM，实际 `cmake --install` 均以 integrity 原因拒绝，目标前缀未写入任何文件；finally 已核对恢复原字节（`pi-p1-install-corruption-report.json`）。独立 Standards 和 Spec 审查覆盖源码至 `03c44b4d8`，均为 0 未关闭项。P1 可以提交 PR；P2–P5 保持待办。

[PR #2067](https://github.com/WindWang2/exp-rs/pull/2067) 首轮 Windows CI 在英文系统 CP1252 控制台发现中文归档路径的成功提示编码失败（SDK 14 / product 10 已过）。三个 CLI 入口现显式输出 UTF-8，保留 library import 无副作用；真实 CP1252 子进程回归从 3 处失败转为 archive/CLI 4 项通过，既有入口负例亦通过（`pi-p1-cli-encoding-{red,green}.log`）。CI 还在搬迁并隐藏源 stages 后显式运行真实安装入口工具循环，避免将前阶段的可选 skip 误算为已完成该检查。以上未更改任何 SDK/wrapper payload；等待新 head 的远端状态确认后按已授权的本地验证条件合并。

P1 已按已授权的本地验证条件合并为 `85ce917bea0ece4df6548a677b97a72ecde8659b`，本地 master 已同步。[Pi Windows CI](https://github.com/WindWang2/exp-rs/actions/runs/43711268840) 随后完成：SDK/协议、真实 CMake/CPack/搬迁、Node 出站防火墙阻断的启动探针全部通过；这不是其它平台流水线全部通过的声明。

### P2

基于上述 master 实现两个对话运行时和当前 Qt 工具宿主。Native 实现迁出 Dock 的历史与续轮；Pi 实现只适配已校验的私有协议。两个后端共享最终 provider-safe 名称与 canonical ID 的显式目录映射。Dock 保留卡片、设置及视图服务，不持有 Pi 的第二套历史。

宿主复用现有 Dispatcher、WorkflowExecutor、SpatialToolRegistry、Task Center 和 DataManager。Python 单调用仍沿 Dispatcher 的事务提交；当前通用多步流水线不能提供相同 Python staging 保证，因此包含 `python:run_script` 的 plan 明确拒绝并要求独立提交，不能经 generic pipeline 绕过审批/提交。P2 初期仍默认 Native；Pi 通过明确的后端选择启用。会话恢复、双语可见验证和真实 StepFun 尚待 P3/P4，不提前声称完成。

P2 迁移补充（尚待测试退出）：宿主使用 ExecutionPlane 的提交入口和空的第二完成 watcher，仅在自己的原生 Job/Task 终态对账后调用既有事务 payload builder，避免默认 watcher 先发布。任务历史可清除，宿主仍保留已观察的真实快照并检查 JobEngine；idle run 账本回收，最近 4096 个 run ID 保留为防重用记录。

Python 审批在后台 capture/recheck，绑定已冻结的 inline 源码、原 script_path/canonical 引用和脚本 SHA、bundled runtime/lock/environment/location 身份。批准后再次核对；worker 在创建环境根或执行脚本前以 expected identity 校验实际使用的环境。模型传入的 expected 字段由宿主实际探测值覆盖，不构成授权。等待审批暂停整个运行时钟，后台探测与原生执行计入 15 分钟预算。

New/Open/Exit 的既有中断确认现在也识别模型流/待审批（即使 Task Center 尚无任务），批准中断后有界等待 agent 自己的模型与原生双终态，超时留在当前工程。QgsProject cleared 另外撤销旧审批和运行；publication handler 绑定可撤销的工程上下文，原窗口上下文失效后不能向替换工程发布输出。

`run_workflow` 复用原生 meta 定义，目前支持 `pipeline` 对象单字段；其余记录/自动加载参数明确拒绝，不静默忽略。Python 多步计划仍明确要求拆成独立脚本调用。发现工具复用原目录 SearchQuery 的过滤/排名，并在当前有界目录内分页。结果超预算时保留有界核心资产/执行/身份引用并说明截断，不传递未界限的大日志或 output 字段。

#### P2 本地退出验证（2026-11-16）

原生构建及主窗口受影响对象编译通过（`pi-p2-native-build-5.log`）。审查后的实际回归发现跨模块静态 JobEngine 查询会提前释放宿主租约，现改为经 TaskCenter 的 virtual 查询回到拥有模块；清除任务历史后仍须实际 worker 退出才能完成。旧 UI fixture 则用公开注册表接口隔离并恢复模拟工具，不放宽生产目录准入。Python probe 保留 30 秒绝对期限，子进程粗粒度期限改为向上取整；增加显式开关的固定阶段/数值诊断。GUI 测试等待增加短休眠，失败时保留脱敏卡片 JSON，不再空转等待已结束的轮次。

| 本地检查 | 最终结果 |
| --- | --- |
| 当前 Qt 工具宿主 | 9 用例 / 252 断言，全部通过 |
| Python 审批与 worker 身份 CAS | 7 / 78，全部通过 |
| 原副驾驶 UI 回归 | 13 / 60，全部通过 |
| Native 对话适配器 | 8 / 178，全部通过；上述修复未修改其已通过源码 |
| Pi 对话适配器与实际安装 SDK | 3 / 118，全部通过、0 跳过；上述修复未修改其已通过源码 |
| 未发布 Python staging 清理 | 3 / 211，全部通过；上述修复未修改其已通过源码 |
| Native/Pi × 英文/中文真实 Python GUI NDVI | 四组均通过，1 个生成式 Catch 用例 / 272 断言，0 跳过 |
| 翻译 freshness | 23,839 条，0 unfinished、0 新缺失 |
| 独立 Standards / Spec 及修复增量审查 | 分别 0 未关闭项 |

NDVI 模型由本地 SSE 夹具真实提出工具请求，审批后通过当前 GUI 的 Task Center、Dispatcher 和 DataManager 执行随包 Python，最终回复不是成功 oracle。四组均核对 4×3 全部像元、9 有效/4 变化、Byte/NoData 255、EPSG:32648、原网格、输出 assetId、3 个工程资产及 2 条输入血缘；终态卡片与 run monitor 一致。耗时依次 42.789 / 354.339 / 48.351 / 360.199 秒，Pi 包含完整安装 SDK 校验，不能当作模型首 token 延迟。

可重复原始证据：`build-logs/pi-p2-native-targeted-summary.log`、`pi-p2-test_python_agent_gui_delivery.log`、`pi-p2-ndvi-final-summary.log`、`pi-p2-test_{native_conversation_runtime,pi_conversation_runtime,python_output_discard}-run1.log`、`pi-p2-translation-final.log`、`pi-p2-{standards,spec,increment}-review.md`。P2 的首次整套失败日志另保留为 `*-run1.log`；最终结论没有把首次失败算作通过。真实 StepFun、可见应用验收和最终 Windows 发布仍属 P3–P5，尚未声明通过。

[PR #2068](https://github.com/WindWang2/exp-rs/pull/2068) 已按用户确认的本地验证条件合并为 `b69b5638253d4b6d25b4af861578109a64598778`，本地 master 已同步。合并前快照：Python Runtime Package、Pi Runtime Package、Autonomous Platform CI 三条远端流水线运行中；合并说明已记录，不宣称远端全部通过。

### P3

恢复实现已集成，原生/GUI 验证尚未退出。Pi 在同一 conversation 复用 SDK 会话；稳定 system prompt 不含工程快照或界面语言，每轮独立发送已勾选的上下文与 replyLanguage。现有模型配置与密钥存储继续是唯一配置来源；更改模型设置在 Clear 或显式 Restore 初始化新的 SDK 会话时生效，不在活动写任务中切换。

检查点仅在 SDK completed/idle 与宿主 idle 后请求，由 Qt 使用已有 durable sidecar 权威原子保存。完整 SDK entries/tree/tool pairs 验证由 Node 负责；Qt 存储封闭 envelope、当前 receipt/tool/system/project/conversation 绑定和最终 JSON SHA-256。1 MiB 上限不靠截断历史绕过；失败保留已存在记录，发布后校验失败不承诺旧版本仍在。恢复只初始化内存 SDK 并显示历史，不提交 prompt 或重放原生任务。

Incomplete marker 与旧完成 checkpoint 同一原子文件保存；观察到的 task/pipeline/job/boot 引用有界记录。恢复查询当前 TaskCenter，匹配 boot/job 避免跨进程 task-N 重用；所有已知 active worker 阻止确认。跨应用未找到、foreign 或未落盘窗口明确为 unknown，不假定零执行，不自动重跑。用户确认中断后仅恢复以前的 completed 历史，详见 `conversation-recovery.md`。

集成前真实固定 SDK 的 12 项 checkpoint 数据/分支/压缩恢复测试已通过、0 跳过（`pi-p3-wrapper-draft-test-checkpoint-module.log`），包含恢复初始化新增 0 模型/宿主请求。草稿协议 6 项亦通过；已安装新四模块 wrapper 的整套重跑、Qt/GUI 与可见 Windows 验收尚待完成。这些证据不计作真实 StepFun 推理。

#### P3 确定性退出验证（2026-11-16）

新四模块 wrapper 准备、实际生产 CMake 配置与 PiProduct 组件升级安装通过；完整 SDK receipt 未改变。生产 inventory 要求有序，新增 checkpoint 模块按路径排序，完整性验证保持开启（首次未排序的准备被拒绝，修正后成功，不绕过校验）。独立 Standards / Spec 审查均 0 未关闭项。空 checkpoint 的中断恢复现销毁旧 SDK 运行时；显式 Restore 可以在 host idle 后用当前模型设置创建新 SDK 会话，提示与中文译文一致。

| 最终检查 | 结果 |
| --- | --- |
| 完整 Node / SDK / 安装入口 | 40 项，0 失败、0 跳过，49.169 秒 |
| Python product 打包回归 | 10 项通过 |
| 原生构建及主窗口对象 | 通过；`pi-p3-native-build-{1,2}.log` |
| 原子 checkpoint / marker / execution refs 存储 | 8 用例 / 167 断言通过 |
| Qt checkpoint 协议准入、关联、超时、晚回复和关闭 | 5 / 420 通过 |
| 副驾驶 UI，含恢复查询与不重放 | 16 / 117 通过 |
| Native 对话回归 | 8 / 178 通过 |
| 双语 Native/Pi 真实 Python GUI NDVI | 四组全部通过，1 个生成式 Catch 用例 / 295 断言，0 跳过 |
| 翻译 freshness | 23,891 条，0 unfinished、0 新缺失 |

四组 NDVI 继续核对全部 12 像元、9 有效/4 变化、NoData、CRS、网格、当前 Task Center/DataManager 的资产及血缘。英文 Pi 组额外保存工程绑定、创建中文 Dock 并显式恢复：恢复期间新增模型请求/任务/资产均为 0；新的显式指令携带以前的 assetId 和历史，未再次执行 Python。四组耗时分别 42.909 / 703.962 / 34.767 / 323.295 秒；英文 Pi 包含两次完整 SDK 校验，不能当作模型推理延迟。

旧 wire UI 测试最初仍监听构造时已退休的 LlmStreamingClient，实际 run 已 Completed 而 spy 无回答；现观察当前界面的最终回答并使用公开停止接口，保留严格的 3 次请求、2 次执行及 wire 内容断言。单纯增加等待没有被当作根因修复。首次失败记录保留为 `pi-p3-test_agent_copilot_ui-run{1,2}.log`。

最终日志：`pi-p3-sdk-installed-final-tests.log`、`pi-p3-product-packaging-tests.log`、`pi-p3-native-checkpoint-protocol-summary.log`、`pi-p3-test_conversation_checkpoint_store.log`、`pi-p3-ui-native-final-summary.log`、`pi-p3-ndvi-final-summary.log`、`pi-p3-test_python_agent_gui_delivery.log`、`pi-p3-translation-final.log` 和 `pi-p3-{standards,spec}-review.md`，均位于 `build-logs/`。真实 StepFun、打包后可见审批拒绝/取消、语言重启及最终 Windows 发布继续在 P4/P5 单独验收，不混计为本地模型夹具的结果。

[PR #2069](https://github.com/WindWang2/exp-rs/pull/2069) 已合并为 `fa5495fd7070099eb6512fce92f65e4a63caec38`，本地 master 已同步。合并前远端三条流水线运行中；之后 [Pi Runtime Package](https://github.com/WindWang2/exp-rs/actions/runs/43740929740) 已通过，Python Runtime Package 取消，平台 CI 仍在运行。未宣称远端全部通过。

### P4

正在验证 opt-in 对话指标。复用共享 `sicnu_runtime` 的 UnifiedTrace，只有启用 tracing 的轮次产生 `agent.run.metrics`；Native 也只在该轮显式请求 SSE usage，未启用时保持原请求体。Pi 在现有模型调用预算边界报告 request attempt，包含压缩及失败；指标不拥有执行、重试、审批或资产权限。

统计只含固定状态和数值，不含 profile、endpoint、模型文本、工具内容或凭据。费用固定为 `unpriced/null`，不把 SDK 默认 cost 0 当作实际免费。全局 trace 可能含其它诊断，验证只筛选 metrics 记录，不归档整个 trace。采样语义与未知边界见 `model-validation.md`。本段尚不代表真实 StepFun 或候选 Windows 包已通过。

#### P4 采样代码的本地验证（真实模型尚待）

原生构建与 CMake product 升级安装通过。新真实 HTTP 生命周期测试首次有效复现 SIGSEGV；CDB first-chance 栈及 freed heap 模式定位为 QtNetwork 回调内销毁 client 时，QObject 子树同步释放仍在使用的 QNAM/reply。保留即时 `cancel()`，仅将 manager 脱离父树并延迟回收；原测试没有弱化，readyRead/EOF 两种路径的删除 client、删除 Native runtime、嵌套流的半帧/工具参数完整性全部通过。外层 parser 调用的存活、generation 和 reply 身份守卫继续保留。

| 本地检查 | 最终结果 |
| --- | --- |
| 完整 Node / SDK / 安装入口 | 41 项，0 失败、0 跳过 |
| 指标观察器 | 4 用例 / 43 断言通过 |
| 完整流式客户端 | 29 / 217 通过；包含六条真实 HTTP 生命周期路径（子集 3 用例 / 70 断言） |
| Native 对话，包括 tracing opt-in / usage / 取消和重入 | 12 / 261 通过 |
| 副驾驶界面及恢复回归 | 16 / 117 通过 |
| Pi 进程模型观测事件 schema / run 校验 | 1 / 84 通过 |
| 实际安装 SDK 的 Qt Pi 对话适配器 | 3 / 126 通过，0 跳过 |
| 独立 Standards / Spec 增量审查 | 0 未关闭项 |

日志位于 `build-logs/pi-p4-*`：`sdk-installed-final-tests.log`、`native-build-{1,2}.log`、`native-final-summary.log`、`native-lifecycle-tests.log`、`native-pi-metrics-summary.log`、`native-pi-adapter-summary.log`；首次真实失败保留在 `test_llm_streaming_client-run1.log` 和 `client-crash-stack.log`。这些结果只支持采样代码与确定性契约，不支持真实 StepFun、资源实测或最终 Windows 发布已经完成的结论。

候选包前置复核补齐了结果卡首次加载：明确的“在地图上显示结果”操作将已提交 assetId 交给 shell 的 `ActiveViewHost::displayAsset(id,true)`，复用正常加载、去重和已有双语失败弹窗；显示操作不会重新提交任务或提升资产持久性。编译及主窗口接线对象通过；完整副驾驶 UI 回归为 16 用例 / 130 断言通过，翻译 freshness 仍为 23,891 条、0 unfinished、0 新缺失。日志为 `pi-p4-cardmap-build-{1,2}.log`、`pi-p4-cardmap-final-test_agent_copilot_ui.log`、`pi-p4-cardmap-translation.log`。首次新增断言误查提交前临时路径的失败保留在 `pi-p4-cardmap-ui.log`；最终测试核对结果卡真实 committed 路径及 assetId。

地图服务补测先误用了未重建的旧 Debug 可执行文件，CRT 栈检查停在启动断言；诊断和停止该自有进程后，明确重建目标，再跑完整 ActiveViewHost Data Context 套件通过。日志为 `pi-p4-cardmap-build-3.log`、`pi-p4-cardmap-activeview-rebuilt.log`，没有把旧二进制的结果当作最终源码验证。结果卡增量独立 Standards / Spec 复核均 0 未关闭项，报告为 `build-logs/pi-windows-release-draft/cardmap-increment-review.md`。实际打包后的 shell 首次加载继续由可见验收单独确认。

第一次候选准备被 Python receipt 严格拒绝，未进入编译。只读对照确认现有 stage 的 21 个标准库缓存被旧操作重写，另有一个额外 GBK 缓存；锁定的离线原归档中 21 项字节与原 receipt 完全相同。备份全部差异后精确恢复原字节、隔离唯一额外文件，未修改 receipt，并连续两次完整验证通过。修复证据在 `build-logs/pi-windows-release-draft/repairs/expanded-cache-32d4ae255833-v1/result.json`。这不是重新生成清单以接受漂移，也不代表候选 GUI 或真实模型验收已经完成。

补充审查发现人工拒绝会被同步覆盖成“失败”，并污染 Pi 的会话重置条件。现仅对宿主的 `approval_rejected` 保留已有“已拒绝 / Rejected”状态，原始 `status=error`、不可重试结果仍交给模型；其它错误、取消、终态和令牌清理不变。修复后原生编译、完整 UI 17 用例 / 150 断言、工具宿主 9 / 252、翻译 freshness 全部通过，独立 Standards / Spec 0 未关闭项。证据为 `build-logs/pi-p4-rejection-{build-1,final-test_agent_copilot_ui,final-test_agent_tool_host,translation}.log`。该 focused 测试覆盖共享 Dock/Host 路径，不充当真实 Pi 拒绝后续轮次的证明。

`c60328e03467` 候选的完整 Release 构建及 174 个 PE 文件依赖审计（0 未解析）已经通过；发现上述问题后主动停止其安装归档进程，保留 `stopped-for-review.txt` 和部分目录，不将它当作发布包。下一候选从包含修复的新干净提交重新生成；真实模型、双语重启与最终 master 发布仍待验收。

同一终态呈现复核补齐了取消：只对非成功结果中的宿主 `cancelled=true` 或精确 `errorCode=cancelled` 显示“已取消”，已成功提交的结果仍显示成功。原执行、双终态等待和资产提交逻辑未改。完整 UI 最终为 17 用例 / 160 断言通过（`pi-p4-cancellation-{build-1,final-ui}.log`），保留真实 Task Center 取消断言并新增 Dock idle、卡片/按钮及零输出检查；独立 Standards / Spec 0 未关闭项。三项相关文本直接复用现有正确中文目录，无新增待翻译文本。此前 `20ad6cf02b24` 候选因本次审查修复被源码一致性门禁拒绝，未进入原生构建，保留 `review-invalidation.txt`，不计作发布成功。

跨进程语言恢复复核发现了此前同进程 fixture 的覆盖缺口：QGIS provider 在应用语言安装后构造，描述、参数标题及实际 enum 字符串随语言变化，并进入完整工具 revision。仅更换同进程 Dock 会复用旧 registry，无法证明重启后的绑定仍一致。`1e271e7c126e` Release 增量构建已过，但该候选在安装阶段被主动停止，保留 `stopped-for-language-recovery-review.txt`，不作为发布结果。

修复选择在既有有界宿主投影中按实际 `ProviderAlgorithmAdapter` 类型排除这些本地化契约；常规处理工具箱、全局目录和外部 MCP 仍使用原注册。保留工具的完整描述、schema、enum 和 revision 哈希不变，direct/discovery/workflow 同受当前目录约束。旧目录版本的 checkpoint 继续按绑定不匹配拒绝，不改写历史。新真实子进程英文/中文 registry、实际 GUI Host 目录及严格 checkpoint 绑定回归正在补齐，尚未宣称通过。

该补充回归现已退出：Debug 原生构建通过，工具宿主完整 10 用例 / 370 断言、副驾驶 UI 17 / 160 全部通过。新的完整 shell 测试串行启动独立英文/中文进程，先安装真实双 QM，再初始化 QGIS/providers/AlgorithmEngine 和实际主窗口→Dock→Host；原始 provider schema/enum 哈希不同，而获准目录、revision 和跨进程 Qt store 绑定相同。保留工具的真实 enum 变更仍拒绝旧 admission 和 checkpoint。该新测试 1 用例 / 35 断言通过，51.644 秒，不提交 prompt、任务或资产，不冒充 SDK/cloud 恢复。日志为 `pi-p4-locale-host-build-{1,2}.log`、`pi-p4-locale-green-test_{agent_tool_host,agent_copilot_ui}.log`、`pi-p4-locale-dev-build-2.log`、`pi-p4-locale-fresh-process-tests-1.log`。首次新增搜索断言误把合法模糊匹配判成失败，保留 `pi-p4-locale-final-test_agent_tool_host.log`，最终断言核对所有返回项属于获准目录且不含被排除项。

#### Windows Python 环境身份稳定性

合并前重跑四组合真实 Python GUI 验证时，Native 英文、Pi 英文（含跨语言恢复）和 Pi 中文通过，Native 中文在执行前被 `python.environment_changed` 拒绝。原始失败保留为 `pi-p4-ndvi-current-head-tests.log`，不能算整套通过。只读核对确认随包 3,445 个文件及 managed venv 中 7,365 个带 hash 的 RECORD 项完全一致，未证明文件污染。使用同一解释器构建信息、launcher hash、锁和包清单，仅把 snapshot 的 `platform` 从 `win32-AMD64` 换成 `win32-`，即精确重现旧正常指纹 `c633830f…` 与失败指纹 `36b678d4…`。CPython Windows 的 `platform.machine()` 依赖系统查询并回退到进程环境；过滤后的环境可能没有可用回退值。

Windows 身份字段现由 `sysconfig.get_platform()` 的解释器 ABI 显式映射为原 AMD64 / ARM64 / x86 标签；未知 ABI 拒绝，非 Windows 保留原逻辑。完整 snapshot、ready marker、锁、包版本与审批身份比较均未放宽。正常旧 AMD64 环境保持原指纹，无需重建；旧空值或错误架构的 marker 继续拒绝，不声称自动迁移。依赖库本身仍可能调用系统查询，本修复只消除环境身份对该不稳定结果的依赖。

故障注入实际执行生产 kProbe：旧代码在生成身份时失败（`pi-p4-probe-abi-red-production.log`），修复后通过且与未改动的旧 marker 完全一致（`pi-p4-probe-abi-green-production.log`）。新增 C++ 回归使用真实随包 3.12.16 和已准备环境，覆盖 CPU 环境诱饵、旧 marker、三种 ABI 标签映射、未知 ABI 和锁定包版本漂移；完整运行时选择套件 5 用例 / 49 断言通过，零跳过（`pi-p4-abi-runtime-selection-green.log`）。增量独立审查 0 未关闭项；原生构建与四组合 NDVI 重跑均已通过。Native 英文 / Pi 英文（含跨语言恢复）/ Native 中文 / Pi 中文耗时依次 39.004 / 598.024 / 49.926 / 329.172 秒，295 条断言全部通过、零跳过，日志为 `pi-p4-abi-ndvi-four-way-green.log`。Pi 耗时包含完整 SDK 校验，不当作模型推理延迟；该链路使用本地 SSE 模型夹具及真实随包 Python，真实云端与发布包可见验收仍独立待办。

Release 测试缓存原本关闭 `ENABLE_TESTS`，开启会改变共享 `qgsconfig.h` 并使 1,920 个步骤失去增量缓存，已停止该额外测试构建，改用同一真实 shell 的 Debug 49 步构建完成回归。发布仍使用原 Release / `ENABLE_TESTS=OFF` 配置。独立 Standards / Spec 静态复核无未关闭项；真实 StepFun、可见语言重启、SDK 会话恢复和最终 Windows 发布仍在后续验收中，尚未声明完成。

#### R31-T02 增量验证与 AS-015 / 打包链接顺序修正（2026-11-16，基于 `8f6e97ee92`）

在 `#2068`/`#2069`/`#2070` 合入 `master` 后，R31-T02 补齐了三项独立缺口：
1. **AS-015 端点安全前移至 C++ Pi 启动入口前**：抽取共享静态方法 `LlmStreamingClient::isLoopbackHost()`（支持 `[::1]` 括号去壳及 `127.0.0.0/8`、`localhost`）与 `LlmStreamingClient::endpointSecurityRefusal(baseUrl, hasApiKey, requireStrictHttp)`，`PiConversationRuntime::startSession()`、`PiProcess::start()` 与 Native `buildChatRequest()` 共用同一判定；Pi 路径在复制 `apiKey`、15,000+ 文件校验与子进程 `spawn` 前即拒绝明文非回环 HTTP 或非法 URL（统一返回 `insecure_endpoint`），`AgentCopilotDockWidget` 通过 `statusChanged("insecure_endpoint")` 展示具体拒绝原因并抑制冗余泛型错误卡，且不在未激活会话时锁死重发按钮。
2. **`scripts/prepare_pi_runtime.py::verify_stage` 符号链接遍历顺序修正**：将 `actual_files = file_inventory(prefix)` 移至 `load_locks()` 与 `native_target()` 之前，使其与注释要求一致，在打开任何目标清单或进入平台判断前即拒绝 payload 目录链接/重解析点越界（修复 `test_pi_runtime_packaging.py` 3 项非 Windows 遍历用例，现 14/14 通过；`test_pi_product_packaging.py` 10/10、 `test_python_runtime_packaging.py` 19/19 通过）。
3. **Linux 宿主机 Pi/Python/恢复 E2E 验证**：新增 `test_r31_t02_core`（5 用例 / 254 断言全部通过，含 AS-015 全路径一致性、`AgentToolHost` 单写租约与 `submit_python_separately` 隔离、`ConversationCheckpointStore` `0600`/篡改/中断引用、`ExternalProcess` 边界与 `/usr/bin/python3` GDAL/NumPy 4x3 NDVI `0.5f` 实算）和 `test_r31_t02_gui`（2 用例 / 203 断言全部通过，在 `en` 与 `zh_CN` 真实 `.qm` 下经 Linux 宿主 Node 驱动真实 `pi/product-runtime/{protocol,checkpoint}.mjs` 与 `PrivateSession` 完成 `sicnu.pi/1` 审批、`rs:spectral_index` NDVI 提交与 4x3 像元核对、`agent.run.metrics` 无密钥脱敏观察及 `restoreCheckpoint` + 无重放续聊）。该测试以真实 `protocol.mjs`/`checkpoint.mjs` 配合进程内受控会话夹具替代 Windows Pi SDK 包（未宣称真实 StepFun 模型或 Windows 安装包已实测）；另记录当前 `origin/master` (`8f6e97ee92`) 上既有的 `test_bilingual_delivery_ui` 回归失败（3 用例中 2 项失败 / 6 断言失败，属 `#2068` 改动 `sicnu_zh_CN.ts` 与 Dock 上下文所致），留交 R31-T03 处理。

## SDK 1.5.2 → 1.7.0 升级（pi-sdk-1-7-integration，2026-12-03，基于 `origin/master@c728cf9a80`）

按方案 §7 的"专门 PR 升级"条款执行：锁、制品、补丁、验收一次到位，不自动升级。上游动机：1.6.0 的 undici 8.12.4（GHSA-mqg3-3v4r-cm32 等六条安全公告随产品网络栈发布）、1.7.0 删除 `enableInstallTelemetry`/`PI_TELEMETRY` 并让 `createAgentSessionServices()` 以 `diagnostics` 返回 `models.json` 错误、1.6.1 以 `notices.*` 取代 `showCacheMissNotices`（产品零引用，无需迁移）。供应链值：npm `dist.integrity sha512-opRelA1oq…`、上游 tag `v1.7.0 = fb0fe823539f6d04850f6e34748c01f01f212e1f`、源码归档 sha256 `5b665fc6…`；Node 维持 24.22.3（四版本 engines 均 ≥22.19.0）。AuthContext 补丁锚点在 1.7.0 发行字节中逐字存在（dist d.ts 与 1.5.2 逐字节一致，`source.patch` 哈希不变）；red/green 重做：未补丁闭包在诱饵环境下授权内置 OpenAI（测试失败），补丁闭包通过（0 ambient、注入 resolver 被使用）。

行为适配（全部记录于 `.planning/pi-sdk-1-7-integration/DECISIONS.md`）：

1. **1.7.0 在系统提示 sections 中无条件嵌入会话 cwd**（1.5.2 无）：采集边界现以 `sicnu-product-owned` 令牌清洗 system 消息 sections 中的 owned 路径，与 `header.cwd` 契约一致。
2. **诊断透传**：wrapper 保持 `createAgentSession`（services 路径无法表达自定义 resourceLoader）；`SettingsManager.drainErrors()` 排空后任何 SDK 设置诊断都拒绝会话，`diagnostics()` 暴露有界快照。
3. **checkpoint 版本准入表**：store 接受 `{钉定 1.7.0 → full, 1.5.2 → history-only, 更高语义版本 → checkpoint-newer-than-runtime, 其它 → checkpoint-unsupported-version}`；load 结果新增 `restoreMode`/`migratedFrom`（旧落盘文件读取时按 piVersion 派生，写入时持久化）；拒绝不改写既有记录。旧 SDK 会话树不可能被新 SDK 加载：`parseCheckpoint` 仅接受钉定版本，运行时 `startSession` 对 legacy 检查点以 `checkpoint_history_only` 拒绝。
4. **HistoryOnly 恢复**：`AgentConversationRuntime.restoreHistoryOnly` 只呈现历史（`historyRestored` 信号），零 `startSession` 调用（spy 断言）、零模型请求；Dock 三态文案双语（完整恢复 / 只读历史 / 版本拒绝）。Node 侧 `checkpoint_migrate.mjs`（导出 `migrateCheckpoint`，准入策略由宿主提供）完成 history-only 投影与 `droppedEntries`，8/8 测试通过；不进入已安装产品 payload（四文件 receipt 不变）。
5. **Linux 校验目标**：`vendor/node/runtime.lock.json` 增加官方 linux-x64 归档，`prepare_pi_runtime.py` 支持 tar 提取与 bin/lib 布局解析；Windows 仍是唯一发布目标（C++ verify 与 `SICNU_BUNDLE_PI` 不变）。离线重建 exit 0（16,167 文件全量校验）、relocated smoke exit 0。

**威胁模型（review R2-2）**：运行期收据校验（`pi_process.cpp::verify()` 与 `main.mjs::loadInstallation()`）的边界是"安装树被部分破坏/替换"——同时改写收据与 payload 者等同于安装目录的所有者，属于 prepare/install 时的信任域；那里由 `prepare_pi_runtime.py` 的全量文件收据、`prepare_pi_product.py --verify-install` 与编译期 `SICNU_PI_RECIPE_DIGEST`（七个 recipe 文件）把关。verify→spawn 之间的 TOCTOU 同属该信任域，不扩大运行期校验面。

本地验证：Node/SDK 套件 53/53（0 失败 0 跳过，含 relocated 安装入口真实工具循环）；打包测试 25/25；AuthContext red/green 如上；桥接在隔离 agent dir 下用 1.7.0 CLI 完成 e2e（`pi/test/r40_c_e2e_pi_1_7.test.mjs`，真实 `surface_mcp_host`，用户级 `~/.pi` 快照前后一致）与隔离测试（`r40_c_agent_dir_isolation.test.mjs`）。P4/P5（真实模型、可见 Windows 发布验收）仍按方案归属后续 track，不在本升级内声明。

## SDK 1.7.0 → 1.8.0 升级（pi-sdk-1-8-integration，2026-12-09，基于 `origin/master@2ce21996d4`）

按 1.7.0 节同一升级条款执行：锁、制品、补丁、验收一次到位，不自动升级。上游 1.8.0（2026-12-03）动机与差异（CHANGELOG 全文见 `.planning/pi-sdk-1-8-integration/BASELINE.md` §3）：`pi.appendUsage()` 新 API（运行外用量上报）；`SessionManager.open(path, sessionDir?)` 新签名且默认会话目录改为会话 cwd 的 per-cwd 树（`/new` `/fork` `/clone` 落点变化）；shell 访问器改名（`SHELL_COMMAND_ENV_VAR`）并默认关闭 shell；OpenRouter 图像迁至新 provider。供应链值：npm `dist.integrity sha512-0ZsEDc+/…`、上游 tag `v1.8.0 = 867444aa64f64a5dd69efe74a620530fa5fd37ea`、源归档 sha256 `56f1db29…`；Node 维持 24.22.3（engines 与 1.7.0 同为 `>=22.19.0`）。**AuthContext 补丁面在 1.8.0 的 source 与 dist 字节与 1.7.0 逐字节相同**（dist sha256 与 manifest before_sha256 一致）→ 补丁文件与其哈希零改动，`patches/manifest.json` 仅 upstream 块（版本/commit/tarball/integrity）更新；red/green 在 1.8.0 上重做：未补丁闭包诱饵环境授权 41 个 ambient 内置模型（红），补丁闭包 0 ambient（绿）。

行为适配（决策与审查记录见 `.planning/pi-sdk-1-8-integration/`）：

1. **三处破坏性变更对产品 wrapper 全部 no-op 并有断言**（`pi/product-runtime/test/breaking-changes-1-8.test.mjs`）：会话构造仅 `SessionManager.inMemory`（`SessionManager.open` 零调用 → BC2 不触及）；shell 三重禁用（`noTools:"all"` + `excludeTools` + loadout 硬断言，shell 环境变量访问器零引用 → BC1 不触及）；OpenRouter 零引用（BC3 不触及）。
2. **`pi.appendUsage()` 以隔离接入而非信任接入**（D-009/D-014）：wrapper 装饰 `sessionManager.appendUsage`，记录以 usage 帧可选 `extraUsage` 字段透传（仅 5 键整数 usage；kind/provider/model/note 不出装配层）。extra 计入 metrics 独立字段 `extra_usage_reports`/`extra_tokens`，不并入既有 totals/reports——未使用时快照与 1.8.0 前逐字段一致；不可归因于活动 run 的记录丢弃、无效记录以 `INVALID_USAGE` 停 run；不计入 TOKEN 预算。传输层白名单 + 深度校验（extraUsage 必须恰为 `{usage:<5 键整数映射>}`），metrics 层双重防御。1.8.0 cache-warmer 有内部 `appendUsage` 调用（`kind="cache_warm"`），wrapper 以 `cacheWarming:"off"` 门控；即便开启，cache_warm 用量来自独立请求、归入 `extraUsage` 仍是正确分类而非双计（D-014）。
3. **checkpoint 版本准入表两档移动**：`kPinnedPiVersion=1.8.0`（full）、`kLegacyPiVersion=1.7.0`（history-only），1.5.2 按表落入 unsupported；runtime 与 store 两处常量同步（store :45 注释自身契约）。
4. **版本字面量全量同步**：`PI_VERSION`、`pi_process.cpp` 收据（:265）与握手（:557）、wrapper/checkpoint 协议 fixture、测试夹具（`test_pi_process.cpp` 7 处、`test_pi_conversation_runtime.cpp`、`test_conversation_checkpoint_store.cpp` 准入表、`test_r31_t02_gui.cpp` recipe 锁名+4 处——该守护测试原断言钉死已删除的 1.7.0 锁，不同步必红，D-015）。
5. **桥接对齐**：`pi/` devDependency → 1.8.0；e2e 在隔离 `PI_CODING_AGENT_DIR`（HOME 重定向 + 用户级 `~/.pi` 零写入断言）下用真实 1.8.0 CLI 完成（`pi/test/r41_c_e2e_pi_1_8.test.mjs`、`r41_c_session_dir.test.mjs`，替代 1.7.0 时代的 r40——r40 保留为旧版回归记录，D-007）；`pi/README.md` 新增 `mcp.json` `$schema` 节（MCP `2026-07-28` revision）；研究记录 `docs/research/2026-12-08-pi-1-8-upstream.md`。

本地验证：Node/SDK 套件 66/66（0 失败 0 跳过，文档定稿后复跑确认，含 appendUsage 隔离与 INVALID_USAGE 负例、真实 SDK relocated 工具循环）；打包测试 25/25；AuthContext red/green 如上；no_drift 4/4。C++ ctest、带真实 `surface_mcp_host` 的 r41 e2e 与 `npm test` 数值见 `.planning/pi-sdk-1-8-integration/EVIDENCE.md`（Phase 4/5）。P4/P5（真实模型、可见 Windows 发布验收）仍按方案归属后续 track，不在本升级内声明。

## SDK 1.8.0 → 1.10.0 升级（pi-sdk-1-10-and-fixture-sync，2026-12-16，基于 `origin/master@7d678181cf`）

按方案 §7/§8 的"专门 PR 升级"条款执行：锁、制品、补丁、验收一次到位，不自动升级。上游 1.9.0（12-09）/1.9.1（12-10）/1.10.0（12-11）差异逐段核对（全文见 `docs/research/2026-12-16-pi-1-10-upstream.md` 与 `.planning/pi-sdk-1-10-and-fixture-sync/BASELINE.md` §3）：1.9.x 无破坏性变更；**1.10.0 有 1 条**（codemode `reachesTools` 语义——产品 wrapper 禁用 codemode，对产品面 no-op，GOAL"三段均无 BC"的前提经 Phase 0 复核修正）。供应链值：npm `dist.integrity sha512-9300XHCA…`、上游 tag `v1.10.0 = 23b38e60…`、源归档 sha256 `1545d321…`；Node 维持 24.22.3（engines 与 1.8.0 同为 `>=22.19.0`）；第三方闭包与 1.8.0 逐包同版本，pi-* 全部 1.10.0 + 新增传递依赖 `pi-telemetry@1.10.0`（MIT）。AuthContext 补丁面：**dist `model-runtime.d.ts` 与 1.8.0 逐字节相同（d.ts 哈希零改动）**；`model-runtime.js` 锚点在 1.10.0 恰好一次（before/after 重算），source patch 在 1.10.0 源上干净应用（`upstream_source_sha256=0ef67e91…`、`patched_source_sha256=ceb8653d…`），`dist.patch` 重新生成并 `git apply` 字节闭合；red/green 在 1.10.0 上重做：未补丁闭包诱饵环境红（exit 1）、补丁闭包绿（exit 0）。

行为适配（决策与审查记录见 `.planning/pi-sdk-1-10-and-fixture-sync/`）：

1. **钉定版本单一来源**：`pi/product-runtime/version.mjs`（#2403 引入）= 唯一字面量（1.10.0）；`CHECKPOINT_PI_VERSION = PI_VERSION`（import 接线）、`pi_process.cpp` 收据（:265）与握手（:557）字面量同步；wrapper 注释中三处 `1.8.0` 字面量改写（protocol/controlled-session/checkpoint）。
2. **checkpoint 两档准入表移动**：`kPinnedPiVersion=1.10.0`（full）、`kLegacyPiVersion=1.8.0`（history-only），1.7.0 及更早按表落入 unsupported（store 与 runtime 两处常量 + C++ 期望表：newer 组改 `1.10.1`/`9.0.0`，demoted 组加 `1.8.1`/`1.8.0`/`1.7.0`；Node 侧 `checkpoint_migrate` 期望表同步）。该两文件在 GOAL 字面写范围外，移动由文件注释自身契约（"pinned value must move together with pi_process.cpp and the vendor lock"）与"升级不完整不得出 PR"约束强制，记 D-008。
3. **#2403 四处漏改修复**（master 既有缺陷，本 track 发现并修复）：`prepare_pi_product.py` `PRODUCT_FILES` 与 `main.mjs` `loadInstallation()` expected 清单加 `version.mjs`（否则产品 staging 缺文件启动即崩 / 五文件 receipt 被拒）；`protocol.test.mjs` 两处 + `checkpoint-protocol.test.mjs` 一处夹具拷贝列表加 `version.mjs`（否则 init-EOF 测试在纯净 master 上即红）。
4. **验收夹具版本解耦**（Mission 核心债）：驱动 `scripts/pi_p4_acceptance.py` 运行时正则读 `version.mjs` 的 `PI_VERSION` + JSON 读 `vendor/node/runtime.lock.json` 的 `node_version`（读取失败 = usage 错误，无静默默认）；C++ 夹具经 CMake configure 读同两源注入 `SICNU_PI_SDK_VERSION`/`SICNU_PI_NODE_VERSION`（unparsable 即 FATAL_ERROR；`CMAKE_CONFIGURE_DEPENDS` 钉定两源）；夹具锁名改为 vendor/pi 内"恰好一个 `pi-*-runtime.lock.json`"派生；JS 夹具从 staged receipt 运行时取 `pi_version`/`node_version`；驱动新增 evidence 交叉断言（`evidence.pi_version != 驱动钉定值` → 该次 run 判败）。
5. **外部桥接 pending namespace**（R42-C，1.10.0 新 API）：`exp-rs-spatial.ts` 在服务端 spawn 前声明 `{ name: "exprs" }` 命名空间，注册完成 resolve、启动失败 reject 携带原因（≤1.9 CLI 可选调用跳过）；`exprs_status` 三态报告；`r42_c_pending_namespace.test.mjs`（真实 1.10.0 loader 语义四断言 + codemode `pendingNamespaceOf` 命名契约缺口可执行化）与 `r42_c_e2e_pi_1_10.test.mjs`（真实 CLI × 真实 `--mcp` host × 隔离 agent dir，resolved 与 rejected 双路径）。**如实记录**：codemode 严格 `__` 前缀等待对现 `exprs_` 工具名不触发（`mcp_bridge.ts` 归 05 track，改名留作后续协调）；r41 两测试保留为 1.8.0 冻结记录（devDependency 升版后诚实 skip）。
6. **桥接 devDependency**：`pi/package.json` → `@earendil-works/pi-coding-agent@1.10.0` 精确版本（lock 同步）；`pi/README.md` 增 pending namespace 节与命名契约缺口说明。

本地验证：Node/SDK 套件 69/69（0 失败 0 跳过，含 relocated 安装入口真实工具循环）；Python 打包 25/25；AuthContext red/green 如上；离线重建 exit 0 且与在线 receipt 16,265 文件逐字节一致；`--verify-install` 组合前缀通过。C++ ctest、夹具路径验收重跑与 `npm test` 数值见 `.planning/pi-sdk-1-10-and-fixture-sync/EVIDENCE.md`。P4/P5（真实模型、可见 Windows 发布验收）仍按方案归属后续 track，不在本升级内声明。

## SDK 1.10.0 → 1.11.0 升级 + Windows 探针修复 + 原生运行时响应上限（pi-sdk-1-11-and-probe-readiness-202612，2026-12-24，基于 `origin/master@8de0c23f44`）

按"专门 PR 升级"条款执行：锁、制品、补丁、验收一次到位。上游 1.11.0（2026-12-21）CHANGELOG 无 Breaking Changes 节（全文见 `docs/research/2026-12-23-pi-1-11-upstream.md`）；与产品相关的上游变化：`ModelRuntime.dispose()`、`ToolDefinition.directCallError`（可选方法）、`models.json` classifier/image 类型。供应链值：npm `dist.integrity sha512-fbrXgeta…`、上游 tag `v1.11.0 = 968e93846beaa5c881d32ed95dd8b7be072e323f`、源归档 sha256 `3055d38d…`；Node 维持 24.22.3（1.11.0 engines `>=22.19.0`）；依赖闭包差异仅 `minimatch 11.0.9→11.0.13` 与 7 个 pi-* 工作区包（lock 闭包 121 包，notices 重算）。AuthContext 补丁面：**7 个锚点在 1.11.0 dist 中逐字节一致且各恰好一次**（`AuthContext`/`authContext` 上游 0 命中），manifest 全部 before/after 哈希重算，source/dist patch 重生成；red/green 在 1.11.0 上重做：未补丁闭包诱饵环境授权 39 个 ambient OpenAI 模型（红，exit 1），补丁闭包 0 ambient（绿，exit 0）。

行为适配（决策与审查记录见 `.planning/pi-sdk-1-11-and-probe-readiness-202612/`）：

1. **钉定版本单一来源同步**：`version.mjs`（1.11.0）、`pi_process.cpp` 收据（:265）与握手（:561）字面量；`prepare_pi_runtime.py` 两处锁名；`PiRecipe.cmake` 陈旧的 `pi-1.8.0-runtime.lock.json` 引用（master 既有缺陷，本 track 顺带修正）。
2. **`ModelRuntime.dispose()` 不接入**（D15）：产品会话模型无退役点（每 controlled session 一个 runtime，恢复=新会话=新 runtime，`refreshOnCreate:false`+`allowModelNetwork:false` 无后台刷新）；上游 dispose 语义以新 Node 测试 `model-runtime-lifecycle.test.mjs` 钉定（创建 / dispose resolve / 进行中凭据写入不丢 / dispose 后 refresh 报 aborted / 幂等）。
3. **`directCallError` 产品不可见**（D16）：host 工具为普通 ToolDefinition，codemode/deferred/mcp 全在 `EXCLUDED_TOOLS`，未实现该可选方法时回退 `Tool <name> not found`（与 1.10.0 相同）→ 不补测试。
4. **Node 测试夹具版本单一来源收口**（D13）：protocol/checkpoint-protocol/checkpoint-redaction/breaking-changes 四个测试的 "1.10.0" 字面量改为 import `PI_VERSION`/`CHECKPOINT_PI_VERSION` 或由 `pinned` 派生（migrate newer 列表 patch+1/minor+1/2.0.0）——下次升级夹具零改动；Node 套件必须以 staged node 24.22.3 运行（`main.mjs` 校验 `process.versions.node`，D14）。
5. **Windows 探针 fail-closed 修复**（03 track O1/O2/O3/O4）：`.ps1` delivery 前以 `test_python_agent_mvp.exe` 预置 relocated managed-env（等价 `.sh` 的 prepare env 集）；Catch2 filter 单一来源为无逗号通配前缀；`SICNU_TEST_REQUIRE_PI=1` 强制 + 精确四图清单 fail-closed；`platform` 字段按宿主取值（`Get-HostPlatform`）。`-SelfTest` 入口在 pwsh 宿主执行四断言；`test_pi_p5_probe_schema` 新增 SECTION 静态锁定全部不变量（非 Windows 宿主的持久守卫）。`.sh` 零改动（delivery 负载字段未变，schema 对齐自动成立）。
6. **#2847 原生运行时响应上限**（issue 认领，本 track）：`NativeConversationRuntime` 单次模型响应新增聚合字节上限（content+reasoning，默认 16 MiB）与总 wall-clock deadline（默认 10 分钟，每请求重置）；超限走 typed 终态（"exceeded its aggregate size limit." / "exceeded its total time limit."），在传输解析栈内只记录错误并 cancel，终态经事件循环 settle（不 reentry）。`SICNU_NATIVE_RESPONSE_MAX_BYTES`/`SICNU_NATIVE_RESPONSE_DEADLINE_MS` 环境覆盖沿用 `SICNU_LLM_TRANSFER_TIMEOUT_MS` idiom（正整数生效）。回归 `tests/test_native_conversation_runtime_limits.cpp`：合法 2 MiB 分片响应逐字节送达不截断 / 1 KiB 预算下混合流超限 typed 失败且无二次请求 / 200 ms deadline 终止 stall 流。

本地验证：Node/SDK 套件 69/69（0 失败 0 跳过，staged node，含 relocated 安装入口真实工具循环）；Python 打包 25/25；离线重建 exit 0 且两 stage 逐字节一致；`--verify-install` 合并前缀通过；AuthContext red/green 如上。C++ ctest（含 limits 与 probe schema）、P4 本地服务驱动与 dev 四组合重跑、Windows 探针静态自测数值见 `.planning/pi-sdk-1-11-and-probe-readiness-202612/EVIDENCE.md`。Windows 实跑与真实云端 P4 仍 `not-executed`（无 pwsh、无凭据），默认后端保持 Native。

## 验收矩阵 partial 行补齐 + 四个后续项 + Windows 一键验收（pi-acceptance-partial-rows-202612，2026-12-28，基于 `origin/master@12906c22f3`）

本 track 不改变默认后端、不升级 SDK、不使用 CI；所有结论来自本机命令。矩阵四个 GOAL 级 partial 组（矩阵中五个行 id：`default_enforcement`、`host_authority`、`approval`、`cancel_fault`、`regression`）现在有逐子项执行入口 `python scripts/pi_p4_acceptance.py --row <row>`，报告 schema `sicnu.pi-acceptance-row/1`，`--preflight --json` 把同一结果并入 `sicnu.pi-acceptance/1` 的向后兼容 `checks[]`。本机实跑结果：5/5、6/6、9/9、8/8、6/6 全部 passed，五行 verdict 均为 passed；这不是把旧静态 prose 改判，而是每行都有新命令、退出码与 `build-logs/pi-acceptance/rows/<row>.json` 锚点。`host_authority`/`regression` 的 visible 证据由真实 `RsJobPanel`、结果卡点击、画布渲染、双语错误弹窗和第二进程 reopen 组成；截图经过尺寸/通道/空白/重复内容 oracle，facts JSON 只投影布尔、标题、状态和进度，不带路径或模型文本。

每个新增子项检查都有负向实验记录（`build-logs/pi-acceptance/negative/`，34/34 sensitive）：可复制 Node seam 用复制树真实变异（AuthContext/resource loader/endpoint validation/bridge wait-cancel/surface drift），visible facts/process-scan 用变异副本，已经包含敌意输入的原生 harness 用“同二进制 + 不匹配过滤器/不可能 Node 测试名”证明 acceptance parser 不会把空证据当 pass。截图 oracle 另有空白图与重复图两次实验，控制证据通过、变异证据失败。行结果携带输入指纹并只在其与当前驱动/测试/二进制/stage receipt 一致时并入矩阵；visible suite 按行隔离。`python scripts/pi_p4_acceptance.py --negative <row>:<check>` 可单独重跑；exit 0 的含义是“变异被捕获”。

四个 #2988 后续项均已闭合：

1. `ActiveViewHost::displayAsset` 在成功入层并设置 extent 后统一调度画布刷新；画布指针以 `QPointer` 跨越 `addLayer` 的嵌套信号处理，避免对象提前销毁后的悬垂刷新。visible harness 删除了调用方补刷 workaround。新回归 `test_active_view_host_refresh` 先在未修源码上红（首次 render 未调度，exit 42），修复后绿，`ctest -R test_active_view_host_refresh -j1` 1/1 passed。
2. Python runtime inventory 现在排除 `__pycache__`/`.pyc`；旧收据中的派生 bytecode 项按同一规则过滤，源文件与 payload 哈希不放宽。`tests/test_python_runtime_packaging.py` 22/22 OK，现有 stage `--verify-stage` exit 0；测试同时证明篡改源文件仍失败、运行时重写 bytecode 不使 stage 变脆。
3. `pi/README.md` 的版本叙述更新为 r46 / 1.12.0；旧句 `r44 pins the current 1.11.0` 零命中。
4. 两个发布探针表单的 release-build 预算改为宿主自适应并真正执行上限：90 分钟基数 + load/free-memory 主导延长量，硬上限 150 分钟；Linux 在 deadline 终止 cmake/ninja 进程组，Windows 用 `taskkill /T /F` 终止进程树，不再是事后计时。reused/full build step 都记录 `budget_minutes`、`budget_base_minutes`、`budget_extension_minutes`、`host_load1`、`host_cpu_count`、`host_mem_available_mb`。`test_pi_p5_probe_schema` passed，静态字段比对 `missing_sh=[] missing_ps=[]`；报告中的 ZIP/截图/visible evidence 路径也统一 `<repo>`/`<home>` 去标识化。

Windows 一键 lane 为 `scripts/dev/run_pi_windows_acceptance.ps1`：三 stage 准备/验证 → `pi_p5_release_probe.ps1` → `pi_p4_acceptance.py --preflight --json` 输出矩阵；探针退出码不被后续矩阵步骤吞掉。Linux 宿主无 pwsh，未冒充 Windows 实跑；静态/参数/顺序/ schema 断言 `STATIC_EXIT=0`，记录为 `verified-on: static`。

`P4 真实云端采样` 仍 `not-executed`：凭据角色在本机不存在（presence-only，不打印值），不以本地 OpenAI 兼容服务冒充真实云端。Windows offline/relocation 形态仍 `not-executed-on-this-host`。因此方案 §10 双条件仍不满足，`default-flip: not-executed`，默认后端保持 Native。

边界如实记录：本 track 的提交不包含 open PR #3003 的 master-red hotfix 文件；为了在本机编译 GUI 验收二进制，hotfix 曾作为未提交的本地 overlay 应用。所有矩阵行都在该 overlay 存在时构建/执行；最终 PR diff 只含本 track 文件，#3003 合入后 overlay 变为 no-op。该限制与全部命令/退出码见 `.planning/pi-acceptance-partial-rows-202612/EVIDENCE.md`。

## MCP HTTP 网络形态（`zcode/mcp-http-network-posture-202612`，2026-12-30，基于 `origin/master@08653f39d8`）

ADR 0223 兑现 #3017 正文「后续项」四项，**默认姿态逐字不变**（既有 bridge/auth/sessions/entry 与 r45、r47、no_drift 零改动通过）：

1. **每令牌作用域（WP A）**：令牌文件多行化（≤ 64 行；`<token>` = full / `<token> <scope>`，scope 关键字大小写敏感）；单行文件语义逐字保留（先严格解析 `<token> [full|read-only]`，失败回落整文件旧契约，拒绝措辞不变）；只读面 = 固定六方法 + `tools/call` 按 `kReadOnlyTools` 过滤（`spatial:raster_inspect` / `spatial:vector_inspect` / `spatial:list_models`，依据表在 track BASELINE §3）；越权 → JSON-RPC `-32003`（消息含条目名与 read-only；`-32001` 已被 mcp_resources 的 resource-missing 类型化错误占用——复核 #1 修正），会话保持，通知静默丢弃（`m_initialized` 由 initialize 置位，生命周期不受影响）。
2. **不重启轮换（WP B）**：令牌文件 (mtime, size) 指纹探测（每来源 ≤ 1 次/秒，请求到达触发）；变化即全契约重读，新令牌当次请求生效；被移除令牌按原作用域保留 `--mcp-http-token-grace` 秒（默认 300，0 = 无），期满统一 401；非法重写保留旧令牌表 + 无令牌字节告警。内存来源（`SICNU_MCP_HTTP_TOKEN`）永不轮换。
3. **每客户端上限与节流（WP C）**：`--mcp-http-max-sessions-per-client`（0 = 跟随全局，默认姿态跳过检查）；pre-auth 连接槽按来源封顶 `kMaxConnectionsPerClient = 8`（总 16），超限与总溢出一律 503 + `Retry-After: 1`；`McpHttpThrottle`（Qt-free、注入时钟）连续鉴权失败延迟 0/100/200/400/800/1600/2000 ms（单调不减、上限 2 s），成功即清零；401 经 `QTimer::singleShot` 排队应答——绝不阻塞事件循环。节流键 = socket 对端地址，不解析代理头；表界 1024 来源（先淘汰空闲 > 60 s，再清空——弱化而永不锁死）。
4. **远程 Origin 允许清单与 CORS（WP D）**：入口仅对"非回环 host + 令牌来源"接受 `--mcp-http-allowed-origin`（回环或无令牌启动即拒）；桥内再强制清单 ⇔ 令牌；wire 上清单配置后 Origin 按 RFC 6454 序列化逐字节精确匹配（大小写敏感、尾斜杠/缺省端口/`null` 不匹配），允许者响应带 `Access-Control-Allow-Origin: <该 Origin>` + `Vary: Origin`（POST/GET-SSE/DELETE 统一），清单外维持 403 且无 ACAO；OPTIONS 预检仅清单配置时于鉴权前应答（204 + Allow-Methods/Headers/Max-Age）；**任何响应不含 `Access-Control-Allow-Credentials`**。无清单时全部路径与 ADR 0222 逐字相同。

测试：`test_mcp_http_auth` 14（+5 作用域）、新 `test_mcp_http_network_posture` 11（作用域 wire、轮换+2 s 宽限、非法重写保留、假时钟节流序列+wire 时序、每客户端会话上限（127.0.0.1 vs 127.0.0.2 源绑定模拟双来源）、每来源槽 503+RA、Origin/CORS 全形状）、`test_mcp_http_entry` +4（旗标门）、r48（新，真进程 e2e）+ 验收矩阵新行 `mcp_http_network_posture`（`--row` 与 `--preflight --json` 双路径，负例 `embedded-hostile` 空证据过滤器）。进程内 47/47、r45/r47 fail 0、no_drift exit 0（详细数值与调试修复记录在 `.planning/mcp-http-network-posture-202612/EVIDENCE.md`）。范围外（OUT_OF_SCOPE 登记）：TLS 终止、OAuth/Resource Server、`resources/subscribe` 网络化推送、Pi 默认后端切换、Pi 桥客户端的 loopback 限制。

## MCP HTTP TLS 与通知推送（`zcode/mcp-http-tls-and-push-202612`，2027-01-01，基于 `origin/master@f4ac91982`）

ADR 0225 兑现 #3017/#3024 正文共同留下的「后续项」两项（T1 传输加密、T2 通知推送网络化），**默认姿态逐字不变**（不给新参数：监听仍是明文回环 `QTcpServer`、桥传输仍是 `http://`；`test_mcp_http_*` 既有用例 ADDITION-only、r45 两处期望值随交付语义同步（WP-B：`https://` 从 wrong-scheme 拒绝移为接受断言；WP-C：method log 加入 `GET /mcp`——桥现在为每个 HTTP 会话开 GET SSE 流，DECISIONS D-11）、no_drift/bridge_parity/r43 锚点全部完好）：

1. **进程内 TLS（WP A）**：`McpHttpTlsServer`（`src/agent/mcp_http_tls.{h,cpp}`，登记于 `src/agent/CMakeLists.txt` 的 sicnu_agent_core——gate 8 保持 `src/app/CMakeLists.txt` 零改动）在 `incomingConnection` 接入即升级 `QSslSocket`：握手完成才入 pending 队列——明文接入、坏握手、超时（10 s 常量）全部到不了 HTTP 解析层，逐连接 abort、监听不倒。策略固定：TLS ≥ 1.2、ALPN 只通告 `http/1.1`、无客户端证书。`--mcp-http-tls-cert/key`（必须成对）；私钥文件走令牌同一 owner-only 契约（`mcp_http_tls.cpp` 内置探针逐字镜像令牌规则——auth 核心在另一链接闭包，跨库复用会让 `libsicnu_agent.so` 符号未解析，DECISIONS D-2）；过期证书 / `QSslSocket::supportsSsl()` 为假 → listen 类型化拒绝；密钥/证书不匹配不做 listen 期预检（Qt 无私钥→公钥比对），由后端逐握手 typed 拒绝、监听不倒。`--mcp-http-allow-plaintext`：非回环明文绑定未给即拒（措辞点名两种解除方式）、给了放行 + 入口 stderr 一句告警（network-boundaries 残差 R4 就此关闭，该旗标成为新的显式残差）。
2. **桥接侧 TLS 客户端（WP B）**：传输从全局 `fetch` 迁到 `node:http`/`node:https`（内置模块；`agent: false` 每请求一连接——默认 keep-alive 池把服务端已关 socket 的复用放大成 "socket hang up"）；`https://` 即 TLS（loopback 规则与 scheme 无关，客户端仍只收 loopback——#3024 既有限制延续）；`EXP_RS_MCP_HTTP_CA_FILE` 构造期一次读取 + X509 校验，缺失/不可解析 → 类型化 `HTTP_CA_INVALID` 且零请求发出，绝不回退系统信任；主机名与链校验常开。
3. **通知推送网络化（WP C）**：HTTP 会话 initialize 后桥开一条同端点 GET SSE 流，帧解析后**无 id 的 JSON-RPC 帧进 `onNotificationFrame`**（与 stdio 完全同路的背压队列/排空/异常遏制）；服务端 `writeSseEvent` 加每会话单调 `id:`（1 起），`handleGetSse` 接受 `Last-Event-ID` 原样记录（**无积压、不补发**——文档写明）；断流按 250 ms×2、上限 30 s 退避重连并携带 `Last-Event-ID`；DELETE/404/stop/重新握手 → 关通道且零重连。会话隔离由既有 `test_mcp_http_sessions` 用例与 r49 双覆盖。

测试：新 `test_mcp_http_tls`（握手往返、明文接入被断且无 HTTP 响应、缩短上限的握手超时、过期证书、权限过宽私钥、半对拒绝、非回环明文守卫、默认姿态不变——openssl 即时自签材料、缺 CLI 类型化跳过）、`test_mcp_http_bridge` 追加事件 id 用例（ADDITION-only）、r49（新：假 TLS 服务器 8 用例 + 真实进程 TLS e2e）+ 验收矩阵新行 `mcp_http_tls_push`（`--row` 与 `--preflight --json` 双路径，负例 `embedded-hostile` 空证据过滤器）。Node 侧 r45/r47/r48/r49、no_drift、resources_subscribe_bridge、bridge_parity、r43 全绿（详细命令与退出码在 `.planning/mcp-http-tls-and-push-202612/EVIDENCE.md`）。范围外（OUT_OF_SCOPE 登记）：OAuth/Resource Server、证书自动轮换、HTTP/2、桥接客户端非回环端点、Last-Event-ID 可靠补发。

## MCP HTTP 无头执行与远程端点（`zcode/mcp-http-headless-execution-remote-202701`，2027-01，基于 `origin/master@579f062b28`）

ADR 0227 兑现 #3037 正文顶部的诚实申报与「后续项」：无头 HTTP 会话的执行面、`run_workflow` 文档化样例收敛、桥接侧非回环端点、推送的真实一腿。**默认姿态**：HTTP 监听/鉴权/作用域/轮换/上限/节流/TLS 语义零改动，`test_mcp_http_*` 既有用例体零改写，桥传输仍是单实现（no_drift 锚点完好）；两处增量已显式申报——(a) `--mcp-http` 新增 SIGINT/SIGTERM 优雅退出（原先默认信号处置直接杀进程，走不到排空链）；(b) `handleOutputAssetAdded` 延后查录是两形态共享修复，stdio 订阅者也会收到原先丢失的 `created` 推送（stdio 工具应答、JSON-RPC 分帧与准入不变）：

1. **无头执行面与退出排空（WP A）**：两宿主形态逐项对照（track BASELINE §3/§4）证明 `--mcp-http` 早已装好与 stdio `start()` 相同的执行依赖，#3037 期「永不完成」在修复后的主干上不复现（HTTP 与 stdio 同请求均约 2 s 到达类型化 completed、状态载荷一致），根因如实记为不可重建（断裂窗口从未完整编译属推断）；交付改为测试钉住。会话内进度按任务 id 绑定到本实例 `m_progressSubscriptions`（progressToken）并经本实例 SSE 推送，取消按本实例 rpc-id 映射解析，输出通知按本实例 `m_outputSubscriptions` 投影。退出触发：`--mcp-http` 段新增 SIGINT/SIGTERM self-pipe + `QSocketNotifier` → `app->quit()`（二次信号恢复 `SIG_DFL` 立即终止），使 `exec()` 之后的共享排空链（`TaskCenter::shutdown()` 取消全部在途 + 引擎有界 join 默认 5 s、超时取消强结）在真实进程可达，正常排空退出码 0。会话 `DELETE` 不取消其在途任务（任务留在进程级 TaskCenter 继续执行）。新增 `src/app/main.cpp` `--mcp-http` 段与 `src/agent/mcp_server.cpp` 两处改动均在 Write scope 内。
2. **`run_workflow` 样例（WP B）**：校验器保持 fail-closed（step `id` 必填——DAG 引用与 checkpoint 恢复依赖）；文档化样例 `data/pipelines/ndvi_smooth.json` 补 step id、改 workspace 相对路径并以 `$ndvi.output` 占位符交接建立 DAG 边，`data/pipelines/README.md` 写明契约；样例在无头 HTTP 会话 ≤30 s 收敛（r50 用例，提交样例原文，仅按 README 准备 `input.tif`）。
3. **桥接侧远程端点（WP C）**：`parseHttpEndpoint` scheme 感知——`http://` 维持 loopback-only；非回环 `https://` 在设置了 `EXP_RS_MCP_HTTP_CA_FILE` 时接纳（文件缺失/不可解析在构造期类型化失败 `HTTP_CA_INVALID` 且零请求；固定 CA 是命名主机可信的唯一依据；主机名/链校验照 node:https 默认规则，无白名单、无绕过开关；回环 https 无 CA 仍走默认信任库属 ADR 0225 既有行为）；非回环 https 缺 CA 类型化拒绝且零请求。取代 **ADR 0225 Decision 3** 的桥客户端双 scheme 回环裁定（源自 tls-and-push D-8，0225 已加前向指针）。`docs/headless/README.md` "always binds 127.0.0.1 / refuses any non-loopback bind" 漂移句删除（`--mcp-http-host` 自 #3017 已存在）。
4. **端到端真实一腿与推送缺陷修复（WP D）**：发现并修复真实缺陷——`OutputCommitter::commitImpl` 先 `registerSource`（同步发 `assetAdded`）后 `attachDerivationRecord` 写派生记录，而记录快照需要治理镜像行与 provenance 任务引用 → 事件时刻查录落空、通知丢失（实测修复前 0 条通知，修复后收到精确 uri 的 `notifications/resources/updated` + `list_changed`）。`handleOutputAssetAdded` 将查录延后一个事件循环轮（`Qt::QueuedConnection`，context 为会话实例；DataManager 线程亲和拒绝跨线程调用，保证提交栈已回到事件循环）。新 `pi/test/r50_headless_execution_e2e.test.mjs`（10 用例：4 端点准入 + 回环执行腿 + 非回环远程执行腿 + 在途 SIGTERM 排空退出 0 + stdio/HTTP 载荷结构对照 + 文档化样例收敛 + 只读令牌拒绝，令牌与证书全部测试内生成）。验收矩阵新行 `mcp_http_headless_execution`（`required_tests` 与用例全名精确一致，`--row` 实跑与 `--preflight --json` 双路径）。进程内路径由新 `test_mcp_http_headless_execution`（5 用例：执行+落地 ≤60 s、双会话各自 progressToken 进度与结果隔离、只读拒绝 `-32003` 且任务数不变、带 1.5 s 安全点延迟的慢取消任务排空有界 ≥1.4 s 且 ≤5 s、真实 commit 后收到 `kind:"created"` 的 SSE JSON-RPC 帧）钉住。
