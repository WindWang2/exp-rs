# EVIDENCE — pi-acceptance-host-agnostic-202612

证据政策：每条能力断言映射到本地命令 + 退出码，或显式标注 `not-executed`。本地构建/测试证据仅存本文件与 `build-logs/`（本地目录）。SDK 版本：**1.10.0**。

## 预算计量

| Phase | 结束时间 | 工具调用次数（约） | 触及文件数 | 备注 |
| --- | --- | --- | --- | --- |
| 0 | 2026-12-20 | ~30 | 7（planning 5 + .gitignore + worktree） | 侦察含 origin/master 状态全量核实；无超包线 |

## Phase 0 — 基线审计 + 前置自检（2026-12-20）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| fetch | `git fetch origin --prune` | 0 | 完成 |
| origin/master | `git rev-parse origin/master` | 0 | `07758c42c74ca69b086eec7239b284142fd71fe4`（与 GOAL 基线一致） |
| 增量提交 | `git log --oneline 07758c42c..origin/master` | 0 | 空输出（基线无漂移） |
| 本地 master 滞后 | `git rev-list --count master..origin/master` | 0 | 441（D1：全部工作以 worktree=origin/master 为准） |
| gh 登录态 | `gh auth status` | 0 | OK（WindWang2） |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName` | 0 | `[]`（零重叠，D2） |
| #2582 | `git merge-base --is-ancestor c75c769409 origin/master` | 0 | 已合入；夹具版本解耦在位（SICNU_PI_SDK_VERSION 注入 + pi-* lock 唯一匹配） |
| 产品钉值 | `grep -n 'QLatin1String( "1\.10\.0" )' src/agent/runtime/pi_process.cpp` | 0 | `:265`、`:561` |
| 第四波 04 | `git branch -r \| grep p4-p5-windows-host`；`gh pr list --state all --head zcode/pi-p4-p5-windows-host-execution` | 1 / 0 | 无分支、无 PR（GOAL 表述成立） |
| #730 语义 | BASELINE §5（`:151` PARENT_SCOPE 普通变量；`:174` ENVIRONMENT_MODIFICATION；`:291` CTestCustom ctest 进程 env；ctest 读 configure 期 `${Python_EXECUTABLE}`） | — | 语义表落盘 |
| pwsh | `command -v pwsh pwsh-preview powershell` | 1 | 不存在 → `.ps1` 探针本机 not-executed（D10） |
| stage 目录 | `ls build-managed ~/projects/rs-studio/pi18-stages build-logs/pi17-stages` | 非 0 | 均不存在 → Phase 1 全新备齐 |
| 系统 Node/Python | `node --version`；`python3 --version` | 0 | v24.21.0；3.14.10（另 `~/.local/bin/python3.12` 在位） |
| 工具链 | `cmake --version`；`ninja --version`；`g++ --version` | 0 | 4.5.1 / 1.13.2 / 16.2.1 |
| 凭据探测 | 逐变量存在性（不打印值；角色代称见 D8，逐字名在 `scripts/pi_p4_acceptance.py:82-92`） | — | key/endpoint/model/prefix/python_root 五项全部 UNSET |
| 默认常量 | `grep -n 'conversationBackend' src/agent/agent_copilot_dock_widget.cpp` | 0 | `:243` combo addItem；`:245` QSettings fallback `"native"`（D3） |
| dispatch 工作流 | `git show origin/master:.github/workflows/platform-tests-optin.yml` | 0 | workflow_dispatch；inputs test_regex/targets；jobs macos-test-tier；permissions contents:read |
| 预设清单 | CMakePresets.json 解析 | 0 | 无 `build-dev` → D4 取 `linux-dev` |
| 探针 schema 现状 | `grep -n 'sicnu.pi-p5' scripts/pi_p5_release_probe.ps1` | 0 | `sicnu.pi-p5-release-probe/1` → D5 统一为 `sicnu.pi-p5-report/1` |
| worktree | `git worktree add ../exp-rs-pi-acceptance-host-agnostic-202612 -b zcode/pi-acceptance-host-agnostic-202612 origin/master` | 0 | 建立于 `07758c42c7` |
| 白名单自检 | `git check-ignore -v .planning/pi-acceptance-host-agnostic-202612/GOAL.md` | 1（无输出） | 通过（runbook 第 2 步） |

## P4-REAL（真实云端模型采样）

status: **not-executed**（Phase 0 探测，Phase 2 后复核）

- 依据：五个前置变量全部 UNSET（上表）——驱动 `--real` 实测 exit 3、报告 `status: not-executed`、`config_probe` 五布尔全 false（Phase 2 落实后回填命令与退出码）。
- 所需变量名（角色代称，D8）：key / endpoint / model（凭据三件）+ prefix（已安装 Pi product 前缀）+ python_root（已预准备受管 Python env root）。逐字名在 `scripts/pi_p4_acceptance.py:82-92`；后两者由本 track WP-A 备齐（build-managed stage），前三者需用户提供真实凭据后才可执行。
- 采样记录：0 次真实调用（不伪造）。重试预算（单次 ≤15 min、总 ≤6 次、间隔 ≥10 s）未消耗。

## Phase 1（备齐与实现）— stage 备齐 + SicnuTestEnv opt-in（2026-12-20）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| 受管 stage 备齐 | `bash scripts/ci/prepare_managed_env.sh`（日志 `build-logs/managed-env-prepare-1.log`） | **0** | `prepared: python-runtime pi-sdk pi-product`；receipt 三份在位（`build-managed/*/share/sicnu-geo-rs/*.json`）；Pi **1.10.0** / Node **24.22.3** / CPython **3.12.16** + 23 离线 wheels |
| stage 解释器 | `build-managed/python-runtime/libexec/sicnu-geo-rs/python/bin/python3 --version` | 0 | 3.12.16 |
| stage Node | `build-managed/pi-sdk/libexec/sicnu-geo-rs/node/node --version` | 0 | v24.22.3 |
| SicnuTestEnv opt-in | `cmake/SicnuTestEnv.cmake` 编辑（`SICNU_TEST_PACKAGED_PYTHON` 不设 = 零行为变化；设且存在 → `SICNU_PYTHON_EXECUTABLE`/`PYTHONEXECUTABLE` 钉值改指打包解释器，FATAL 缺失即拒；`PYTHONHOME` 仍描述构建解释器，D7） | — | 4 处：opt-in 块 / PARENT_SCOPE 披露变量 / `_mods` 两行 / CTestCustom 传参 + STATUS 消息 |
| configure（基线，无 opt-in） | `cmake --preset linux-dev`（日志 `build-logs/configure-1.log`） | **0** | `Test harness env (#730): PYTHONHOME=/home/kevin/.local/share/uv/python/cpython-3.12.15… SICNU_PYTHON_EXECUTABLE pin=/home/kevin/.local/bin/python3.12`（消息新增 pin 披露） |
| 构建（进行中） | `cmake --build .build/linux-dev --target test_python_agent_mvp test_python_agent_gui_delivery test_agent_backend_default -j2`（日志 `build-logs/build-targets-1.log`；60 s 资源日志 `build-logs/resource-monitor.log`） | — | 3728 目标；-j2 全程，load ≤10.3（16 核 < 24 阈值），RSS ≤ 2.7 GiB（远低于降级线） |

## Phase 1（实跑验证）— 工作包 A：解除 #730 与 GUI 四组合实跑（2026-12-20/21）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| 构建 | `cmake --build .build/linux-dev --target test_python_agent_mvp test_python_agent_gui_delivery test_agent_backend_default -j2`（`build-logs/build-targets-1.log`，资源日志 60 s 间隔） | **0** | 3728 目标；load 峰值 ~10.3（16 核 < 24），RSS ≤ 2.8 GiB——全程 `-j2` 无降级 |
| opt-in reconfigure | `cmake --preset linux-dev -DSICNU_TEST_PACKAGED_PYTHON=<stage python3>`（`configure-2.log`） | **0** | `Test harness env (#730): … SICNU_PYTHON_EXECUTABLE pin=…/build-managed/python-runtime/libexec/sicnu-geo-rs/python/bin/python3`；`CTestCustom.cmake:25` 同值（configure 产物核对） |
| 受管 env root 预置 | `SICNU_TEST_PYTHON_ENV_ROOT=… ctest -R 'test_python_agent_mvp::Python agent prepares an environment' -j1`（`ctest-mvp-prepare.log`） | **0** | **100% tests passed out of 1**（22.9 s）；venv `geospatial-v1-py312-965bde4219358d0c` + `ready.json`（profile geospatial-v1、lock 哈希一致） |
| **所用 Python 路径（gate 1 义务）** | `ready.json` → `bootstrap_interpreter` | — | **`…/build-managed/python-runtime/libexec/sicnu-geo-rs/python/bin/python3`（打包 stage 3.12.16，bundle 全链校验 `runtime_source: bundled`）**；venv 解释器 `…/python-env-root/geospatial-v1-py312-965bde4219358d0c/bin/python` |
| 四组合尝试 1 | `ctest -R 'python_gui::'`（无 `SICNU_TEST_PI_PRODUCT_PREFIX`） | 0（部分 skip） | native en/zh 两组合实跑通过并出截图；Pi 两组合 SKIP（缺 Pi 前缀）——诚实保留 |
| 四组合尝试 2 | 同上 + 合并前缀（node_modules **符号链接**装配） | **8** | Pi 组合 `REQUIRE(approval != nullptr)` 失败于 :375：`stage=Failed \| error=The Pi conversation could not continue`；归因（diagnosing-bugs 流程）：`pi_process.cpp` `inventory()` 对三 SDK 根执行 `noLink()`——**符号链接一律拒绝**，合并前缀必须真实复制完整 SDK 载荷（非脚本/包/环境残留三类中的"脚本装配缺陷"→ 修装配） |
| **四组合终跑（gate 1）** | `SICNU_TEST_PYTHON_ENV_ROOT=… SICNU_TEST_PI_PRODUCT_PREFIX=…/pi-install（298 MB 全量真实复制）SICNU_PI_P4_SCREENSHOT_DIR=… ctest -R 'python_gui::Approved Python GUI calls deliver' -j1`（`ctest-gui-fourway-3.log`） | **0** | **Passed（33.48 s）— 100% tests passed out of 1**；四组合 en/zh × native/pi 全跑；审批门、TaskCenter 完成、9/4 掩膜 oracle、结果卡、双语标签、Pi en 组合 checkpoint 恢复无重放全部断言通过 |
| 截图 | `build-logs/pi-p5-screenshots/fourway-{en,zh_CN}-{native,pi}.png` | — | 4 张（`QWidget::grab()` 离屏；来源：dev 构建四组合，非发布包——发布包截图由探针交付段产出） |
| backend 默认回归（WP-E gate） | `ctest -R 'agent_backend::' -j1`（`ctest-agent-backend.log`） | **0** | 2/2 Passed：`Fresh settings select the documented default conversation backend` + `Explicit native and pi selections stay reachable in both directions`（默认 native + 双向可达 ✓） |
| schema 测试（gate 4） | `ctest -R test_pi_p5_probe_schema -j1`（`ctest-schema.log`） | **0** | 1/1 Passed（0.01 s）— `.sh`/`.ps1` 字段集合 25 = 25 相等 + schema 字符串 + 步骤名 + 退出码语义锁定 |

四组合覆盖的矩阵行（对照方案第 9 节）：宿主权威（GUI TaskCenter 任务行/完成态/资产 ✓）、审批（审批前 `taskId == -1` + 卡片点击 ✓）、NDVI（9 有效/4 变化、NoData 255、Byte、EPSG:32648、grid 保留、GeoTIFF、2 输入血缘、脚本/环境身份哈希 ✓）、双语（`completedLabel`/`succeededLabel` 双语断言 + appliedLanguage ✓）、结果界面（结果卡 output+assetId；Pi en 组合恢复后资产/任务计数不变 ✓——进程内恢复覆盖，应用重启重开未在本组合覆盖，探针交付段同边界）。

### git status --porcelain（Phase 1+2 提交前）

```text
（提交时粘贴）
```

## Phase 2 — 工作包 B："SDK 与模型兼容"行实跑（2026-12-20，先于 GUI 构建完成——不依赖 C++ 二进制）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| 夹具 | `pi/product-runtime/test/fixtures/openai_server_acceptance.mjs`（新；复用 `openai-server.mjs` SSE 管道；五类脚本化响应；CLI 打印 origin 单行 JSON） | — | `node --check` 语法过 |
| 驱动扩展 | `scripts/pi_p4_acceptance.py --local-service`（sicnu.pi/1 host 客户端；合并安装前缀装配；`py_compile` 过） | 0 | — |
| **本地服务实跑** | `python3 scripts/pi_p4_acceptance.py --local-service --samples 3`（日志 `build-logs/p4-local-service-1.log`） | **0** | `status: passed`；`sdk.pi_version == 1.10.0`；五类覆盖布尔全 true（下表） |
| 采样 1（tool-loop） | 报告 `build-logs/pi-p4-real/report-local-service.json` | — | `settled: completed`、`model_requests: 2`（多轮）、`tool_requests: 1`、`tool_arguments_match: true`（流式两段重组精确相等）、`tool_canonical_id: rs:spectral_index`、usage 帧 = {30,20,0,0,50}、0.393 s、子进程 exit 0 |
| 采样 2（session-followup） | 同报告 | — | `settled: completed`、无工具请求、`ready_frames_before_followup: 1`（会话未重建）、usage 同帧、子进程 exit 0 |
| 采样 3（provider-error） | 同报告 | — | `error_code: MODEL_FAILED`、`settled: failed`、0.191 s、子进程 exit 0 |
| **真实云端采样（P4-REAL）** | `python3 scripts/pi_p4_acceptance.py --language en --runs 1 --real`（日志 `build-logs/p4-real-notexecuted-1.log`） | **3** | 报告 `report-en-real.json`：`status: not-executed`、`config_probe` 五布尔全 false、原因原文在报告；0 次真实调用 |
| 脱敏扫描 | `grep -r -n -i -E 'sk-\|api[_-]?key\|Bearer ' build-logs/pi-p4-real/` | 1（无命中） | 0 命中（报告仅断言布尔/计数，无 origin/key/模型文本） |

**矩阵"SDK 与模型兼容"行 → passed（local-service 驱动级）**：真实产品进程链（staged `pi-product/main.mjs` → `controlled-session.mjs` 真实 SDK 1.10.0 组装 + AuthContext 断言 → `protocol.mjs` 帧校验/预算）× 本地 OpenAI 兼容服务（127.0.0.1 随机端口）× 3 采样 × 五类响应各自断言。真实 StepFun 另列 P4-REAL → not-executed（不混算，方案第 9 节原文要求）。边界如实标注：此行不覆盖 GUI 内嵌路径（其由 fixture/四组合行覆盖）。

### git status --porcelain（Phase 1+2 提交前）

```text
 M .github/workflows/platform-tests-optin.yml
 M .planning/pi-acceptance-host-agnostic-202612/DECISIONS.md
 M .planning/pi-acceptance-host-agnostic-202612/EVIDENCE.md
 M cmake/SicnuTestEnv.cmake
 M docs/ci/queue-governance.md
 M docs/development/pi-product-agent/model-validation.md
 M scripts/pi_p4_acceptance.py
 M scripts/pi_p5_release_probe.ps1
 M tests/CMakeLists.txt
?? build-managed/            （本地 stage，不入库——待 .gitignore 确认忽略）
?? build-logs/               （本地证据目录，gitignore 已含）
?? pi/product-runtime/test/fixtures/openai_server_acceptance.mjs
?? scripts/pi_p5_release_probe.sh
?? tests/test_pi_p5_probe_schema.cpp
```

## Phase 3/4（实现完成，验证待构建/实跑后回填）

| 交付物 | 状态 |
| --- | --- |
| `scripts/pi_p5_release_probe.sh`（新，~340 行；schema 模板 here-doc 单源；guard → build → staging → 搬迁 → 隔离 → 冷启动 → 交付 → 报告；exit 0/1/2/3） | 已写，`bash -n` 过；实跑待 dev/release 构建就绪 |
| `.ps1` schema 对齐 | `ps_version`→`tool_version`、schema 字符串 → `sicnu.pi-p5-report/1`（两行，D5） |
| `tests/test_pi_p5_probe_schema.cpp`（新，source-contract 车道） | 已写；`ctest -R test_pi_p5_probe_schema` 待构建 |
| `platform-tests-optin.yml` `pi-p5-release-probe` 作业 | 已写；`yaml.safe_load` → ok；`rg 'pi-p5-release-probe'` → 2 处；action SHA 全部沿用仓内已验证钉值（cache/upload-artifact 与 ci.yml 同 SHA）；本 track 不触发 |
| `docs/ci/queue-governance.md` | §8 内新增一段（作业语义 + 队列语义 + 退出码处置） |
| `docs/development/pi-product-agent/model-validation.md` | 新增 Local-model-service mode 节 |
| Windows 作业运行 | **not-executed**（GOAL envelope：dispatch 作业本 track 不触发） |

## 验收矩阵逐行（随各 Phase 回填）

| 行 | 状态 | 证据锚点 |
| --- | --- | --- |
| SDK 与模型兼容 | **passed（local-service 驱动级）** | Phase 2 表 + `report-local-service.json` |
| 默认行为收口 | 前序阶段已覆盖（AuthContext 负例 red/green，P0–P4 台账）；本 track 不重复 | — |
| 宿主权威 | **passed（dev 四组合级）** | Phase 1 实跑验证表（TaskCenter 完成/资产/进度断言） |
| 审批 | **passed（dev 四组合级）** | 同上（审批前 taskId==-1 + 卡片点击 + 上图动作经 Pi acceptance 夹具行另证） |
| 取消/故障 | 前序阶段范围（本 track 不重复） | — |
| NDVI | **passed（dev 四组合级）** | 9 有效/4 变化、NoData 255、Byte、EPSG:32648、grid、GeoTIFF、2 输入血缘、脚本/环境身份 |
| 结果界面 | **passed（dev 四组合级；进程内恢复覆盖，应用重启重开未覆盖——如实边界）** | 结果卡 output+assetId + Pi en 组合恢复无重放 |
| 双语 | **passed（dev 四组合级）** | completedLabel/succeededLabel 双语断言 + appliedLanguage + 4 张截图 |
| 离线·搬迁 | pending | Phase 3 探针实跑 |
| 依赖/许可 | 前序阶段范围（receipt 链）；Linux 包边界见 D13 | — |
| 回归 | **passed（agent_backend 2/2）** | `ctest-agent-backend.log` |

## OUT_OF_SCOPE

| # | 发现 | 证据 | 级别/去向 |
| --- | --- | --- | --- |
| O1 | `.ps1` 探针 delivery 段创建空 `managed-env` 目录但不预置（`python:environment` probe 不隐式 prepare）→ Windows 实跑时四组合会在 probe ready 处失败（前序 track 尝试 B 同型根因） | `scripts/pi_p5_release_probe.ps1:288`；`python_environment.cpp` probe requireMarker 路径 | P2（交 Windows 探针后续维护；本 track `.sh` 已按 D14 预置；写范围仅限 `.ps1` schema 对齐） |


## 存在性断言

（Phase 8 回填）
