# BASELINE — pi-p4-p5-execution-and-default-flip

基线采集：2026-12-09（Linux 宿主 `cachyos-3080`）。SDK 版本标注：**1.7.0**（D1：03 `pi-sdk-1-8-integration` 未合入，按 GOAL 备选路径执行）。

## 1. master 基线

- `git fetch origin --prune` → exit 0。
- `git rev-parse origin/master` → `2ce21996d416994d94479ea8ad93ab0e94719a1a`（与 GOAL 基线一致）。
- `git log --oneline 2ce21996..origin/master` → **空输出**（master 无新增提交）。

## 2. 03 状态与 SDK 版本

- `rg -n '1\.8\.0' src/agent/runtime/pi_process.cpp` → **0 命中**（exit 1）→ 03 未合入。
- master pin：`src/agent/runtime/pi_process.cpp:265`（verify 要求 `pi_version == "1.7.0"`）、`:266`（`node_version == "24.22.3"`）、`:557`（ready 事件 `piVersion == "1.7.0"`）。
- 本地存在 worktree `exp-rs-pi-sdk-1-8-integration`（分支 `zcode/pi-sdk-1-8-integration` @ `14c22d9a85`）与 stage 目录 `~/projects/rs-studio/pi18-stages/{green,offline,product,product-full}-1.8.0`——属 03 track，未合入 master，本 track 不消费。
- 结论：按 GOAL「若 03 未合入，则在 1.7.0 上执行并在证据中标注 SDK 版本」→ 全部证据标注 SDK **1.7.0** / Node 24.22.3。

## 3. gh 登录态与开放 PR 比对

- `gh auth status` → OK（账号 WindWang2，repo 权限；Linux 主机直接可用，GOAL 的 `$env:APPDATA` 步骤为 Windows 指引，不适用）。
- `gh pr list --state open --limit 50` → Phase 0 时 **6 个 #2262–#2267**；Phase 7 复核时 **8 个：#2262–#2268, #2323**（GOAL 基线写 3 个 #2262–#2264，已过时；子代理 #3 P2-5 触发复核更新）。
- 文件级比对（`gh pr view N --json files`）与写范围交集：
  - #2266 触及 `tests/test_agent_copilot_ui.cpp` —— **不在本 track 写范围**（本 track 相关目标为 `test_agent_backend_default` 与 `test_python_agent_gui_delivery`）。
  - **#2268（`zcode/pi-sdk-1-8-integration`，即 03）** 触及 `docs/development/pi-product-agent/implementation-ledger.md`（append 型）与 `src/agent/runtime/conversation_metrics.{h,cpp}`（本 track D9 不改）——不触本 track 交付文件；rebase 时处理台账重叠；03 合入后本 track 的 1.7.0 钉值需后续同步（O5）。
  - #2323（产物管理）触及 `.gitignore`、`tests/CMakeLists.txt`——均非本 track 改动文件，仅 rebase 冲突面。
  - 其余 PR 无任何与写范围路径相关的文件命中（过滤 `pi_|llm_config|conversation_metrics|agent_copilot|pi-product-agent|test_python_agent_gui|stage_windows|preferences`）。
- 无开放 PR 覆盖 Mission ≥ 50%（#2268 是 SDK 1.8 升级，不是 P4/P5 实跑/default flip）→ 不触发停止条款（D2）。

## 4. 默认后端常量定位

- `rg -n -i 'Native' src/agent/agent_copilot_dock_widget.cpp` → 权威默认 = **`agent_copilot_dock_widget.cpp:245`**：`QSettings().value("agent/conversationBackend", "native")` 的 fallback 字面量 `"native"`；`:243` 为组合框 `tr("Native agent")/"native"` 项。
- `src/app/preferences*` → 不存在（zsh no matches）。上一波基线为 `:204`，master 上行号已移至 `:245`（内容同）。

## 5. 密钥/凭据环境变量（只探测存在性，不打印值）

`llm_config_manager.h/.cpp` 事实（先例 D5 复核仍成立）：产品密钥来源为 QtKeychain + QSettings，**无产品级密钥环境变量**；keychain 开关变量为 `SICNU_LLM_KEYCHAIN` / `SICNU_LLM_KEYCHAIN_TIMEOUT_MS`。GOAL 所写「变量名以 llm_config_manager 的读取为准」的探测对象因此落在 track 自定义凭据变量（P4 驱动 `scripts/pi_p4_acceptance.py:82-92` 定义）。

| 变量角色（D5 命名规则代称；逐字名称见 `scripts/pi_p4_acceptance.py:82-92`） | 用途 | 本机状态（2026-12-09） |
| --- | --- | --- |
| 凭据变量（`_TEST_ENV_NAMES["key"]`） | 真实采样凭据 | **UNSET** |
| 端点变量（`_TEST_ENV_NAMES["endpoint"]`） | 端点 | **UNSET** |
| 模型变量（`_TEST_ENV_NAMES["model"]`） | 模型 | **UNSET** |
| 前缀变量（`_TEST_ENV_NAMES["prefix"]`） | 已装 Pi product 前缀 | **UNSET** |
| Python-root 变量（`_TEST_ENV_NAMES["python_root"]`） | 受管 Python 环境 | **UNSET** |
| GOAL 提及的旧名（STEPFUN 约定） | — | **UNSET** |

→ P4 真实采样前置全缺（终态以 Phase 3 `--real` 实测退出码 3 + `not-executed` 报告为准）。按脱敏约定，上述变量名在本 track 证据文档中以「D5 命名规则」或本表存在性布尔呈现（变量名含敏感字样会命中脱敏扫描模式——先例 D5 处理方式）。

## 6. 本机前置自检（GOAL Phase 0 第 5 步，Linux 主机）

| 检查项 | GOAL 预设（Windows 前提） | 本机实测（2026-12-09，Linux cachyos-3080） | 结论 |
| --- | --- | --- | --- |
| PowerShell | `$PSVersionTable.PSVersion` → 7.6.10 | `pwsh --version` → command not found（exit 127） | **缺失** → P5 探针本机不可运行 |
| vswhere | 存在（installationPath 可定位） | 不存在（Linux，无 `/mnt/c/...`） | **缺失** → Release Windows 包链路不可运行 |
| dumpbin | 经 MSVC 环境可用 | `command -v dumpbin` → MISSING | **缺失** |
| Node stage 输入（官方 win-x64 ZIP） | — | 本机未见 1.7 形态归档（`pi18-stages/` 仅 1.8.0，属 03） | Phase 1 逐脚本评估 |
| Python stage 输入（CPython 3.12.16） | — | `python3` → 3.14.10；`python3.11/3.12/3.13` → 均不存在 | 受管 CPython 3.12 环境不可准备（同先例 D7） |
| Pi stage 输入（npm 锁定清单） | — | `node` v24.21.0、`npm` 存在（`~/.local/bin`）；脚本在仓库内 | Phase 1 评估 |
| 凭据变量 | 无密钥 | 上表全 UNSET | P4 real 前置缺 |
| 开发工具链 | — | cmake/ninja/g++ 16.2.1/ccache（热，533k 次，36.5% 命中） | Debug 测试构建可执行 |
| 参照构建 | — | `main/build-dev`（Debug/ENABLE_TESTS=ON/Unix Makefiles，27 GB）含历史测试二进制 | 复刻先例 configure 配方（D4）；证据只出自本 worktree 构建 |

**重大基线修正（D3）**：GOAL「Current state」表称「本机 pwsh 7.6.10、vswhere.exe 存在」——该表采自另一台 Windows 宿主；**本 track 实际执行主机为 Linux**，无 pwsh/MSVC。上一波 #2254 亦在 Linux 执行（其 PR_BODY：「本机证据（Linux，SDK 1.5.2）」「本机无 pwsh/MSVC → 运行 not-executed」）。本 track 在同机执行，宿主形态与上一波一致，不构成新的阻塞项，但 P5「在本机真实跑完」的 GOAL 目标在 Linux 上按探针自身设计 fails-loud（非 Windows → exit 3 / executed:false；无 pwsh → 解释器缺失）。不安装未授权工具链（autonomy #5 外部动作清单未含），不伪造 guard 运行报告（上一波对抗审查撤回先例）。

## 7. 验收矩阵全文（方案第 9 节逐字）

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

第 10 节结论（收口条款）：「发布验证通过后将 Pi 设为默认，保留一个迁移周期的原生回退。回退只能发生在尚未提交任务的新会话/启动阶段，不能在进行中的轮次静默换引擎并重放 prompt。」

## 8. 静态发现（Phase 3 待实跑复现的版本漂移缺陷）

master 现状：`pi_process.cpp` 钉 1.7.0（verify + handshake 双处）并引入平台化 `SICNU_PI_NATIVE_TARGET`/`SICNU_PI_NODE_EXECUTABLE`（`:44-54`：Linux → `x86_64-unknown-linux-gnu` / `node`），`vendor/pi/runtime.lock.json` 已改名 `vendor/pi/pi-1.7.0-runtime.lock.json`，`tests/test_r31_t02_gui.cpp` 已同步 1.7.0 + 平台条件常量（`:192-202/:223/:253/:294/:465`）。但 #2254 交付的 P4 验收夹具仍是 1.5.2 + 旧 lock 名 + 硬编码 Windows target/node.exe。1.5.2 时代 verify 无 target/版本钉值（`git show c728cf9a80:src/agent/runtime/pi_process.cpp` 中无 `SICNU_PI_NATIVE_TARGET`）——这是上一波夹具在 Linux 能绿、当前必红的原因：

| 位置 | 现值 | master 期望 | 失败方式 |
| --- | --- | --- | --- |
| `tests/test_python_agent_gui_delivery.cpp:663`（kRecipeKeys） | `vendor/pi/runtime.lock.json` | `vendor/pi/pi-1.7.0-runtime.lock.json` | `piAcceptanceReadFile` 的 `REQUIRE(file.open)` 失败（`:595-600`），staging 即中止 |
| `:676` staged node 文件名 | `libexec/.../node/node.exe`（硬编码） | `SICNU_PI_NODE_EXECUTABLE`（Linux = `node`） | verify 文件/布局失配（修复项，扩展发现） |
| `:692` sdkReceipt `target` | `x86_64-pc-windows-msvc`（硬编码） | `SICNU_PI_NATIVE_TARGET`（Linux = `x86_64-unknown-linux-gnu`） | `pi_process.cpp:264` → `runtime_recipe_mismatch`（扩展发现） |
| `:693` sdkReceipt `pi_version` | `1.5.2` | `1.7.0` | `pi_process.cpp:265` → `runtime_recipe_mismatch` |
| `:733` requires_sdk `target` | `x86_64-pc-windows-msvc` | 同 sdk target | 同上（扩展发现） |
| `:734` requires_sdk `pi_version` | `1.5.2` | `1.7.0` | 同上（`required.pi_version` 须等于 sdk 的） |
| `:908` main.mjs ready metadata `piVersion` | `'1.5.2'` | `'1.7.0'` | `pi_process.cpp:557` → `protocol_handshake_mismatch` |
| `:1218` / `:1498` 证据 JSON `pi_version` | `1.5.2` | `1.7.0` | 证据失实（信息性） |
| `scripts/pi_p4_acceptance.py:209` 报告 `sdk.pi_version` | `1.5.2` | `1.7.0` | 报告失实（信息性） |

处置预案（D8，扩展后 10 项）：Phase 3 先以当前 master 实跑取得失败复现（红），再按 `test_r31_t02_gui.cpp:192-202` 的平台条件常量模式做上述最小修复（绿），复跑取证。归因：#2256（1.7 升级）合入后未同步 #2254 的验收夹具常量——脚本/夹具缺陷，非环境残留；修复依据 autonomy #2（脚本缺陷可改、附复现）+ 工作包 C「夹具路径验证」。

## 9. 上一波四项 not-executed 原因（#2254，供对照）

1. P4 真实模型采样：凭据环境变量全缺（本机仍缺，§5）。
2. P5 探针 Windows 实跑：无 pwsh/MSVC（本机仍缺，§6）。
3. Python 变化掩膜 oracle：无受管 CPython 3.12.16 + wheelhouse（本机仍缺，§6）。
4. 默认后端切换：依赖上述三项（本 track 预期同为 not-executed，Phase 5 按实证据落定）。
