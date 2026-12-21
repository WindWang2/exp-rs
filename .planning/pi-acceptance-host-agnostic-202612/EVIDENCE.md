# EVIDENCE — pi-acceptance-host-agnostic-202612

证据政策：每条能力断言映射到本地命令 + 退出码，或显式标注 `not-executed`。本地构建/测试证据仅存本文件与 `build-logs/`（本地目录）。SDK 版本：**1.10.0**。

## 预算计量

会话内无 token 计数接口；按 GOAL 以时间、工具调用与触及文件数作为代理指标。Phase 3 的 Release 构建一次实际耗时 107 分钟，超过 90 分钟单次构建预算；失败报告独立归档，后续仅用同一构建 `--skip-build`，未重复发布构建。

| Phase | 结束时间 | 工具调用次数（约） | 触及文件数 | 备注 |
| --- | --- | --- | --- | --- |
| 0 | 2026-12-20 | ~30 | 7（planning 5 + .gitignore + worktree） | 基线审计；无新增漂移 |
| 1 | 2026-12-21 | ~35 | 3（SicnuTestEnv.cmake、tests/CMakeLists.txt、planning） | dev 构建 3728 目标；GUI 四组合实跑 |
| 2 | 2026-12-21 | ~15 | 3（驱动、夹具、model-validation.md） | 本地服务多轮实跑均通过 |
| 3 | 2026-12-21 | ~25 | 4（`.sh`、`.ps1`、schema 测试、planning） | Release 构建超预算一次；探针多轮加固，最终 run11 exit 2（result_ui partial，报告完整） |
| 4 | 2026-12-21 | ~8 | 2（workflow、queue-governance.md） | 仅静态校验，不触发 Windows 作业 |
| 5 | 2026-12-21 | ~10 | 4（三份台账、planning） | 默认不翻转；文档同步 |

## Phase 0 — 基线审计 + 前置自检（2026-12-20）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| fetch | `git fetch origin --prune` | 0 | 完成 |
| origin/master | `git rev-parse origin/master` | 0 | `07758c42c74ca69b086eec7239b284142fd71fe4`（与 GOAL 基线一致） |
| 增量提交 | `git log --oneline 07758c42c..origin/master` | 0 | 空输出（基线无漂移） |
| 本地 master 滞后 | `git rev-list --count master..origin/master` | 0 | 441（D1：全部工作以 worktree=origin/master 为准） |
| gh 登录态 | `gh auth status` | 0 | OK（WindWang2） |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName` | 0 | `[]`（零重叠，D2） |
| #2582 | `git merge-base --is-ancestor c75c769409 origin/master` | 0 | 已合入；夹具版本解耦在位 |
| 产品钉值 | `grep -n 'QLatin1String( "1\.10\.0" )' src/agent/runtime/pi_process.cpp` | 0 | `:265`、`:561` |
| npm latest | `npm view @earendil-works/pi-coding-agent dist-tags.latest --json`（`build-logs/npm-latest-20261221.json`） | **0** | `"1.10.0"`（2026-12-21 实测） |
| 第四波 04 | `git branch -r \| grep p4-p5-windows-host`；`gh pr list --state all --head zcode/pi-p4-p5-windows-host-execution` | 1 / 0 | 无分支、无 PR |
| #730 语义 | BASELINE §5 | — | `:151` PARENT_SCOPE 普通变量；`:174` ENVIRONMENT_MODIFICATION；`:291` CTestCustom ctest 进程 env；ctest 读 configure 期 `${Python_EXECUTABLE}` |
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

### git status --porcelain（Phase 0 首次 commit 前）

```text
 M .gitignore
?? .planning/pi-acceptance-host-agnostic-202612/
```

## P4-REAL（真实云端模型采样）

status: **not-executed**

- 命令：`python3 scripts/pi_p4_acceptance.py --language en --runs 1 --real` → **exit 3**（日志 `build-logs/p4-real-notexecuted-1.log`）。
- 报告：`build-logs/pi-p4-real/report-en-real.json` → `status: not-executed`、`config_probe` 五布尔全 false、原因原文在报告；0 次真实调用。
- 所需变量名（角色代称，D8）：key / endpoint / model（凭据三件）+ prefix（已安装 Pi product 前缀）+ python_root（已预准备受管 Python env root）。逐字名在 `scripts/pi_p4_acceptance.py:82-92`；后两者由本 track WP-A 备齐，前三者需用户提供真实凭据后才可执行。
- 采样记录：0 次真实调用（不伪造）。重试预算（单次 ≤15 min、总 ≤6 次、间隔 ≥10 s）未消耗。

## Phase 1 — 工作包 A：解除 #730 与 GUI 四组合实跑（2026-12-20/21）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| 受管 stage 备齐 | `bash scripts/ci/prepare_managed_env.sh`（`build-logs/managed-env-prepare-1.log`） | **0** | `prepared: python-runtime pi-sdk pi-product`；三份 receipt 在位；Pi **1.10.0** / Node **24.22.3** / CPython **3.12.16** + 23 离线 wheels |
| stage 解释器 | `build-managed/python-runtime/libexec/sicnu-geo-rs/python/bin/python3 --version` | 0 | 3.12.16 |
| stage Node | `build-managed/pi-sdk/libexec/sicnu-geo-rs/node/node --version` | 0 | v24.22.3 |
| SicnuTestEnv opt-in | `cmake/SicnuTestEnv.cmake` 编辑（D7） | — | 未设 `SICNU_TEST_PACKAGED_PYTHON` = 零行为变化；设且存在 → `SICNU_PYTHON_EXECUTABLE`/`PYTHONEXECUTABLE` 钉值改指打包解释器；缺失即 FATAL；`PYTHONHOME` 仍描述构建解释器 |
| configure（基线，无 opt-in） | `cmake --preset linux-dev`（`configure-1.log`） | **0** | `Test harness env (#730): … SICNU_PYTHON_EXECUTABLE pin=/home/kevin/.local/bin/python3.12` |
| dev 构建 | `cmake --build .build/linux-dev --target test_python_agent_mvp test_python_agent_gui_delivery test_agent_backend_default -j2`（`build-targets-1.log`；60 s 资源日志 `resource-monitor.log`） | **0** | 3728 目标；load 峰值 ~10.3（16 核 < 24），RSS ≤ 2.8 GiB——全程 `-j2` 无降级 |
| opt-in reconfigure | `cmake --preset linux-dev -DSICNU_TEST_PACKAGED_PYTHON=<stage python3>`（`configure-2.log`） | **0** | `SICNU_PYTHON_EXECUTABLE pin=…/build-managed/python-runtime/libexec/sicnu-geo-rs/python/bin/python3`；`CTestCustom.cmake:25` 同值 |
| 受管 env root 预置 | `SICNU_TEST_PYTHON_ENV_ROOT=… ctest -R 'test_python_agent_mvp::Python agent prepares an environment' -j1`（`ctest-mvp-prepare.log`） | **0** | **100% tests passed out of 1**（22.9 s）；venv `geospatial-v1-py312-965bde4219358d0c` + `ready.json` |
| **所用 Python 路径（gate 1 义务）** | `ready.json` → `bootstrap_interpreter` | — | **`…/build-managed/python-runtime/libexec/sicnu-geo-rs/python/bin/python3`（打包 stage 3.12.16，`runtime_source: bundled`）**；venv 解释器 `…/python-env-root/geospatial-v1-py312-965bde4219358d0c/bin/python` |
| 四组合尝试 1 | `ctest -R 'python_gui::'`（无 Pi 前缀） | 0（部分 skip） | native en/zh 两组合实跑通过并出截图；Pi 两组合 SKIP（缺 Pi 前缀）——诚实保留 |
| 四组合尝试 2 | 同上 + 合并前缀（node_modules 符号链接） | **8** | Pi 组合 `REQUIRE(approval != nullptr)` 失败于 :375；归因：`pi_process.cpp` `inventory()` 对三 SDK 根执行 `noLink()`，符号链接一律拒绝 → 改真实复制完整 SDK 载荷 |
| **四组合终跑（gate 1）** | `SICNU_TEST_PYTHON_ENV_ROOT=… SICNU_TEST_PI_PRODUCT_PREFIX=…/pi-install（298 MB 全量真实复制）SICNU_PI_P4_SCREENSHOT_DIR=… ctest -R 'python_gui::Approved Python GUI calls deliver' -j1`（`ctest-gui-fourway-3.log`） | **0** | **Passed（33.48 s）— 100% tests passed out of 1**；en/zh × native/pi 全跑；审批门、TaskCenter 完成、9/4 掩膜 oracle、结果卡、双语标签、Pi en 组合 checkpoint 恢复无重放全部断言通过 |
| 截图 | `build-logs/pi-p5-screenshots/fourway-{en,zh_CN}-{native,pi}.png` | — | 4 张（`QWidget::grab()` 离屏；来源：dev 构建四组合，非发布包；探针交付段截图另见 Phase 3） |
| backend 默认回归 | `ctest -R 'agent_backend::' -j1`（`ctest-agent-backend.log`） | **0** | 2/2 Passed：native 默认 + 显式 pi/native 双向可达 |
| 全量 preset build/ctest | — | — | **not-executed**：按 GOAL Tests/Completion gate 的 targeted 车道验证（D25），不声明全量套件通过 |
| schema 测试（gate 4） | `ctest -R test_pi_p5_probe_schema -j1`（`ctest-schema-13.log`） | **0** | 1/1 Passed（0.01 s）——顶层字段集、六个 lifecycle step + error 的负载字段集、partial→exit 2、schema 字符串、步骤名、退出码语义锁定 |
| schema 测试构建接线 | `tests/CMakeLists.txt` 仅新增 `sicnu_add_source_contract_test(test_pi_p5_probe_schema)` 注册块（diff 7 个新增行，含注释） | — | GOAL 明确授权新测试文件且 gate 4 要求该 target；最小构建接线记 D21，未改既有测试逻辑 |
| 最终 targeted 回归 | `ctest -R 'test_pi_p5_probe_schema\|agent_backend::\|python_gui::Approved Python GUI calls deliver' -j1`（`ctest-final-targeted-2.log`） | **0** | **4/4 Passed**（schema 1 + backend 2 + 四组合 1；47.91 s） |

四组合覆盖的矩阵行：宿主权威（GUI TaskCenter 任务行/完成态/资产）、审批（审批前 `taskId == -1` + 卡片点击）、NDVI（9 有效/4 变化、NoData 255、Byte、EPSG:32648、grid、GeoTIFF、2 输入血缘、脚本/环境身份）、双语（`completedLabel`/`succeededLabel` + appliedLanguage）、结果界面（结果卡 output+assetId；Pi en 组合恢复后资产/任务计数不变）。应用退出/重开仍可读未在本组合覆盖，探针交付段同边界。

### git status --porcelain（Phase 1–4 提交前）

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
?? pi/product-runtime/test/fixtures/openai_server_acceptance.mjs
?? scripts/pi_p5_release_probe.sh
?? tests/test_pi_p5_probe_schema.cpp
```

## Phase 2 — 工作包 B："SDK 与模型兼容"行实跑（2026-12-20/21）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| 夹具 | `pi/product-runtime/test/fixtures/openai_server_acceptance.mjs`（新；复用 `openai-server.mjs` SSE 管道；五类脚本化响应；CLI 打印 origin 单行 JSON） | — | `node --check` 语法过 |
| 驱动扩展 | `scripts/pi_p4_acceptance.py --local-service`（sicnu.pi/1 host 客户端；合并安装前缀装配；`py_compile` 过） | 0 | — |
| **本地服务实跑（初轮）** | `python3 scripts/pi_p4_acceptance.py --local-service --samples 3`（`p4-local-service-1.log`） | **0** | `status: passed`；`sdk.pi_version == 1.10.0`；五类覆盖布尔全 true |
| **本地服务实跑（收紧后复跑）** | 同命令（`p4-local-service-2.log`） | **0** | `status: passed`；固定 3 采样；origin 必须为 127.0.0.1 随机端口；异常回收产品子进程；非空 content 与双会话 shutdown 断言新增后仍全绿 |
| **本地服务实跑（全量安装校验复跑）** | 同命令（`p4-local-service-3.log`） | **0** | `status: passed`、`install_verified:true`；完整复制三 SDK 根 + product 文件，调用 `prepare_pi_product.py --verify-install` 全量 receipt 校验通过后启动真实 `main.mjs`；五类覆盖仍全 true |
| **本地服务实跑（失败路径加固终跑）** | 同命令（`p4-local-service-5.log`） | **0** | `status: passed`、`install_verified:true`；旧报告先删除、Node 可执行位检查、夹具启动纳入统一 try/finally、构造/协议违规强制 kill/wait；五类覆盖全 true |
| 采样 1（tool-loop） | `build-logs/pi-p4-real/report-local-service.json` | — | `settled: completed`、`model_requests: 2`、`tool_requests: 1`、`tool_arguments_match: true`、`tool_canonical_id: rs:spectral_index`、usage `{30,20,0,0,50}`、content 60 字符、子进程 exit 0 |
| 采样 2（session-followup） | 同报告 | — | `settled: completed`、无工具请求、`ready_frames_before_followup: 1`、usage 同帧、content 60 字符、子进程 exit 0 |
| 采样 3（provider-error） | 同报告 | — | `error_code: MODEL_FAILED`、`settled: failed`、子进程 exit 0 |
| **真实云端采样（P4-REAL）** | `python3 scripts/pi_p4_acceptance.py --language en --runs 1 --real` | **3** | `status: not-executed`、五布尔全 false、0 次真实调用 |
| 脱敏扫描 | gate 6 pattern scan `build-logs/pi-p4-real/` | 1（无命中） | 0 命中（报告仅断言布尔/计数，无 origin/key/模型文本） |

**矩阵"SDK 与模型兼容"行 → passed（local-service 驱动级）**：真实产品进程链（staged `pi-product/main.mjs` → `controlled-session.mjs` 真实 SDK 1.10.0 组装 + AuthContext 断言 → `protocol.mjs` 帧校验/预算）× 本地 OpenAI 兼容服务（127.0.0.1 随机端口）× 3 采样 × 五类响应各自断言。真实 StepFun 另列 P4-REAL → not-executed（不混算）。边界：此行不覆盖 GUI 内嵌路径（由四组合行覆盖）。

## Phase 3 — 工作包 C：Linux 形态发布探针（2026-12-20/21）

| 轮次 | 命令 / 失败点 | 退出码 | 处置与证据 |
| --- | --- | --- | --- |
| 1 | `bash scripts/pi_p5_release_probe.sh --language en --out-dir build-logs/pi-p5-20261220-07758c42c`；Release 构建完成但实际 107 min > 90 min 预算 | **1** | 失败报告/构建日志归档 `build-logs/pi-p5-20261220-07758c42c-attempt1/`；包已生成，未重复发布构建。归档报告中的 `build:null` 与 system runtime `true` 是步骤执行前的占位默认值，不是测量结果 |
| 2 | 同构建 `--skip-build`；ZIP sidecar `Path + str` TypeError + Python zipfile 未保留执行位/symlink，搬迁后应用不可执行 | **1** | 失败报告/日志归档 `build-logs/pi-p5-20261220-07758c42c-attempt2/`；修复显式 symlink ZipInfo、mode 恢复、ZIP 本体 SHA-256 sidecar（D16） |
| 3 | `--skip-build --out-dir build-logs/pi-p5-20261221-07758c42c`；Catch2 把含逗号测试名解析为多个 filter，`No tests ran` | **2** | prepare 已通过（12603 assertions）；报告/日志保留；filter 改唯一通配前缀（D17） |
| 4 | `--skip-build --out-dir build-logs/pi-p5-20261221-07758c42c-final`（`p5-probe-run-4.log`） | **0** | 初轮最终通过；报告/日志归档 `build-logs/pi-p5-20261221-07758c42c-attempt4/`，随后因嵌套 schema 与截图脱敏继续加固 |
| 5 | 同构建 `--skip-build`，嵌套 step schema 对齐（`p5-probe-run-5.log`） | **0** | 报告字段已对齐；旧 final 树移至 `.build/pi-p5-run5-archive/`，不再作为当前证据 |
| 6 | 同构建 `--skip-build --out-dir build-logs/pi-p5-20261221-07758c42c-final2` | **1** | 安装复检发现 Python stage 被 42 个额外字节码污染、3 个 receipt 字节码被覆盖；仅清除额外缓存并从锁定归档恢复 3 文件，`--verify-stage` 重新通过（D23） |
| 7 | 同构建 `--skip-build --out-dir build-logs/pi-p5-20261221-07758c42c-final3`（`p5-probe-run-7.log`） | **0** | 通过；截图已遮蔽、stage 完整性通过；随后增加四图清单 fail-closed |
| 8（旧通过） | `bash scripts/pi_p5_release_probe.sh --language en --skip-build --out-dir build-logs/pi-p5-20261221-07758c42c-final4`（`p5-probe-run-8.log`） | **0** | **passed**；`executed:true`、`path_isolated:true`、系统 Node/npm/Python 均未找到；四验收行全 passed；精确四图清单 + 已遮蔽截图；Python stage 复检通过 |
| 9 | 同构建 `--skip-build --out-dir build-logs/pi-p5-20261221-07758c42c-final5`（`p5-probe-run-9.log`） | **1（旧分类）** | harness 1 个 case 失败、缺 zh_CN Native 图；旧脚本误分类为 screenshot inventory infrastructure error。直接复跑同一搬迁环境 harness exit 0（335 assertions，日志 `.build/run9-harness-diagnosis.log`），属偶发失败；已修分类：harness 非零将记 delivery exit code、保留摘要并按验收失败 exit 2 |
| 10（旧通过） | `bash scripts/pi_p5_release_probe.sh --language en --skip-build --out-dir build-logs/pi-p5-20261221-07758c42c-final6`（`p5-probe-run-10.log`） | **0** | 当时四行均写 passed；Standards 复核指出 result_ui 的上图 click 超出 harness 覆盖，旧报告移至 `.build/pi-p5-run10-archive/`，不再作为最终结论 |
| **11（最终）** | `bash scripts/pi_p5_release_probe.sh --language en --skip-build --out-dir build-logs/pi-p5-20261221-07758c42c-final7`（`p5-probe-run-11.log`） | **2** | **验收不完整但报告完整**：`executed:true`、`path_isolated:true`、系统 Node/npm/Python 均未找到；sdk/offline/bilingual 三行 passed，result_ui 为 `partial`（未覆盖上图 click）；精确四图 + 布局感知遮蔽；Python stage 复检通过 |
| 构建资源 | `build-logs/resource-monitor.log`（60 s 间隔，501 个样本，覆盖 dev/release 构建） | — | 全程 `-j2`；load 峰值 14.86（16 核，阈值 24），采样 RSS 峰值 4217 MiB（远低于 70% 内存降级线） |

最终报告：`build-logs/pi-p5-20261221-07758c42c-final7/probe-report.json`（exit 2，result_ui partial）。

| 步骤 | 结果 |
| --- | --- |
| build | `mode: reused`，同一 Release 构建，exit 0 |
| staging | ZIP 251,931,454 字节，SHA-256 sidecar 存在且与 ZIP 本体哈希相等，exit 0 |
| relocation | `/tmp/pi p5 验收 迁移/app`，空格+中文路径，exit 0 |
| isolation | 子 PATH 仅搬迁安装 bin + tinybin；系统 Node/npm/Python 均不可解析 |
| cold_start | 打包 `bin/sicnu_geo_rs` 离屏存活 30 s 后受控停止，exit 0 |
| delivery | 打包 CPython 3.12.16 + 真实 staged Pi 1.10.0 前缀；四组合 harness exit 0 |
| screenshots | `delivery-fourway/fourway-{en,zh_CN}-{native,pi}.png` 共 4 张 |

平台边界（D13）：Linux 包按 `cmake/PiRuntime.cmake` 设计不含 Node/Pi；Pi 段使用从 build-managed 真实复制到搬迁目录的 staged 1.10.0 前缀。报告 verdict 明示该边界，不冒充随包 Node。

### git status --porcelain（Phase 3–5 提交前）

```text
 M .github/workflows/platform-tests-optin.yml
 M .planning/pi-acceptance-host-agnostic-202612/BASELINE.md
 M .planning/pi-acceptance-host-agnostic-202612/DECISIONS.md
 M .planning/pi-acceptance-host-agnostic-202612/EVIDENCE.md
 M .planning/pi-acceptance-host-agnostic-202612/PLAN.md
 M docs/ci/queue-governance.md
 M docs/development/pi-product-agent/implementation-ledger.md
 M docs/development/pi-product-agent/model-validation.md
 M docs/development/pi-product-agent/windows-packaging.md
 M scripts/pi_p4_acceptance.py
 M scripts/pi_p5_release_probe.ps1
 M scripts/pi_p5_release_probe.sh
 M tests/test_pi_p5_probe_schema.cpp
?? .planning/pi-acceptance-host-agnostic-202612/PR_BODY.md
?? .planning/pi-acceptance-host-agnostic-202612/REVIEW_LOG.md
```

## Phase 4 — 工作包 D：Windows 证据通道（2026-12-21）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| YAML 静态校验 | `python3 -c "import yaml; yaml.safe_load(open('.github/workflows/platform-tests-optin.yml', encoding='utf-8')); print('ok')"` | **0** | `ok` |
| 作业名存在性 | `rg -n 'pi-p5-release-probe' .github/workflows/platform-tests-optin.yml` | 0 | 2 处命中（job key + artifact name） |
| action 钉值 | 与 `ci.yml`/`pi-runtime.yml` 既有 SHA 对照 | 0 | checkout/msvc/setup-python/install-qt/cache/upload-artifact 全部沿用仓内钉值 |
| Windows 作业运行 | — | — | **not-executed**（GOAL envelope：本 track 不触发 dispatch 作业；D20）。作业当前为 **dispatchable / not pass-ready**：O1/O2 为 `.ps1` 既有缺陷，修复前不构成 Windows 通过证据 |

## Phase 5 — 工作包 E：默认切换判定与台账（2026-12-21）

| 检查 | 命令 / 位置 | 退出码 | 结果 |
| --- | --- | --- | --- |
| 默认切换判定 | Windows 证据 + P4 `accepted` 双条件 | — | Windows 实跑 `not-executed`；真实云端 P4 `not-executed` → 条件不满足 → **`default-flip: not-executed`**（D18） |
| 默认常量 | `src/agent/agent_copilot_dock_widget.cpp:245`；`tests/test_agent_backend_default.cpp:41` | — | 均保持 `"native"`，本 track 未改 |
| backend 回归 | `ctest -R 'agent_backend::' -j1` | **0** | 2/2 Passed（native 默认 + 双向可达） |
| 台账日期 | `rg -n '2026-12-2' docs/development/pi-product-agent/implementation-ledger.md` | 0 | 新增 2026-12-21 节 + P4/P5 行更新 |
| 文档 | `windows-packaging.md`、`model-validation.md`、`docs/ci/queue-governance.md` | — | Linux 探针/shared schema/Windows 证据通道/local-service 语义已同步 |

## 验收矩阵逐行

| 行 | 状态 | 证据锚点 |
| --- | --- | --- |
| SDK 与模型兼容 | **passed（local-service 驱动级）** | Phase 2 + `report-local-service.json` |
| 默认行为收口 | **not-executed（本 track）**；前序 P0–P4 台账有 AuthContext 负例记录，但本 PR 不复用为本地新证据 | — |
| 宿主权威 | **partial（dev 四组合级）** | TaskCenter 完成/资产/结果卡有本地证据；进度/取消/完整资产通知未在本 track 执行 |
| 审批 | **partial（dev 四组合级）** | 正向审批门有本地证据；脚本/参数/目录变化、伪造授权、未知工具、路径越界、remote 拒绝、schema 漂移等负例未在本 track 执行 |
| 取消/故障 | **not-executed（本 track）** | 前序阶段范围，本 PR 无新本地命令/退出码 |
| NDVI | **passed（dev 四组合级）** | 9/4、NoData 255、Byte、EPSG:32648、grid、GeoTIFF、2 输入血缘、脚本/环境身份 |
| 结果界面 | **partial（dev 四组合级）** | 结果卡 output+assetId + Pi en 进程内恢复无重放；应用退出/重开仍可读未执行 |
| 双语 | **partial（dev 四组合级）** | en/zh 标签与 appliedLanguage 有本地证据；错误弹窗、Python 环境/脚本任务标题、保存语言后真实重启未执行 |
| 离线·搬迁 | **partial（Linux 发布探针级）** | ZIP 搬迁/PATH 隔离/冷启动/打包 Python+wheelhouse 有本地证据；Linux 包按设计不含 Node/Pi，Windows 行 not-executed |
| 依赖/许可 | **not-executed（本 track）** | 前序 receipt/license 链不复用为本地新证据 |
| 回归 | **partial（本 track 子集）** | backend 2/2、schema 1/1、四组合全绿；外部 Pi bridge surface/no-drift/wait/cancel 与语言启动回归未在本 track 执行 |

## OUT_OF_SCOPE

| # | 发现 | 证据 | 级别/去向 |
| --- | --- | --- | --- |
| O1 | `.ps1` 探针 delivery 段创建空 `managed-env` 目录但不预置（`python:environment` probe 不隐式 prepare）→ Windows 实跑时四组合会在 probe ready 处失败 | `scripts/pi_p5_release_probe.ps1:288`；`python_environment.cpp` probe requireMarker 路径 | P2（写范围仅允许 `.ps1` schema 对齐；交 Windows 探针后续维护） |
| O2 | `.ps1` 把含逗号 Catch2 测试名作为单一 filter，Windows 实跑会 `No tests ran` | `scripts/pi_p5_release_probe.ps1` delivery 参数；Linux 第三轮同型复现 | P2（写范围仅允许 schema 对齐；交 Windows 探针后续维护） |
| O3 | `.ps1` 非 Windows guard 仍写 `platform='windows'`（pre-existing） | `scripts/pi_p5_release_probe.ps1` New-Report | P3（本 track 未在非 Windows 起动 pwsh；不产生假证据） |
| O4 | 独立 `.ps1` 仍只按 `delivery.ExitCode` 判通过，未强制 `SICNU_TEST_REQUIRE_PI=1` 或四图清单；跳过 Pi 组合时可能空过 | `scripts/pi_p5_release_probe.ps1` delivery/acceptance_rows | P2（写范围仅允许 `.ps1` schema 对齐；行为修改交后续。Windows workflow 后处理已强制四图清单，作业仍标 not pass-ready） |

## 脱敏断言

- gate 6 原命令（扫描 EVIDENCE.md、`build-logs/pi-p4-real/`、`build-logs/pi-p5-*/`）终态 → **exit 1，0 命中**。
- 初次扫描的 93 处命中全部来自三棵 `build-logs/pi-p5-*-staging/` 安装树（源码/文档中的普通任务标识子串与文档 "API Key" 字样），不是报告/日志/截图；三棵临时安装树已移至 `.build/pi-p5-staging-archive/`（保留但不进入证据 glob）。报告、日志、ZIP、截图终态扫描 0 命中。
- 本地服务报告仅含断言布尔、计数、耗时与结构化 usage；无 origin、凭据或模型回答文本。真实云端报告仅含存在性布尔与 not-executed 原因。
- 证据 PNG 在发布前遮蔽合成模型标签与 Native/Pi 回答行（两种布局分别处理），原始截图只保留在 `.build/` 或搬迁临时目录；OCR 复扫 dev 与发布探针 PNG，fixture 模型标签/回答文本 0 命中。
- Linux console 日志仅保留固定 Catch2 摘要行；Windows 作业删除日志且只上传完全 sanitized 的报告/截图树，redaction 失败时 upload 与 passed summary 均被阻断。
- 原始 `probe-build*.log` / `probe-stage.log` 已移至 `.build/pi-p5-raw-logs/`（保留但不进入 `build-logs/pi-p5-*` 脱敏 glob）；证据树只保留报告、ZIP、截图与固定摘要。

## Completion gate 最终检查

| Gate | 命令 / 检查 | 结果 |
| --- | --- | --- |
| 6 | 脱敏正则扫描 EVIDENCE + P4/P5 证据目录 | exit 1，0 行命中 |
| 7 | 默认常量未改 + `default-flip: not-executed` + backend 2/2 | 通过 |
| 8 | `rg '2026-12-2' implementation-ledger.md` | 命中 2026-12-21 节与 P4/P5 行 |
| 9 | `grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` | 0（grep exit 1 = 无匹配） |
| 10 | GOAL 不可判定词扫描 | 0 命中 |
| 附加 | final7 ZIP SHA-256 sidecar、报告字段、四图清单 | 全部通过 |
| 附加 | 两条存在性断言 | skill missing 0 / path missing 0 |

## 存在性断言

照 `docs/agents/goal-template.md`「存在性断言」节两条命令执行（Phase 8 最终提交前）：

1. 技能引用存在性 → **输出 0 行**（无 `MISSING:`）。
2. 文档/规划路径存在性 → **输出 0 行**（无 `MISSING:`）。

## Phase 8 — 最终提交 / rebase / push 前检查（2026-12-21）

| 检查 | 结果 |
| --- | --- |
| 最终 commit | `4be70b2ca0`（Phase 3–7 修复、台账、三份审查）；此前 `03feaa435b`（Phase 1–4）、`27bbf7d2ba`（Phase 0） |
| `git fetch origin && git rebase origin/master` | 成功，当前分支已是最新（无冲突） |
| 开放 PR 复查 | #2740；仅 `.gitignore`/`tests/CMakeLists.txt` 文件重叠，patch hunk 不相交，Mission 无 ≥50% 覆盖（D26） |
| gh 登录态 | `gh auth status` exit 0 |
| 最终静态检查 | py_compile / node --check / bash -n / YAML safe_load / git diff --check 全部通过 |
| 最终报告 | final7 exit 2、executed/path-isolated 正确、result_ui partial、四图清单齐全 |
| 最终脱敏/存在性 | gate 6 exit 1/0 行；gate 9 0；gate 10 0；两条存在性断言 0 missing |
| push | `git push -u origin zcode/pi-acceptance-host-agnostic-202612` → **exit 0**，新分支创建成功，跟踪分支已设置；无 hook/BLOCKED，无需重试，未 force push |

