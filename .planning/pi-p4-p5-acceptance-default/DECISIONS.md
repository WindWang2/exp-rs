# DECISIONS — pi-p4-p5-acceptance-default

每条记录：决策、备选项、采纳原因、影响。autonomy=full 下本文件即"呈现选项并选默认"义务的履行记录。

## D1 — 03 未合入：按 SDK 1.5.2 常量执行（2026-12-03）

- 备选：(a) 等 03 合入后再启动；(b) rebase 到本地 `zcode/pi-sdk-1-7-integration`（`10ee82ff46`）；(c) 按 GOAL 备选路径以 1.5.2 常量先执行。
- 采纳：(c)。远端不存在 `origin/zcode/pi-sdk-1-7-integration`；rebase 到仅存在于本地的分支会使本 track 的 PR 携带 03 的全部提交并耦合其命运；GOAL 明文允许该备选。
- 影响：所有 receipt 校验、探针与文档按 `pi_version 1.5.2` / `node_version 24.22.3` 执行；每个结果行标注 SDK 1.5.2。03 合入后其 1.7.0 pin 需要一次后续验收（不在本 track 内）。

## D2 — 写范围不剔除（2026-12-03）

- `tests/CMakeLists.txt` 与开放 PR #2252/#2245 行级重叠：本 track 在该文件只做行级追加（新测试注册 + 两个 compile definition），不改动 PR 涉及行；rebase 时冲突面小，保留在写范围。
- CMake 安装/CPack 规则：现有 `cmake/PiRuntime.cmake` / `cmake/Bundle.cmake` 已覆盖 Pi 组件与打包；除非搬迁验收暴露缺口（本机无法执行搬迁验收），不触碰根 CMakeLists.txt（规避与 #2247/#2243 的重叠）。
- 11 个开放 PR 无一覆盖 Mission ≥ 50%，不触发停止条款。

## D3 — 构建入口（2026-12-03）

- GOAL 写 "development preset `build-dev`"；`CMakePresets.json` 实际无 `build-dev` preset，开发用 Debug preset 名为 `dev-default`（binaryDir = `build-dev`）。采纳 `cmake --preset dev-default`（与 GOAL 意图一致：Debug + ENABLE_TESTS=ON 的开发构建）；构建显式 `cmake --build build-dev -j2`（GOAL 硬约束 -j2 基线，preset 内 `jobs:1` 不采用）。
- 配置附加变量（复刻主 checkout 既有构建缓存，全部本地资源、无网络）：
  - `-DOpenCV_DIR=.../main/.scratch/ui-build-deps/opencv/usr/lib/cmake/opencv5`
  - `-DCMAKE_BUILD_RPATH=.../main/.scratch/ui-build-deps/opencv/usr/lib`
  - `-DFETCHCONTENT_SOURCE_DIR_PYBIND11=.../main/build-dev/_deps/pybind11-src`
  - `-DFETCHCONTENT_SOURCE_DIR_CATCH2=.../main/build-dev/_deps/catch2-src`
- 原因：Autonomy #5 禁止下载；FetchContent 直连 GitHub 属网络获取。复用本地 FetchContent 缓存（Catch2 fa43b774 与 pin 完全一致）与预置 OpenCV 树。
- 记录：configure 需要三次尝试（configure-1 无 OpenCV 失败；configure-2 复制 subbuild 缓存路径不一致失败；configure-3 SOURCE_DIR 覆盖成功/失败见 EVIDENCE Phase 0）。

## D4 — `build-logs/` 本地排除（2026-12-03）

- 备选：(a) 向 .gitignore 加 `build-logs/`；(b) 用 `.git/info/exclude` 本地排除。
- 采纳：(b)。GOAL runbook 第 2 步对 .gitignore 的修改仅授权 planning 白名单；`build-logs/` 是台账惯例中的本地证据目录（方案第 7 节称"忽略的 build-logs/"），保持其不入库。

## D5 — P4 真实采样的密钥环境变量（2026-12-03，2026-12-03 复核修订）

- 事实：`llm_config_manager` 不从环境变量读密钥（keychain + QSettings）；GOAL 的"变量名从 llm_config_manager 读出"探测对象只有 keychain 开关变量（`SICNU_LLM_KEYCHAIN`/`SICNU_LLM_KEYCHAIN_TIMEOUT_MS`）。
- 决策：本 track 真实采样使用自定义凭据/端点/模型环境变量（命名规则：`SICNU_PI_P4_` 前缀 + 用途；具体名称只写在代码与脚本内，计划文档一律以"D5 命名规则"代称——变量名含敏感字样，会命中脱敏扫描模式）。脚本只探测存在性，值经 `LlmConfigManager::setActiveProfile` 注入产品配置来源（产品既有通道）。
- 残余边界（对抗审查 #2 指出，如实记录）：测试进程禁用 keychain 时，注入的 profile 会明文写入被重定向的进程本地 settings 存储（QTemporaryDir，进程退出即删）。测试运行结束前以空白 profile 覆写该存储；崩溃残留仅限该进程本地临时目录。文档措辞已由"绝不落盘"修正为上述精确描述。
- 本机探测（2026-12-03）：三个变量均 UNSET → `P4-REAL status: not-executed`（除非 track 后期出现密钥）。

## D6 — P5 探针的宿主 guard（2026-12-03；复核修订：撤回无证据声明）

- 事实：本 Linux 主机无 pwsh（`which pwsh powershell` 均未找到）、无 MSVC/dumpbin/CRT；探针全链路仅可在 Windows 执行，guard 路径因此**在本机也不可运行**（guard 本身需要 pwsh 解释器）。
- 决策：`scripts/pi_p5_release_probe.ps1` 按 Windows 交付全功能实现（复核后修正 4 个 P1：`bin\sicnu_geo_rs.exe` 直查、`-TestBuildDir` 测试宿主目录（Release 树 `ENABLE_TESTS=OFF` 无测试二进制）、隔离探测改经 `Start-Process -Environment` 测量子进程真实 PATH、交付切换为四组合打包运行时路径并如实标注 harness 来源）；脚本入口按平台/解释器 guard——非 Windows 或非 pwsh≥7.4 写出 `executed:false` 报告并以退出码 3 结束。
- 取证状态：**guard 路径设计完成，本机未执行**（无 pwsh）；gate 4 的 exit 0/2 标注 `not-executed`。不存在也不声称存在 guard 运行报告——早期措辞"附 guard 运行证据"有误，已撤回（对抗审查 #2 发现）。

## D7 — Python NDVI oracle 的宿主映射（2026-12-03）

- 事实：`python_environment.cpp:473` 受管环境强制 CPython 3.12；本机无 3.12、无 wheelhouse、禁止下载 → python mask oracle（9 有效/4 变化、NoData 255、2 输入血缘）在本机不可运行，且与后端无关（Native 亦不可）。
- 决策：`pi_p4_acceptance.py` 双驱动：
  - Linux 主机（本机）：驱动新增的验收 TEST_CASE（分阶段前缀 Pi 后端 + 本地夹具 + `rs:spectral_index` NDVI），断言可运行不变量全集：4×3 全部 12 像元 NDVI=0.5、EPSG:32648、输出 GeoTIFF、assetId、血缘边、结果卡、审批门、双语、`agent.run.metrics`（backend=pi、cost_status=unpriced、cost=null、first_model_delta_us>0、elapsed_us>0、tokens>0）、无密钥泄漏。血缘边数按驱动记录（`rs:spectral_index` 为 1 输入）。
  - Windows 宿主：映射到既有 `test_python_agent_gui_delivery`（python mask 全 oracle + Pi 前缀），脚本在同一报告中标注 driver 与 oracle 差异；本机标注 not-executed。
- 理由：验收矩阵 NDVI 行的"脚本/环境身份核对"依赖受管 Python；在不可准备的环境里拒绝伪造（两次候选包被停止的先例）。脚本/报告逐行写明哪些不变量在哪个驱动下断言。

## D8 — 新增验收 TEST_CASE 放在 `tests/test_python_agent_gui_delivery.cpp`（2026-12-03）

- 备选：(a) 只驱动既有 `test_r31_t02_gui`（不可改，缺 EPSG/血缘/cost/first-delta 断言）；(b) 在写范围文件内新增自包含 TEST_CASE（复刻分阶段前缀技术 + 补齐断言 + 证据 JSON）。
- 采纳：(b)。GOAL 写范围明示该文件"新增真实模型开关分支，仅新增"；fixture 分支与 real 分支共用同一 TEST_CASE（env 开关区分），既有 4-way 生成式用例不动。tests/CMakeLists.txt 为目标补 `SICNU_SOURCE_DIR`/`SICNU_PI_RECIPE_DIGEST` 两个 compile definition（行级追加）。

## D9 — 指标字段不新增（2026-12-03）

- `conversation_metrics.{h,cpp}` 已含首 token/总时长/token 用量/费用 unpriced 字段 → 不修改（写范围条款"仅当缺失时"不触发）。

## D10 — 默认切换执行规则（2026-12-03 订立，Phase 5 按证据执行）

- 规则：验收矩阵四行（SDK 与模型兼容 / 离线·搬迁 / 结果界面 / 双语）全部有本地通过证据 → 翻转 `agent_copilot_dock_widget.cpp:204` 字面量为 `"pi"`（一行），并让 `test_agent_backend_default` 断言默认 Pi + 可切回 Native；任一行未过或 not-executed → 默认字面量不动，`test_agent_backend_default` 断言当前默认 native + 可切 Pi，EVIDENCE.md 写 `default-flip: not-executed`。
- 本机预测：离线·搬迁行 not-executed → 预计不翻转（以 Phase 4/5 实际证据为准）。

## D11 — 子代理 #1 已完成 Phase 0 基线审计（2026-12-03）

- 只读 Explore 代理产出 P4/P5 证据、采样字段、默认常量、密钥来源、夹具、staging 脚本、PR/03 重叠的完整审计（要点已并入 BASELINE.md）。关键补充：`test_r31_t03_guide_packaging.py`/`test_r31_t03_desktop_delivery.cpp` 解析 staging 脚本文本；`#2244` 不触 tests/CMakeLists.txt（无重叠）。

## D12 — `test_agent_backend_default` 断言目标（2026-12-03）

- 测试断言三件事：(1) 无 `agent/conversationBackend` 设置时 dock 组合框/运行时选择落到当前默认字面量；(2) 显式 `"native"` 时选 Native 运行时；(3) 显式 `"pi"` 时选 Pi 运行时（回退可达）。(1) 的期望值与 D10 的执行结果同 commit 保持一致。
