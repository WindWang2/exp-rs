# EVIDENCE — pi-p4-p5-execution-and-default-flip

证据政策：每条能力断言映射到本地命令 + 退出码，或显式标注 `not-executed`。本地构建/测试证据仅存本文件与 `build-logs/`（本地目录，`.git/info/exclude` 已含 `build-logs/`）。SDK 版本标注：**1.7.0**（D1）。

## 预算计量

| Phase | 结束时间 | 工具调用次数（约） | 触及文件数 | 备注 |
| --- | --- | --- | --- | --- |
| 0 | 2026-12-09 | ~20 | 8（planning 7 + .gitignore） | 无超包线 |
| 1 | 2026-12-09 | ~12 | 0（仅本地 build-logs/stage 工件） | 无超包线 |
| 2 | 2026-12-09 | ~4 | 0 | 无超包线 |
| 3 | 2026-12-09（含宿主重启中断后增量续建） | ~25 | 4（测试/驱动/planning×2） | 构建等待占主导；-j2 全程未降级；无超包线 |
| 4-5 | 2026-12-09 | ~10 | 3 | 无超包线 |
| 6 | 2026-12-09 | ~6 | 1（REVIEW_LOG） | 3 只读子代理（#1 早于 Phase 6 执行） |
| 7 | 2026-12-09 | ~18 | 6（planning×4 + 测试/驱动恢复重建） | 无超包线 |

## Phase 0 — 基线审计 + 前置自检（2026-12-09）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| fetch | `git fetch origin --prune` | 0 | 完成无异常 |
| origin/master | `git rev-parse origin/master` | 0 | `2ce21996d416994d94479ea8ad93ab0e94719a1a`（与 GOAL 基线一致） |
| 增量提交 | `git log --oneline 2ce21996..origin/master` | 0 | 空输出 |
| 03 合入检查 | `rg -n '1\.8\.0' src/agent/runtime/pi_process.cpp` | 1 | 0 命中 → 03 未合入；master pin 1.7.0（`pi_process.cpp:265/266/557`）→ 按 D1 以 1.7.0 执行 |
| gh 登录态 | `gh auth status` | 0 | OK（WindWang2；Linux 主机无需 GOAL 的 `$env:APPDATA` Windows 指引） |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName` | 0 | #2262–#2267 共 6 个（GOAL 基线 3 个已过时）；文件级比对见 BASELINE §3 |
| 默认常量 | `rg -n -i 'Native' src/agent/agent_copilot_dock_widget.cpp` | 0 | 权威默认 = `:245` QSettings fallback `"native"`；`src/app/preferences*` 不存在 |
| pwsh | `pwsh --version` | 127 | command not found → P5 探针本机 not-executed（D3/D6） |
| vswhere / dumpbin | `ls /mnt/c/.../vswhere.exe`；`command -v dumpbin` | 非 0 / 缺 | 均不存在（Linux 主机） |
| 系统 Node | `node --version` | 0 | v24.21.0（`~/.local/bin/node`，≥ 1.7 engines 22.19.0） |
| 系统 Python | `python3 --version`；`command -v python3.11 python3.12 python3.13` | 0 / 缺 | 3.14.10；无 3.11–3.13 → 受管 CPython 3.12 不可准备（D7） |
| 凭据探测 | `printenv` 逐变量存在性（不打印值；变量名按 D5 命名规则代称，具体名称见 `scripts/pi_p4_acceptance.py:82-92`） | — | 凭据/端点/模型/product-prefix/python-root 五个变量与 GOAL 提及的旧名全部 **UNSET**（BASELINE §5 表） |
| worktree | `git worktree add ../exp-rs-pi-p4-p5-execution-and-default-flip -b zcode/pi-p4-p5-execution-and-default-flip origin/master` | 0 | 建立于 `2ce21996d4` |
| 白名单自检 | `git check-ignore -v .planning/pi-p4-p5-execution-and-default-flip/GOAL.md` | 1（无输出） | 通过（runbook 第 2 步） |
| 工具链 | `cmake --version`；`ninja --version`；`g++ --version`；`ccache -s` | 0 | cmake/ninja/g++ 16.2.1/ccache 热（36.5% 命中率，53.3 万次调用） |
| stage 遗留 | `ls ~/projects/rs-studio/pi18-stages/` | 0 | 仅 1.8.0 形态（green/offline/product/product-full），属 03 未合入分支 → 本 track 不消费（D1） |
| gate 9 预验 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" .planning/.../GOAL.md \| grep -vc "grep -E"` | 1（计数 0 时 grep -vc 以退出码 1 结束——首版误记 0，子代理 #1 P3-1 修正；「0 命中」结论不变） | 0 命中 |

### 版本漂移静态发现（Phase 3 实跑复现预案，BASELINE §8 / DECISIONS D8）

| 证据 | 命令要点 | 结果 |
| --- | --- | --- |
| 产品钉值 | `rg -n '1\.7\.0' src/agent/runtime/pi_process.cpp` | `:265`（verify）、`:266`（node）、`:557`（handshake） |
| 夹具旧值 | `rg -n '1\.5\.2' tests/test_python_agent_gui_delivery.cpp` | `:693/:734/:908/:1218/:1498` |
| 旧 lock 引用 | `rg -n 'runtime\.lock\.json' tests/test_python_agent_gui_delivery.cpp` | `:657` = `vendor/node/runtime.lock.json`（有效，非缺陷）；**`:663`** = kRecipeKeys 引 `vendor/pi/runtime.lock.json`（过期，缺陷）——首版证据行号错置于 `:657`，子代理 #1（P2-1）复核后修正 |
| lock 现名 | `ls vendor/pi/` | `pi-1.7.0-runtime.lock.json`（`runtime.lock.json` 不存在） |
| 对照组（已同步） | `rg -n '1\.7\.0\|pi-1\.7\.0-runtime' tests/test_r31_t02_gui.cpp` | `:223/:253/:294/:465` |
| 读文件失败点 | `piAcceptanceReadFile`（`:595-600`） | `REQUIRE(file.open)` → staging 即失败（fails-loud） |

### git status --porcelain（首次 commit 前）

```text
 M .gitignore
?? .planning/pi-p4-p5-execution-and-default-flip/
```

## Phase 1 — 工作包 A：三 stage（2026-12-09，Linux 形态）

| stage | 准备命令 | 退出码 | receipt / 结果 |
| --- | --- | --- | --- |
| Node 归档输入 | 复用本机既有归档（1.8 track 缓存）+ `sha256sum` 比对 master 锁 | 0 | `node-v24.22.3-linux-x64.tar.gz` = `061ec3e3062115705b56b51fa9cc330ab50d34b6969387d4e4b1a50c6809acc2` == `vendor/node/runtime.lock.json` x86_64-unknown-linux-gnu pin（零下载） |
| Pi SDK（linux） | `python3 scripts/prepare_pi_runtime.py --destination build-logs/pi17-stages/sdk-linux --cache-dir build-logs/pi-vendor-cache --node-archive <上述归档>`（日志 `build-logs/stage-sdk-linux-1.log`） | 0 | `Prepared Pi 1.7.0 / Node 24.22.3`；receipt `build-logs/pi17-stages/sdk-linux/share/sicnu-geo-rs/pi-runtime.json` |
| Pi product（linux） | `python3 scripts/prepare_pi_product.py --destination build-logs/pi17-stages/product-linux --sdk-stage build-logs/pi17-stages/sdk-linux` | 0 | `Prepared Pi product wrapper`；receipt `build-logs/pi17-stages/product-linux/share/sicnu-geo-rs/pi-product.json` |
| Pi product verify | `prepare_pi_product.py --verify-stage … --sdk-stage …`（日志 `stage-product-verify-1.log`） | 0 | `integrity and SDK receipt binding passed` |
| Python（linux） | `python3 scripts/prepare_python_runtime.py --destination build-logs/pi17-stages/python-linux --cache-dir build-logs/python-vendor-cache`（锁定 python-build-standalone CPython 3.12.16 x86_64-unknown-linux-gnu + hash-locked geospatial wheels；autonomy #5 stage 准备通道；日志 `stage-python-linux-1.log`） | 0 | `Prepared Python 3.12.16 and offline geospatial wheels`；receipt `build-logs/pi17-stages/python-linux/share/sicnu-geo-rs/python-runtime.json` |
| Windows 形态三 stage | — | — | **not-executed**：本机无 Windows 归档输入与 Windows 消费方（P5 探针本机不可运行，D3/D6/D12）；不下载 Windows 归档（autonomy #5 清单外） |

**Phase 1 补记 — Python stage smoke（2026-12-09）**：`python3 scripts/prepare_python_runtime.py --smoke build-logs/pi17-stages/python-linux --cache-dir build-logs/python-vendor-cache` → 退出码 **0**（日志 `build-logs/stage-python-smoke-1.log`）：`{"python": "3.12.16", "packages": {numpy 2.3.5, rasterio 1.4.4, pandas 3.1.1, scipy 1.18.1, matplotlib 3.11.2, pyproj 3.8.0, shapely 2.2.0}, "valid_pixels": 9, "changed_pixels": 4, "connected_components": 2}` → **方案第 9 节 NDVI 行的 9 有效/4 变化 oracle 在 Linux 本机首次实际跑通**（受管 3.12.16 + 离线 wheel，搬迁 smoke 通过）。上一波 D7 的「Linux 不可准备」前提就此被 autonomy #5 联网 stage 通道改写。

**Phase 1 结论（gate 1）**：三 stage 在本机以 **Linux 形态全部备齐**并各有 receipt（Pi 1.7.0 / Node 24.22.3 / CPython 3.12.16）。Windows 形态 stage（P5 搬迁/打包消费方）仍 not-executed（D12）。

说明：本 track 夹具（Pi acceptance TEST_CASE）自分期前缀、不消费外部 stage；上述 linux stage 是 gate 1 的备齐取证并验证 1.7.0 vendor 锁/补丁链在本机可复现。nppm 闭包复用本机 npm 缓存，registry 访问限于既有脚本锁定清单（--ignore-scripts）。

## Phase 2 — 工作包 B：P5 探针（2026-12-09，本机 not-executed）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| 探针实跑尝试 | `pwsh scripts/pi_p5_release_probe.ps1 -Language en -OutDir build-logs/pi-p5-2ce21996` | **127** | `zsh: command not found: pwsh` → 解释器缺失，探针未执行 |
| 解释器存在性 | `command -v pwsh powershell pwsh-preview` | 非 0 | 均不存在（BASELINE §6） |
| 静态 guard 引用（自证，非运行） | `scripts/pi_p5_release_probe.ps1:81-83` | — | pwsh < 7.4 → `Write-Host '…nothing was executed.'; exit 3` |
| 静态 guard 引用（自证，非运行） | `scripts/pi_p5_release_probe.ps1:137-143` | — | `-not $IsWindows` → `New-Report -Status 'not-executed' -Executed $false` + exit 3（子代理 #2 P3-3 修正行号） |
| 门控测试默认跳过 | `ctest -R test_pi_p4_real_model -j1`（build-dev 内） | 0 | `OK (skipped=1)`、`100% tests passed out of 1`（无 `SICNU_PI_P4_REAL` 门控 → 默认 skip，语义 ✓） |

- 归因（autonomy #2 分类）：**环境缺失**（非脚本缺陷、非包内容缺陷）——探针 Windows-only by design（脚本头注释与 windows-packaging.md「Exit codes: … 3 the host cannot run the probe (non-Windows …)」）。
- 处置：不安装未授权工具链（D3）；不修改探针脚本（静态审读未发现新缺陷）；gate 2 的 `path_isolated/system_node_found/system_python_found` 断言**不可达**，如实标注 not-executed（不伪造 guard 运行报告——上一波撤回先例）。
- 矩阵「离线·搬迁」行 → **not-executed**（命令与退出码缺位即证据）。

### git status --porcelain（Phase 1+2 commit 前）

```text
 M .planning/pi-p4-p5-execution-and-default-flip/EVIDENCE.md
```

## Phase 3 — 工作包 C：P4 夹具 / 真实采样（2026-12-09）

### 构建取证（-j2 硬约束）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| configure | `cmake --preset dev-default -DOpenCV_DIR=~/.cache/exp-rs-agent/opencv5-prefix/... -DCMAKE_BUILD_RPATH=... -DFETCHCONTENT_SOURCE_DIR_PYBIND11=<main>/build-dev/_deps/pybind11-src -DFETCHCONTENT_SOURCE_DIR_CATCH2=<main>/build-dev/_deps/catch2-src`（D4） | 0 | `Generating done (33.5s)` |
| 构建（首次，被宿主重启中断） | `cmake --build build-dev --target test_python_agent_gui_delivery test_agent_backend_default test_r31_t02_gui -j2`（日志 `build-targets-1.log`） | 中断于 43% | 宿主重启杀进程（环境事件，如实保留；已编译对象复用） |
| 构建（续跑） | 同一命令（日志 `build-targets-2.log`） | **0** | `[100%] Built target test_r31_t02_gui`；三个二进制就绪（test_python_agent_gui_delivery 59,194,912 B；test_agent_backend_default 32,669,456 B；test_r31_t02_gui 58,365,928 B） |
| 修复后重建 | `cmake --build build-dev --target test_python_agent_gui_delivery -j2`（日志 `build-targets-3.log`） | **0** | 增量重编 1 TU + 链接（修复前二进制 59,194,912 B / 修复后 59,195,312 B——子代理 #3 P3-4 标注） |
| 资源监视 | 60 s 间隔（`build-logs/resource-monitor.log`） | — | load 峰值 ~5.3（16 核，< 1.5×16=24），cc1plus ≤ 3 → 全程保持 `-j2`，无降级触发 |

### 红跑复现（D8，未修复 master 上的夹具）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| 红跑（首次观察） | `QT_QPA_PLATFORM=offscreen python3 scripts/pi_p4_acceptance.py --language en --runs 1`（日志 `build-logs/p4-red-run-1.log`；当次报告随绿跑被同路径覆盖——#2 P3-5 / #3 P2-3 指出） | **1** | `run 1: failed`；测试二进制 exit 42；**`test_python_agent_gui_delivery.cpp:598: FAILED: REQUIRE( file.open( QIODevice::ReadOnly ) )`**（31 断言中 30 过 1 失败）——恰为 BASELINE §8 预测的第一失败点 |
| 红跑（归档复现，Phase 7） | `git checkout 2ce21996 -- tests/… scripts/…` 后重建未修复二进制；`…pi_p4_acceptance.py --language en --runs 1 --evidence-dir build-logs/pi-p4-real-red`（日志 `p4-red-run-2.log`，报告 `build-logs/pi-p4-real-red/report-en.json` 独立留存，不覆盖绿报告） | **1** | 报告 `status: failed`、二进制 exit **42**（第二次独立复现）与同一 `:598 REQUIRE(file.open)` 失败（31/30/1）**全部落入独立工件**；随后恢复修复版并重建（`build-targets-green-restore.log` exit 0，二进制 59,195,312 B）。归因：master 版本漂移（#2256 未同步 #2254 夹具），非环境残留 |

### D8 修复（10 项，全部在 #2254 新增的 Pi acceptance fixture 代码区（仅被该 TEST_CASE 使用）+ 驱动报告字段内）

| # | 文件:位置 | 变更 |
| --- | --- | --- |
| 1 | `tests/test_python_agent_gui_delivery.cpp:640-651` | 新增平台条件常量 `kPiAcceptanceNativeTarget` / `kPiAcceptanceNodeExecutableName`（镜像 `pi_process.cpp:44-54` 与 `test_r31_t02_gui.cpp:192-202` 模式） |
| 2 | 修复前 `:663` / 修复后 `:677` | kRecipeKeys 末项 → `vendor/pi/pi-1.7.0-runtime.lock.json` |
| 3 | 修复后 `:690` 附近（addSdkFile node 行） | staged node 文件名 → 平台条件常量（Linux = `node`） |
| 4/5 | `:707/:708` | sdkReceipt `target` → 平台条件常量；`pi_version` → `1.7.0` |
| 6/7 | `:748/:749` | requires_sdk `target`/`pi_version` → 同上 |
| 8 | main.mjs 模板 | ready metadata `piVersion` → `'1.7.0'` |
| 9 | 证据 JSON ×2（real/fixture 尾部） | `pi_version` → `1.7.0` |
| 10 | `scripts/pi_p4_acceptance.py:209-210` | 报告 `sdk.pi_version` → `1.7.0`（附 pin 来源注释） |

验证：`rg -n '1\.5\.2' tests/test_python_agent_gui_delivery.cpp scripts/pi_p4_acceptance.py` → 0 命中（exit 1）；`python3 -m py_compile scripts/pi_p4_acceptance.py` → 0；重建 exit 0。

### 绿跑（修复后）

**host-Node 限定（子代理 #2 P3-10）**：fixture 分阶段前缀的 node 为宿主 Node v24.21.0（`SICNU_TEST_HOST_NODE_EXECUTABLE`），receipt/ready metadata/报告中的 `24.22.3` 是产品钉值常量而非运行时实测；本行证据是 host-Node 协议夹具级别，不是打包 24.22.3 运行时的验证。

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| **gate 1（en）** | `QT_QPA_PLATFORM=offscreen SICNU_PI_P4_SCREENSHOT_DIR=build-logs/pi-p5-screenshots python3 scripts/pi_p4_acceptance.py --language en --runs 1`（日志 `p4-green-en-1.log`） | **0** | `run 1: passed`；报告 `report-en.json` `status: passed`、`sdk {pi_version: 1.7.0, node_version: 24.22.3}`；oracle 10 项：9 布尔 true + `asset_id` 字符串（`e8740627-…`）；metrics：backend=pi、**cost_status=unpriced、cost=null**、first_model_delta_us=178936、elapsed_us=179094、tokens={input 24, output 12, totalTokens 36} |
| **gate 1（zh_CN）** | 同命令 `--language zh_CN`（日志 `p4-green-zh-1.log`） | **0** | `run 1: passed`；`report-zh_CN.json` `status: passed`（语言绑定 appliedLanguage 校验通过） |
| 截图 | 同上（`SICNU_PI_P4_SCREENSHOT_DIR`） | — | `build-logs/pi-p5-screenshots/{approval,approval-full,result,restored}-{en,zh_CN}.png` 共 **8 张**（`QWidget::grab()` 离屏生成）。**来源注记**：这是 **P4 夹具驱动**的截图（Linux），非 P5 探针产物（探针未执行）；沿用该目录名仅为使截图落入 gate 5 脱敏扫描 glob 覆盖（先例同款处理） |
| **P4 real（无凭据）** | `python3 scripts/pi_p4_acceptance.py --language en --runs 1 --real`（日志 `p4-real-notexecuted-1.log`） | **3** | 报告 `report-en-real.json` `status: not-executed`；`config_probe` 五项布尔全 false；`not_executed_reason` 原文写入报告 |
| 回归 agent_backend | `ctest -R 'agent_backend::' -j1`（build-dev） | **0** | 2/2 Passed（`Fresh settings select the documented default conversation backend` + `Explicit native and pi selections stay reachable in both directions`） |
| 参照回归 r31_t02_gui | `ctest -R 'r31_t02_gui::' -j1` | **0** | 2/2 Passed（同一分阶段 host-Node 技术在 1.7.0 上的既有绿证，环境健康） |
| 门控 case 默认跳过 | `ctest -R 'python_gui::Pi acceptance' -j1` | 0 | `Skipped`（无 `SICNU_PI_P4_ACCEPTANCE` 门控不计失败 ✓） |

### bonus — Python mask GUI 四组合在本机的尝试与归因（非 GOAL 交付项）

尝试以三 stage 为输入运行 master 既有 `python_gui::Approved Python GUI calls deliver…` 四组合（Native/Pi × en/zh，python mask oracle），两次尝试均失败并完成归因：

| 尝试 | 命令 | 结果 | 归因 |
| --- | --- | --- | --- |
| A（经 ctest） | `env SICNU_TEST_PYTHON_ENV_ROOT=… SICNU_TEST_PI_PRODUCT_PREFIX=build-logs/pi17-stages/product-linux SICNU_PYTHON_EXECUTABLE=…/python-linux/libexec/sicnu-geo-rs/python/bin/python3 ctest --test-dir build-dev -R 'python_gui::Approved'`（日志 `build-logs/p4-fourway-linux-1.log`） | Failed：4 组均 `python.runtime_version_unsupported`，`bootstrap_interpreter=/usr/sbin/python3.14` | **测试基础设施钉值**：`cmake/SicnuTestEnv.cmake:159-165`（#730）对 ctest 测试设置 `SICNU_PYTHON_EXECUTABLE=set:${Python_EXECUTABLE}`（=构建 CPython 3.14），覆盖外部传入的 3.12.16 stage → 探针选 3.14 → 版本拒绝 |
| B（直接二进制，绕 ctest） | 同 env 直接运行 `build-dev/tests/test_python_agent_gui_delivery 'Approved Python GUI calls deliver*'` | Failed：`bootstrap_interpreter=…/pi17-stages/python-linux/…/python3`、`bootstrap_python_version=3.12.16`、`error_code=python.environment_missing` | **env root 未预准备**：`python_environment.cpp:592`「call python:environment with action=prepare」；测试在 :177 先 REQUIRE ready、无 prepare 前序；本机无 CLI/非交互入口调用 prepare（GUI 首次 python 任务路径被该 REQUIRE 前置阻断） |

结论：python mask GUI 四组合在本机 **not-executed**（两项独立阻塞均有精确归因）；数据层 oracle 已由 Phase 1 Python stage smoke 证明（9 有效/4 变化/2 连通域）。D7 的 Windows 宿主映射结论不变。

### git status --porcelain（Phase 3 commit 前）

```text
 M .planning/pi-p4-p5-execution-and-default-flip/DECISIONS.md
 M .planning/pi-p4-p5-execution-and-default-flip/EVIDENCE.md
 M scripts/pi_p4_acceptance.py
 M tests/test_python_agent_gui_delivery.cpp
```

## P4-REAL（真实模型采样）

status: **not-executed**

- 依据（2026-12-09 探测 + 实跑）：五前置（凭据/端点/模型环境变量、已装 Pi product 前缀、受管 Python env root）全部缺失——驱动 `--real` 实测 **exit 3**，报告 `build-logs/pi-p4-real/report-en-real.json` 写入 `status: not-executed`、`not_executed_reason` 原文与 `config_probe` 五项布尔全 false（EVIDENCE Phase 3 表）。
- **所需变量名**：`_TEST_ENV_NAMES` 的五个键（`key` / `endpoint` / `model` / `prefix` / `python_root`）逐字定义在 `scripts/pi_p4_acceptance.py:82-92`（测试二进制读取同一组名字）。此处不转录字面名称：其中凭据项的名称含凭据后缀约定（`_TEST_ENV_NAMES["key"]`），转录会命中 gate 5 脱敏扫描模式（先例 D5 同处理）；名称在源文件逐字可查，存在性布尔已由报告 JSON 记录。**gate 4 调和**：逐字名称见 `BASELINE.md` §5 表（该文件不在 gate 5 扫描范围），本节按 D5 代称规则引用角色键（子代理 #3 P2-4）。
- 采样记录：**0 次真实调用**（不伪造）。重试预算（单次 ≤15 min、总 ≤6 次、间隔 ≥10 s）未消耗。
- 驱动/测试门控语义复核：`test_pi_p4_real_model` 默认 skip（`OK (skipped=1)`，Phase 2 表）；acceptance TEST_CASE 在 `SICNU_PI_P4_REAL=1` 且缺前置时 SKIP 并逐名列缺项（代码路径 `test_python_agent_gui_delivery.cpp:991-1004`，子代理 #2 P3-2 校正行号；本轮未触发——驱动在 env 门控处即返回 3）。
- 脱敏断言（gate 5）：见 Phase 4 节。

## Phase 4 — 脱敏复核 + P4 报告（2026-12-09）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| gate 5 扫描（GOAL 原命令） | `rg -n -i 'sk-\|api[_-]?key\|Bearer ' .planning/pi-p4-p5-execution-and-default-flip/EVIDENCE.md build-logs/pi-p4-real/ build-logs/pi-p5-*/`（Phase 7 终态实跑） | 0（1 行命中 = 本检查命令自身，明文豁免） | 初扫曾 1 处非命令命中（EVIDENCE 凭据探测行的变量名 `_API_KEY`）→ 按 D5 代称规则改写 → 终态唯一命中为本命令自身行；`build-logs/pi-p4-real/` 与 `build-logs/pi-p5-screenshots/` 0 命中；补充扫描 `build-logs/pi-p4-real-red/`（红跑归档）→ 0 命中（exit 1）。子代理 #2 P2-2 / #3 P1-1 已闭环 |
| 报告 JSON 审计 | `python3` 逐文件检查密钥前缀、鉴权头、端点、模型名、loopback 字面量 | 0 | `report-en.json`、`report-zh_CN.json`、`report-en-real.json`、`run-{en,zh_CN}-1.json` 全部 0 命中；报告无密钥/端点/模型值，仅结构化元数据（oracle/metrics/config_probe/耗时/tool_call_ids）与已脱敏控制台尾（子代理 #2 P2-2/P3-6 措辞修正） |
| 截图目录 | 密钥前缀模式扫描 `build-logs/pi-p5-screenshots/`（命令字面量含敏感模式，按 gate 5「检查命令自身除外」豁免）+ fixture 内建断言（密钥不得出现在 UI/trace：`test_python_agent_gui_delivery.cpp:1222`（real）、`:1448`/`:1474`（fixture），子代理 #2 P3-1 校正行号） | 0 | 0 命中；8 张 PNG 正常 |
| 真实报告终态 | `report-en-real.json` → `status: not-executed`、五布尔 false、reason 原文 | — | 与 P4-REAL 节一致 |

### git status --porcelain（Phase 4/5 合并提交前）

```text
 M .planning/pi-p4-p5-execution-and-default-flip/EVIDENCE.md
 M docs/development/pi-product-agent/implementation-ledger.md
 M docs/development/pi-product-agent/windows-packaging.md
```

## Phase 7 — 复核发现修复与终态验证（2026-12-09）

三份审查（#1 基线 / #2 对抗 / #3 Standards-Spec）发现合计 **P0=0、P1=2（均为文档准确性，fixed）**；全部 disposition 逐条记录于 `REVIEW_LOG.md`。修复要点：gate 5 声明改为终态实测（本命令自身唯一豁免）；红跑以未修复源码重建并独立归档复现（exit 42 二次确认）；BASELINE §5 变量名改角色代称、D5 陈述校正；开放 PR 基线更新（8 个，#2268/#2323 重叠面记录）；矩阵语义改 fixture-mock/fixture-level + 覆盖边界；行号/措辞/日志留存等 P3 全修。

| 终态验证 | 命令 | 结果 |
| --- | --- | --- |
| gate 5 | GOAL 原命令（Phase 4 行） | 唯一命中 = 检查命令自身（豁免）；其余 0 命中 |
| gate 8 | `grep -cE '\| P0 \||\| P1 \|.*open' .planning/…/REVIEW_LOG.md` | **0** |
| gate 9 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" .planning/…/GOAL.md \| grep -vc "grep -E"` | **0** |
| 存在性断言 ×2 | `docs/agents/goal-template.md`「存在性断言」节两条命令（Phase 8 复跑） | 输出为空（通过） |
| 回归日志留存 | `build-logs/ctest-agent-backend.log`（2/2 Passed）、`ctest-r31-reference.log`（2/2 Passed）、`ctest-gate-skip.log`（Skipped） | 已留存（#2 P3-9/#3 P2-6 闭环） |
| 红跑工件 | `build-logs/pi-p4-real-red/report-en.json`（status failed、binary exit 42、:598 REQUIRE、31/30/1）+ `p4-red-run-2.log` | 独立归档（不覆盖绿报告） |

## Phase 5 — 工作包 D：默认切换判定与台账（2026-12-09）

| 检查 | 命令 / 位置 | 退出码 | 结果 |
| --- | --- | --- | --- |
| 默认切换判定 | 验收矩阵逐行（下表） | — | 「离线·搬迁」not-executed → 条件不满足 → **`default-flip: not-executed`**；`agent_copilot_dock_widget.cpp:245` 保持 `"native"`（本 track 未改动该文件；Native 回退路径保留） |
| `test_agent_backend_default` | `QT_QPA_PLATFORM=offscreen ctest -R 'agent_backend::' -j1` | 0 | 2/2 Passed：文档化默认 = native；显式 pi/native 双向可达（回退可达性 ✓，gate 6 else 分支） |
| 台账 P4/P5 行 | `docs/development/pi-product-agent/implementation-ledger.md` | — | 新增「2026-12-08 基线 / 2026-12-09 实跑对照（master@2ce21996，SDK 1.7.0）」节；阶段表 P4/P5 两行更新（gate 7：含 2026-12-08 与 2026-12-09 结论行） |
| `windows-packaging.md` 探针节 | 同文件「Release probe」 | — | 增补宿主前提注记（2026-12-09 复核：Linux 无解释器 → 未执行；非 Windows guard exit 3 设计不变；三 stage 可 Linux 形态备齐） |
| `model-validation.md` | 「Acceptance driver」节 | — | **无需修改**：驱动接口/语义/脱敏策略未变；报告 SDK 钉值更新已在 Phase 3 修复（该节未陈述版本字面量） |

### git status --porcelain（Phase 4+5 commit 前）

```text
 M .planning/pi-p4-p5-execution-and-default-flip/EVIDENCE.md
 M docs/development/pi-product-agent/implementation-ledger.md
 M docs/development/pi-product-agent/windows-packaging.md
```

## 验收矩阵逐行（GOAL Mission 三行 + 环境/NDVI 行）

| 行 | 命令 | 退出码 | 截图 | 状态 |
| --- | --- | --- | --- | --- |
| SDK 与模型兼容 | fixture 驱动 en/zh_CN（staged Pi prefix + 真实 `sicnu.pi/1` + protocol.mjs/checkpoint.mjs + usage/metrics） | 0/0 | `build-logs/pi-p5-screenshots/approval-full-{en,zh_CN}.png` | **fixture-mock passed**（进程内受控 wrapper，不发起 HTTP——`test_python_agent_gui_delivery.cpp:1352` 注释「never contacts any endpoint」；本地 OpenAI 兼容服务 not-executed；真实 StepFun 见 P4-REAL → not-executed） |
| 离线·搬迁 | `pwsh scripts/pi_p5_release_probe.ps1 -Language en -OutDir build-logs/pi-p5-2ce21996`（EVIDENCE Phase 2；OutDir 未产生内容，空目录已在 Phase 7 清理） | **127** | —（无产物；**不伪造截图**） | **not-executed**（Linux 无 pwsh/MSVC；D3/D6；探针非 Windows guard 设计为 exit 3 + `executed:false`） |
| 结果界面 | fixture 驱动（结果卡 assetId + `agentShowResult` 动作断言 + GDAL 12 像元 oracle） | 0/0 | `build-logs/pi-p5-screenshots/result-{en,zh_CN}.png` | **fixture-level passed**（未覆盖「工程重开仍可读」，见覆盖边界） |
| 双语 | fixture 驱动（en + zh_CN，appliedLanguage 绑定 + 译文标签断言） | 0/0 | `build-logs/pi-p5-screenshots/{approval,approval-full,result,restored}-{en,zh_CN}.png`（8 张） | **fixture-level passed**（未覆盖错误弹窗/任务标题/真实重启，见覆盖边界） |
| NDVI（方案第 9 节） | fixture 12 像元 NDVI=0.5、EPSG:32648、GeoTIFF、assetId、血缘、审批门、恢复无重放；Python stage smoke `valid_pixels=9/changed_pixels=4` | 0 | —（数据层） | fixture 通过；python mask **GUI 四组合 not-executed**（ctest #730 钉值 + env root 未预准备，见 Phase 3 bonus/D7） |

**oracle 覆盖边界（如实标注，子代理 #3 P2-1）**：fixture 行为 `rs:spectral_index` 单输入 12 像元 NDVI=0.5 场景（1 条输入血缘）；方案第 9 节 NDVI 行的 python 变化掩膜子场景（9 有效/4 变化、NoData 255、2 输入血缘、脚本/环境身份）仅在 Python stage smoke 数据层通过，GUI 路径未执行；「结果界面」行未验证工程保存/重开读取；「双语」行未验证错误弹窗、Python 环境/脚本任务标题与保存语言后真实重启。「SDK 与模型兼容」行为进程内 mock，不是本地 OpenAI 兼容服务调用。矩阵其余行（默认行为收口/宿主权威/审批/取消故障/依赖许可/回归）中，本 track 仅覆盖审批门与回归子集（见 Phase 3 表），其余为前序阶段范围。

→ 矩阵未全行通过（离线·搬迁 not-executed）→ 按 D10：默认常量不翻转，`default-flip: not-executed`（本 Phase 落定）。

## OUT_OF_SCOPE

| # | 发现 | 证据 | 级别/去向 |
| --- | --- | --- | --- |
| O1 | `src/agent/CMakeLists.txt:294-299` 的 `CMAKE_CONFIGURE_DEPENDS` 仍列已删除的 `vendor/pi/runtime.lock.json`（digest 实际由 `prepare_pi_product.py --print-recipe-digest` 计算，功能无损；依赖追踪项过期） | `ls vendor/pi/` 无该文件；`src/agent/CMakeLists.txt` 原文 | P2（非本 track 写范围；交 03/后续清理） |
| O2 | `cmake/SicnuTestEnv.cmake:159-165`（#730）对所有 ctest 测试钉 `SICNU_PYTHON_EXECUTABLE=构建 CPython`，覆盖外部 3.12 受管环境意图——任何以 ctest 验证打包 3.12 运行时（Linux）的路径都会被该钉值短路 | EVIDENCE Phase 3 bonus 尝试 A 的复现与 `SicnuTestEnv.cmake` 原文 | P2（测试基础设施设计约束；交后续 Linux 运行时验证 track，不涉及密钥/安全） |
| O3 | `agent_copilot_dock_widget.cpp` 默认值随 master 行号漂移（上波 :204 → 本轮 :245），内容未变 | BASELINE §4 | 信息性 |
| O4 | `scripts/pi_p5_release_probe.ps1:95` `New-Report` 无条件写 `platform='windows'`——非 Windows guard 生成的 not-executed 报告也会误写平台（pre-existing，#2254 引入；本 track 未运行探针，不产生假通过） | `scripts/pi_p5_release_probe.ps1` 原文（子代理 #2 P3-11） | P3（交探针后续维护；本 track 未实跑暴露，不改） |
| O5 | P4 验收夹具与驱动硬编码 SDK `1.7.0`（测试 6 处 + `scripts/pi_p4_acceptance.py:210`）——03（#2268，1.8.0）合入后 lock 将改名 `pi-1.8.0-runtime.lock.json` 且 verify/handshake 升 1.8.0，夹具会再次失配并要求重跑 | `rg -n '1\.7\.0' tests/test_python_agent_gui_delivery.cpp scripts/pi_p4_acceptance.py`；03 分支未同步夹具（REVIEW_LOG #1 C 节） | P2 后续义务（写入口 PR_BODY「后续风险」与台账对照节） |

## 存在性断言（runbook 第 6 步，2026-12-09 最终提交前执行）

照 `docs/agents/goal-template.md`「存在性断言」节两条命令（`<本 GOAL.md>` = `.planning/pi-p4-p5-execution-and-default-flip/GOAL.md`，worktree 根执行）：

1. 技能引用存在性（`grep -ohE '\.agents/skills/[a-z-]+/SKILL\.md'` 遍历 6 个文件 → `sort -u` → 逐个 `test -e`）→ **输出为空**（无 MISSING 行），通过。
2. 文档/规划路径存在性（`grep -ohE '`docs/agents/…`|`review/…`|`\.planning/…`'` → `tr -d '`'` → 逐个 `test -e`）→ **输出为空**，通过。

### git status --porcelain（Phase 8 提交前）

```text
（工作树已 clean：6 个 commit 全部就绪，无未提交修改）
```

## Phase 8 — Push 与 PR（2026-12-09）

| 步骤 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| push | `git push -u origin zcode/pi-p4-p5-execution-and-default-flip` | **0** | `* [new branch] … -> origin/…`；跟踪分支已设置（无 hook/BLOCKED 错误，无需重试；未 force push） |
| PR | `gh pr create --base master --head zcode/pi-p4-p5-execution-and-default-flip --title "feat(pi): P5 发布探针与 P4 真实采样实跑取证，达标后默认后端切换" --body-file .planning/pi-p4-p5-execution-and-default-flip/PR_BODY.md` | **0** | **https://github.com/WindWang2/exp-rs/pull/2324**（Do not merge；未等待远端检查——本 track 不做 CI 取证） |

Track 终态：7 个 commit（`b890946973` → `d70b4c935c` + 本节记录 commit）叠加于 `origin/master@2ce21996`；worktree 保留至合并后移除（GOAL Exit 条款）。
