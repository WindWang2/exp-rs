# BASELINE — pi-acceptance-partial-rows-202612

Captured 2026-12-27 after `git fetch origin --prune`.

## 0. Repository / GitHub state

- `origin/master`: `12906c22f369301dbab64ea2630017aac7568027` — 2026-12-27T20:58:14+08:00 — `Merge pull request #2917 from WindWang2/zcode/local-gate-green-202612`.
- `git log --oneline 12906c22f..origin/master`: **empty** (no commits after the captured baseline).
- `gh auth status`: authenticated as `WindWang2` on github.com (token value not read or recorded).
- Open PR复核与 GOAL 基线不一致：`gh pr list --state open` returned **2**, not 0. Neither covers this Mission ≥50%, so work continues:
  - #3003 `zcode/hotfix-master-red-202612`: files `src/gui/CMakeLists.txt`, `src/plugins/host/*`, `tests/test_plugin_host_process.cpp`; no overlap with this track's write scope.
  - #3002 `zcode/arch-debt-layer2-wrappers-and-direction-202612`: broad architecture PR (100-file API cap); exact overlap found in returned file list: `.gitignore` only. This track must append its own three-line planning whitelist at the end; decision recorded in DECISIONS.md.
- Worktree created with the required command at `../exp-rs-pi-acceptance-partial-rows-202612`, branch `zcode/pi-acceptance-partial-rows-202612` off `origin/master`.

## 1. 方案第 9–10 节原文（验收矩阵与默认切换条件来源）

## 9. 验收矩阵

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

P0 确定可配置的启动/握手、帧、并发、turn/tool/token 和资源预算，并给出实测基线；首版不承诺尚未测量的安装增量、首 token 延迟或内存占用。重放审计日志时剔除密钥，测试制品不归档用户 profile、会话凭据或整个 venv。

## 10. 本轮结论与后续第一步

方案可行，但价值在于替换通用 agent 循环并保持原生科学执行权威，不是简单把现外部 Pi 扩展复制进安装包。首个实施 PR 只交付 P0 的受控 SDK 验证、AuthContext 小补丁、候选锁及决策记录；解除阻塞后，独立 P1 PR 再交付最小协议和打包骨架，然后接产品 UI 和真实模型执行。

上游详细核实记录见 `docs/research/2026-11-15-vendored-pi-agent-upstream.md`。当前方案没有安装 Pi/Node、改变模型配置、调用真实模型或执行产品任务，也没有改变现 Windows 发布包。


## 2. 四个 partial 行（按矩阵实际五个 row id）子项拆解与基线未执行数

计数口径：一个子项只有存在可执行检查且近期有退出码/证据锚点时记为已执行；静态覆盖但无独立可执行步骤、或只有沿用基线 prose 的子项计入“未执行/未闭合”。宿主权威与审批在 GOAL 中合称一行，但矩阵 JSON 是两个 row id，二者都补齐。

| row id | 方案子项 | 现有对应检查（基线） | 基线状态 |
| --- | --- | --- | --- |
| default_enforcement | 虚假 AWS/ADC/其它 provider 环境不被探测 | `pi/product-runtime/test/auth-context.test.mjs` 红/绿与 ambient env 断言 | covered |
| default_enforcement | 用户 `.pi` / 认证文件不被加载 | controlled-session 有“不写/不读用户文件”断言，但无 bait `.pi` 负例 | **unexecuted** |
| default_enforcement | 恶意项目扩展不被加载 | 无专门 bait extension 检查 | **unexecuted** |
| default_enforcement | 只访问配置端点 | controlled-session 有 loopback/plaintext 拒绝；无完整运行期 endpoint-only oracle | **unexecuted** |
| default_enforcement | 升级补丁后继续验证 | #2988 在 1.12.0 做 auth-context red/green | covered |
| default_enforcement | **基线未执行子项数** |  | **3** |
| host_authority | GUI 自己的任务行出现 | four-way harness + visible-rows 真实 `RsJobPanel` 任务标题 | covered |
| host_authority | 参数出现/进入宿主任务 | 无独立断言 | **unexecuted** |
| host_authority | 进度出现 | 无独立断言 | **unexecuted** |
| host_authority | 取消从宿主权威发出 | 无 Pi 侧 GUI 取消断言 | **unexecuted** |
| host_authority | 资产通知出现 | 资产写入工程有断言，通知信号本身无断言 | **unexecuted** |
| host_authority | 不另起私有 `--mcp` DataManager | 架构隐含，无显式负向检查 | **unexecuted** |
| host_authority | **基线未执行子项数** |  | **5** |
| approval | 明确批准的单调用保留交付路径 | four-way + visible-rows 正向审批门 | covered |
| approval | 脚本变化不执行 | 无负例 | **unexecuted** |
| approval | 参数变化不执行 | 无负例 | **unexecuted** |
| approval | 目录变化不执行 | 无负例 | **unexecuted** |
| approval | 伪造授权不执行 | 无负例 | **unexecuted** |
| approval | 未知工具不执行 | Node controlled-session excluded tool 测试存在 | covered |
| approval | 路径越界不执行 | MCP/gate 有零散覆盖，未绑定审批边界 | **unexecuted** |
| approval | remote 拒绝不执行 | `test_r27_t03_copilot_gate.cpp` 既有 remote-denied | covered |
| approval | schema 漂移不执行 | schema drift 套件存在，但未绑定审批边界 | **unexecuted** |
| approval | **基线未执行子项数** |  | **6** |
| cancel_fault | 模型流取消/不重放 | native/Pi process/controlled-session 已有取消语义测试 | covered |
| cancel_fault | 待审批取消 | 无 GUI 级 pending-approval Stop 检查 | **unexecuted** |
| cancel_fault | 环境准备取消 | `test_pi_process.cpp`/`test_pi_conversation_runtime.cpp` 已覆盖 | covered |
| cancel_fault | Python 长任务取消 | native 有，Pi 侧全矩阵未执行 | **unexecuted** |
| cancel_fault | 工作流取消 | native workflow cancel 有，Pi 驱动无 | **unexecuted** |
| cancel_fault | Node 崩溃/宿主退出 | close-during-start 部分覆盖，kill-mid-run 无 | **unexecuted** |
| cancel_fault | 原生终态 oracle | C++ 回归级有 | covered |
| cancel_fault | 未发布 staging / 无孤儿进程 oracle | 无显式 post-cancel 检查 | **unexecuted** |
| cancel_fault | **基线未执行子项数** |  | **5** |
| regression | 原生对话后端保持通过 | `agent_backend::` 2/2，native runtime suites | covered |
| regression | 外部 Pi bridge surface/no-drift | `no_drift` 4/4、surface snapshot、r46 e2e 2/2 | covered |
| regression | 外部 Pi bridge wait 测试 | suite 存在，但本车道未记录 fresh exit code | **unexecuted** |
| regression | 外部 Pi bridge cancel 测试 | suite 存在，但本车道未记录 fresh exit code | **unexecuted** |
| regression | 原有 Python GUI 交付 | four-way harness | covered |
| regression | 语言启动测试 | four-way/visible harness 进程级断言 | covered |
| regression | **基线未执行子项数** |  | **2** |

独立 Phase-0 子代理审计结论与上表一致：缺失最集中的是 default 的 bait `.pi`/extension/endpoint-only、host 的参数/进度/取消/通知/no-second-DataManager、approval 六类审批边界负例、cancel 的 pending-approval/长任务/工作流/SIGKILL/orphan-oracle、regression 的 bridge wait/cancel fresh run。

## 3. 本机前置自检（原样输出）

Command: `python scripts/pi_p4_acceptance.py --preflight --json`  
Exit code: `0`  
Matrix written to `build-logs/pi-acceptance/matrix.json`.

```text
P4 acceptance preflight: 12 rows -> /home/kevin/projects/rs-studio/exp-rs-pi-acceptance-partial-rows-202612/build-logs/pi-acceptance/matrix.json
  sdk_model_compatible   passed        missing 1
    - [stage] pi-sdk + pi-product: bash scripts/ci/prepare_managed_env.sh (stages python-runtime, pi-sdk, pi-product)
  p4_real_stepfun        not-executed  missing 5
    - [env] credential key: export the 'key' acceptance variable (exact name: scripts/pi_p4_acceptance.py::_TEST_ENV_NAMES['key'])
    - [env] credential endpoint: export the 'endpoint' acceptance variable (exact name: scripts/pi_p4_acceptance.py::_TEST_ENV_NAMES['endpoint'])
    - [env] credential model: export the 'model' acceptance variable (exact name: scripts/pi_p4_acceptance.py::_TEST_ENV_NAMES['model'])
    - [env] SICNU_TEST_PI_PRODUCT_PREFIX: export it at the merged install prefix (prepare_pi_product.py --verify-install passes)
    - [env] SICNU_TEST_PYTHON_ENV_ROOT: export it at the prepared managed-env root, or bash scripts/ci/prepare_managed_env.sh (stages python-runtime, pi-sdk, pi-product)
  default_enforcement    partial       missing 1
    - [stage] pi-sdk（staged node + node_modules）: bash scripts/ci/prepare_managed_env.sh (stages python-runtime, pi-sdk, pi-product)
  host_authority         partial       missing 3
    - [binary] test_python_agent_gui_delivery: cmake --preset linux-dev && cmake --build --preset linux-dev --target test_python_agent_gui_delivery -j2
    - [env] SICNU_TEST_PYTHON_ENV_ROOT: export it at the prepared managed-env root, or bash scripts/ci/prepare_managed_env.sh (stages python-runtime, pi-sdk, pi-product)
    - [env] SICNU_TEST_PI_PRODUCT_PREFIX: export it at the merged PiRuntime+PiProduct install prefix (assemble from stages like pi_p4_acceptance.py --local-service does, then verify with prepare_pi_product.py --verify-install)
  approval               partial       missing 3
    - [binary] test_python_agent_gui_delivery: cmake --preset linux-dev && cmake --build --preset linux-dev --target test_python_agent_gui_delivery -j2
    - [env] SICNU_TEST_PYTHON_ENV_ROOT: export it at the prepared managed-env root, or bash scripts/ci/prepare_managed_env.sh (stages python-runtime, pi-sdk, pi-product)
    - [env] SICNU_TEST_PI_PRODUCT_PREFIX: export it at the merged PiRuntime+PiProduct install prefix (assemble from stages like pi_p4_acceptance.py --local-service does, then verify with prepare_pi_product.py --verify-install)
  ndvi                   passed        missing 3
    - [binary] test_python_agent_gui_delivery: cmake --preset linux-dev && cmake --build --preset linux-dev --target test_python_agent_gui_delivery -j2
    - [env] SICNU_TEST_PYTHON_ENV_ROOT: export it at the prepared managed-env root, or bash scripts/ci/prepare_managed_env.sh (stages python-runtime, pi-sdk, pi-product)
    - [env] SICNU_TEST_PI_PRODUCT_PREFIX: export it at the merged PiRuntime+PiProduct install prefix (assemble from stages like pi_p4_acceptance.py --local-service does, then verify with prepare_pi_product.py --verify-install)
  cancel_fault           partial       missing 1
    - [binary] test_native_conversation_runtime: cmake --preset linux-dev && cmake --build --preset linux-dev --target test_native_conversation_runtime -j2
  result_ui              passed        missing 4
    - [binary] test_python_agent_gui_delivery: cmake --preset linux-dev && cmake --build --preset linux-dev --target test_python_agent_gui_delivery -j2
    - [env] SICNU_TEST_PYTHON_ENV_ROOT: export it at the prepared managed-env root, or bash scripts/ci/prepare_managed_env.sh (stages python-runtime, pi-sdk, pi-product)
    - [env] SICNU_TEST_PI_PRODUCT_PREFIX: export it at the merged PiRuntime+PiProduct install prefix (assemble from stages like pi_p4_acceptance.py --local-service does, then verify with prepare_pi_product.py --verify-install)
    - [binary] test_pi_p5_visible_rows: cmake --preset linux-dev && cmake --build --preset linux-dev --target test_pi_p5_visible_rows -j2
  bilingual              passed        missing 4
    - [binary] test_python_agent_gui_delivery: cmake --preset linux-dev && cmake --build --preset linux-dev --target test_python_agent_gui_delivery -j2
    - [env] SICNU_TEST_PYTHON_ENV_ROOT: export it at the prepared managed-env root, or bash scripts/ci/prepare_managed_env.sh (stages python-runtime, pi-sdk, pi-product)
    - [env] SICNU_TEST_PI_PRODUCT_PREFIX: export it at the merged PiRuntime+PiProduct install prefix (assemble from stages like pi_p4_acceptance.py --local-service does, then verify with prepare_pi_product.py --verify-install)
    - [binary] test_pi_p5_visible_rows: cmake --preset linux-dev && cmake --build --preset linux-dev --target test_pi_p5_visible_rows -j2
  offline_relocation     partial       missing 2
    - [stage] python-runtime: bash scripts/ci/prepare_managed_env.sh (stages python-runtime, pi-sdk, pi-product)
    - [tool] pwsh: run the Windows form on a Windows host with pwsh >= 7.4 (dispatch job platform-tests-optin/pi-p5-release-probe)
  deps_licenses          passed        runnable
  regression             partial       missing 4
    - [binary] test_python_agent_gui_delivery: cmake --preset linux-dev && cmake --build --preset linux-dev --target test_python_agent_gui_delivery -j2
    - [env] SICNU_TEST_PYTHON_ENV_ROOT: export it at the prepared managed-env root, or bash scripts/ci/prepare_managed_env.sh (stages python-runtime, pi-sdk, pi-product)
    - [env] SICNU_TEST_PI_PRODUCT_PREFIX: export it at the merged PiRuntime+PiProduct install prefix (assemble from stages like pi_p4_acceptance.py --local-service does, then verify with prepare_pi_product.py --verify-install)
    - [binary] surface_mcp_host: cmake --preset linux-dev && cmake --build --preset linux-dev --target surface_mcp_host -j2（外部 Pi bridge 子项）
```

### 宿主/前置摘要

- Platform: Linux x86_64 (`sys.platform=linux`); `pwsh=None` (not installed).
- Tools: cmake `/usr/bin/cmake`, ninja `/usr/bin/ninja`, git `/usr/bin/git`, bash `/usr/bin/bash`, node `<home>/.local/bin/node`, python3 `/usr/bin/python3`.
- This worktree's `build-managed/` three stages (`python-runtime`, `pi-sdk`, `pi-product`) are absent. A prior merged-track worktree carries them at `../exp-rs-pi-sdk-1-12-and-acceptance-closure-202612/build-managed` (2.0 GiB); reuse/copy decision is recorded in DECISIONS.md when used.
- Credential/stage acceptance variables (`_TEST_ENV_NAMES` roles gate/language/real/evidence/key/endpoint/model/prefix/python_root): all **unset** on this host. Values were not printed or read into artifacts.
- Initial host load/memory before targeted build: load average 9.25/8.31/9.01; memory 64,144 MiB total, 53,871 MiB available. Load trigger (`>1.5× cores`) was not hit for a 16-core host; RSS trigger not hit.

## 4. 四个已知后续项定位

1. `ActiveViewHost::displayAsset`: `src/app/active_view_host.cpp:260-312`; it calls `placeInTreeGroup`, `refreshCanvasLayers()`, then conditionally `setCanvasExtentReprojected`, and returns without a final `targetCanvas->refresh()`. Existing file-scope refresh calls are at lines 148/159/189/460/470/587/622, but not on this path. #2988 D17/D18 explains the empty-extent early-return chain: `setLayers` internal refresh occurs while map settings are invalid; `setExtent` does not itself schedule render.
2. Python runtime inventory: `scripts/prepare_python_runtime.py:94-111` (`file_inventory`) enumerates every file except metadata; `:300` stores that inventory in the receipt; `:114-119` verifies exact path set and hashes. No `__pycache__`/`*.pyc` exclusion exists. Prior incident: `encodings/__pycache__/*.pyc` was receipted, then a non-`-B` interpreter rewrote it and the integrity guard refused the stage.
3. `pi/README.md` stale prose: line 27 `r44 pins the current 1.11.0 CLI`; line 101 says the r44 test re-pins 1.11.0; lines 166-180 are `Compatibility with Pi 1.11.0` and describe 1.11.0 registry integrity/e2e. Current product/devDependency record is r46 / 1.12.0.
4. Release-probe build budget: `scripts/pi_p5_release_probe.sh:177-204` uses hard-coded `budget_exceeded "$BUILD_STARTED" 90 'Release build'` and the build report step has only `mode/build_dir/exit_code`. `.ps1:258-289` has the same hard-coded 90-minute guard and report shape. #2988 measured 104 minutes under host contention.

## 5. Build entry baseline

- Actual preset names in this checkout include `linux-dev` and `release-package`; there is no preset named `build-dev`. Per DECISIONS.md, the canonical `linux-dev` development preset is used (same as AGENTS.md and prior tracks).
- A configure tree `.build/linux-dev` appeared before the first tracked edit (timestamps 2026-12-27 23:55–23:58 local, source dir this worktree). Because its provenance was not agent-recorded, `cmake --preset linux-dev` is rerun and its exit code is recorded in EVIDENCE.md as the authoritative configure result.
- Targeted acceptance build started in the background with `CMAKE_BUILD_PARALLEL_LEVEL=2 cmake --build --preset linux-dev -j2 --target test_pi_p5_visible_rows test_python_agent_gui_delivery test_native_conversation_runtime surface_mcp_host test_pi_p5_probe_schema test_python_agent_mvp`; CPU/RSS monitor writes `build-logs/pi-acceptance/resource-monitor.log` every 60 s.

## 6. Required reading completed

- `review/PROMPT_DEFECTS.md` Part II and `docs/agents/goal-template.md` read for prompt-defect/existence-assertion discipline.
- `docs/development/pi-product-agent/acceptance-runbook.md`, `implementation-ledger.md` latest sections, and `windows-packaging.md` read.
- `.planning/pi-sdk-1-12-and-acceptance-closure-202612/` `PR_BODY.md`, `EVIDENCE.md`, `DECISIONS.md` read. Binding operational lessons carried forward: D14 no-rebase-during-probe, D17 screenshot/content binding and empty-evidence failure mode, D18 Python-stage `__pycache__` receipt pollution, D19 redaction/path de-identification and fail-closed Pi requirements.
