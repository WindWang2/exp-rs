# BASELINE — pi-acceptance-host-agnostic-202612

捕获时间：2026-12-20 · worktree `../exp-rs-pi-acceptance-host-agnostic-202612` · 分支 `zcode/pi-acceptance-host-agnostic-202612`

## 1. master 基线

| 项 | 值 | 命令 |
| --- | --- | --- |
| `origin/master` SHA | `07758c42c74ca69b086eec7239b284142fd71fe4` | `git fetch origin --prune && git rev-parse origin/master` → exit 0 |
| 基线增量提交 | **空**（与 GOAL 基线 `07758c42c` 一致，无漂移） | `git log --oneline 07758c42c..origin/master` → 空输出 |
| 本仓 checkout 状态 | 主 worktree 本地 `master` = `9b8018da1c`，**落后 origin/master 441 个提交**（不影响本 track：worktree 直接基于 `origin/master` 建立并已核实 1.10.0 钉值在位） | `git rev-list --count master..origin/master` → 441 |
| #2582 合入状态 | 已在 origin/master（`c75c769409`）：夹具版本解耦在位——`tests/test_python_agent_gui_delivery.cpp` 经 configure 注入 `SICNU_PI_SDK_VERSION`/`SICNU_PI_NODE_VERSION`（tests/CMakeLists.txt:22009-22010），锁名 `pi-*-runtime.lock.json` 唯一匹配派生（:680），`pi/product-runtime/version.mjs` 为 PI_VERSION 单源 | `git merge-base --is-ancestor c75c769409 origin/master` |
| 产品钉值 | `pi_process.cpp:265`（verify）、`:561`（handshake）= `"1.10.0"`；`vendor/pi/pi-1.10.0-runtime.lock.json` 在位 | `grep -n 'QLatin1String( "1\.10\.0" )' src/agent/runtime/pi_process.cpp` |
| 第四波 04 分支/PR | 无分支无 PR（GOAL 表述成立） | `git branch -r \| grep p4-p5-windows-host` → 空；`gh pr list --state all --head zcode/pi-p4-p5-windows-host-execution` → 空 |

## 2. gh 登录态与开放 PR

- `gh auth status` → exit 0，Logged in to github.com account WindWang2（Linux 宿主，无需 APPDATA 指引）。
- `gh pr list --state open --limit 50 --json number,title,headRefName` → `[]`（**0 个开放 PR**）。
- 文件级重叠：不适用（开放 PR 为空）→ 本 track 写范围零剔除（DECISIONS D2）。
- Mission ≥ 50% 覆盖检查：不触发。

## 3. 前序台账未完成项 → 本 track 工作包映射

| 前序未完成项（#2324 PR_BODY） | 本 track 工作包 |
| --- | --- |
| P5 探针 Windows 实际运行 not-executed | C（Linux 形态 `.sh` 探针本机实跑）+ D（Windows dispatch 证据通道） |
| P4 真实模型采样 not-executed（五前置全缺：凭据/端点/模型/product-prefix/python-root） | B（本地 OpenAI 兼容服务驱动补"SDK 与模型兼容"行）+ A（product-prefix/python-root 两前置由 build-managed stage 备齐）；真实云端采样仍 `not-executed`（凭据仍缺，如实标注） |
| 本地 OpenAI 兼容服务 not-executed | B |
| Python 变化掩膜 GUI 四组合 not-executed（#730 钉值 + env root 未预准备双阻塞） | A |
| 默认后端切换 not-executed | E（判定规则照方案第 10 节执行） |
| `.planning/pi-sdk-1-10-and-fixture-sync/PR_BODY.md` 遗留 | 版本解耦已完成（#2582 已合入）；`python_gui::` 受管 Python 路径与 Windows 实跑交本 track（= A/C）；`exprs__` codemode 改名归 05（不在本 track） |

## 4. 方案第 9 节验收矩阵（逐字，来源 `docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md:184-198`）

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

方案第 10 节默认切换规则（逐字要点）："发布验证通过后将 Pi 设为默认，保留一个迁移周期的原生回退。回退只能发生在尚未提交任务的新会话/启动阶段"；P3 对照（同文件 :5）："P5 通过后才将 Pi 设为正式默认"。

## 5. #730 语义表（`cmake/SicnuTestEnv.cmake` @ origin/master）

`SICNU_TEST_PYTHON_EXECUTABLE` / `SICNU_PYTHON_EXECUTABLE` 全部出现位置与语义：

| 位置 | 代码 | 语义 |
| --- | --- | --- |
| `:151` | `set(SICNU_TEST_PYTHON_EXECUTABLE "${Python_EXECUTABLE}" PARENT_SCOPE)` | **普通变量**（非缓存、非 option）：`sicnu_configure_test_harness_env()` 向调用方 scope 回传构建期 CMake 发现的 `Python_EXECUTABLE`。除 `tests/CMakeLists.txt` 另行注入的同名测试编译宏外，无 CMake 消费方读取该 PARENT_SCOPE 变量；属披露性回传 |
| `:174` | `list(APPEND _mods "SICNU_PYTHON_EXECUTABLE=set:${Python_EXECUTABLE}")` | **每测试 ENVIRONMENT_MODIFICATION 条目**（`:160-187` 组装为 `SICNU_TEST_ENV_MODS`；经 `#2361` birth-stamp 机制在 discovery 时写入每个 Catch 测试）+ `PYTHONEXECUTABLE=set:...` 同行追加（`:175`）。`set:` 语义 = 无条件覆盖该 env |
| `:291-292` | `set(ENV{SICNU_PYTHON_EXECUTABLE} "${_pyexe_esc}")` / `set(ENV{PYTHONEXECUTABLE} ...)` | **ctest 进程环境**（生成的 `CTestCustom.cmake`，configure 时落盘 build 目录；ctest 启动即设置，所有测试子进程继承） |
| 消费方 | `src/operators/runtime/python_environment.cpp:242` | 受管 Python 引导解释器 = `SICNU_PYTHON_EXECUTABLE`（源码构建形态显式选择通道）；`python_worker_provider.cpp:644` 的模型 worker 同名 pin |

**ctest 实际读取的值**：configure 时的 `${Python_EXECUTABLE}`（CMake FindPython 发现的解释器）。效果：测试进程内无论外部如何 export `SICNU_PYTHON_EXECUTABLE`，都会被上述两处钉值覆盖（前序 track 尝试 A 复现：外部传 3.12.16 stage → 测试内 bootstrap=/usr/sbin/python3.14 → `python.runtime_version_unsupported`）。这就是"打包运行时优先"入口要解除的点：为打包/受管 runtime 验证提供 opt-in，使钉值指向打包 stage 解释器而非构建期解释器。`PYTHONHOME`（`:288`/`:167`）钉构建解释器 base_prefix，服务嵌入式/CTest Python；受管子进程以 `-I` 隔离运行（`python_environment.cpp:460`），不读 PYTHON* env。

## 6. 本机前置自检（2026-12-20）

| 检查 | 命令 | 结果 |
| --- | --- | --- |
| 宿主平台 | `uname -sm` | Linux x86_64（cachyos，内核 6.18） |
| 编译器 | `g++ --version` / `clang++ --version` | g++ 16.2.1 20261122；clang 23.1.7 |
| cmake/ninja | `cmake --version` / `ninja --version` | cmake 4.5.1；ninja 1.13.2 |
| 三个 stage 目录 | `ls build-managed/ ~/projects/rs-studio/pi18-stages/ build-logs/pi17-stages/` | **均不存在**（前序 track 的 stage 已清理）→ Phase 1 用 `scripts/ci/prepare_managed_env.sh` 全新备齐（联网 stage 通道，autonomy #5） |
| `pwsh` | `command -v pwsh pwsh-preview powershell` | **不存在**（exit 1）→ `.ps1` 探针本机 not-executed（设计内）；Linux 证据走新 `.sh` 探针 |
| 系统 Python | `python3 --version` | 3.14.10（`~/.local/bin/python3.12` 亦在 PATH——主 worktree 旧缓存 `_Python_EXECUTABLE=/home/kevin/.local/bin/python3.12`，新 configure 预期同源） |
| 系统 Node | `node --version` | v24.21.0（≥ vendor 锁 engines 22.19.0；夹具 host-Node 兜底可用） |
| 密钥变量名与存在性 | `src/agent/llm_config_manager.h` 无产品级密钥环境变量（keychain/settings 存储通道）；驱动侧变量名 = `scripts/pi_p4_acceptance.py:82-92` `_TEST_ENV_NAMES`（gate/语言/real/evidence + 凭据/端点/模型/product-prefix/python-root 五前置）；逐名存在性检查（只判 SET/UNSET，不打印值） | 凭据、端点、模型、product-prefix、python-root 五项 **全部 UNSET** → P4 真实云端采样 `not-executed`（写明所需变量名见 EVIDENCE P4-REAL 节，按 D5 代称规则） |
| 默认后端常量位置 | `grep -n 'conversationBackend.*native' src/agent/agent_copilot_dock_widget.cpp` | **`src/agent/agent_copilot_dock_widget.cpp:245`**：`QSettings().value("agent/conversationBackend", "native")`（QSettings fallback，权威默认）；配套 `:243` combo addItem；测试常量 `tests/test_agent_backend_default.cpp:41` `kDocumentedDefaultBackend = "native"`（两处同 commit 翻转，Phase 0 定位完成） |
| `platform-tests-optin.yml` 现状 | `git show origin/master:.github/workflows/platform-tests-optin.yml` | `on: workflow_dispatch`；inputs：`test_regex`（默认空）、`targets`（默认 tier=platform 五目标）；jobs：`macos-test-tier`（macos-latest，360min，ctest -L tier=platform）；`permissions: contents: read`（#1683 最小权限） |
| 本机 Linux stage 可消费性 | `scripts/ci/prepare_managed_env.sh` 在 origin/master 在位（GOAL-06 已合入） | 幂等备齐 python-runtime/pi-sdk/pi-product 三 stage 至 `build-managed/`，含 `--verify-stage` 新鲜度检查 |

## 7. 关键既有资产（origin/master 核实）

| 资产 | 证据 |
| --- | --- |
| 本地 OpenAI 兼容夹具 | `pi/product-runtime/test/fixtures/openai-server.mjs`（77 行：SSE Chat Completions、流式工具参数两段下发、usage 帧、127.0.0.1 随机端口） |
| 真实产品协议 | `pi/product-runtime/main.mjs`（134 行，唯一安装入口，`sicnu.pi/1` JSONL）；`protocol.mjs`（437 行：ENVELOPE/COMMAND_KEYS、预算、tool.request/tool.result、settled 终态）；`controlled-session.mjs`（216 行：真实 SDK 组装、AuthContext 断言、hostTools） |
| 验收驱动 | `scripts/pi_p4_acceptance.py`（340 行；fixture/real 两模式；`pinned_versions()` 单源版本；evidence 交叉断言 `pi_version` 漂移判败） |
| GUI 验收测试 | `tests/test_python_agent_gui_delivery.cpp`（1560 行：`python_gui::Approved Python GUI calls deliver…` 四组合 + `Pi acceptance*` 驱动 TEST_CASE） |
| 受管 env 准备 | `scripts/ci/prepare_managed_env.sh`（POSIX，幂等，build-managed/{python-runtime,pi-sdk,pi-product}） |
| 受管环境准备 E2E | `tests/test_python_agent_mvp.cpp:518` "Python agent prepares an environment and delivers a verified NDVI change mask"（`python:environment action=prepare`） |
| Windows 探针 | `scripts/pi_p5_release_probe.ps1`（344 行，schema `sicnu.pi-p5-release-probe/1`，exit 0/1/2/3） |
| 发布打包 | `scripts/stage_windows_application.ps1`（407 行）+ `release-package` preset（Release/ENABLE_TESTS=OFF/SICNU_BUNDLE_PYTHON=ON/SICNU_ENABLE_PACKAGING=ON） |

## 8. 与 GOAL 的偏差登记（Phase 0 定位）

| GOAL 原文 | 实际 | 处置 |
| --- | --- | --- |
| development preset `build-dev` | 预设清单无 `build-dev`；`linux-dev` 为 AGENTS.md 规范开发预设（`.build/linux-dev`），`dev-default` 继承 linux-dev | D4：用 `linux-dev`（与 AGENTS.md 一致） |
| 探针 schema 名 `sicnu.pi-p5-report/1` | 现存 `.ps1` 用 `sicnu.pi-p5-release-probe/1` | D5：按 GOAL autonomy #1 统一为 `sicnu.pi-p5-report/1`，`.ps1` 仅改 schema 字符串一行（写范围"仅与 .sh 对齐报告 schema"内） |
| `scripts/ci/prepare_managed_env.sh`（仅版本同步，如需） | 脚本已存在（GOAL-06 合入）；版本读取走 prepare 脚本的单源锁 | 预计零改动；如 stage 备齐失败再按写范围处置 |
