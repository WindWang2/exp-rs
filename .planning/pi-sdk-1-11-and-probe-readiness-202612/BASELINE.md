# BASELINE — pi-sdk-1-11-and-probe-readiness-202612

基线捕获：2026-12-24（本机执行日）。GOAL 基线声明：2026-12-23 · `origin/master` = `8de0c23f4`。

## 1. git 基线与远端状态

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| fetch | `git fetch origin --prune` | 0 | 完成 |
| origin/master | `git rev-parse origin/master` | 0 | `8de0c23f442541b1599363d40c254c8ed5978e65`（与 GOAL 基线 `8de0c23f4` 一致） |
| 增量提交 | `git log --oneline 8de0c23f4..origin/master` | 0 | 空输出（基线无漂移） |
| gh 登录态 | `gh auth status` | 0 | OK（WindWang2，keyring；无需 APPDATA 修正） |
| worktree | `git worktree add ../exp-rs-pi-sdk-1-11-and-probe-readiness-202612 -b zcode/pi-sdk-1-11-and-probe-readiness-202612 origin/master` | 0 | 建立于 `8de0c23f44` |
| 白名单自检 | `git check-ignore .planning/pi-sdk-1-11-and-probe-readiness-202612/GOAL.md` | 1（无输出） | 未被忽略，可纳入版本控制（runbook 第 2 步） |

## 2. 开放 PR 文件级比对（gh，仅正文/标题/文件清单；不读检查状态）

`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files` → 3 个开放 PR（GOAL 基线声明 2 个；#2866 为基线捕获后新开）：

| PR | base | head | 与本 track 写范围的重叠 |
| --- | --- | --- | --- |
| #2863（OCR P0/P1 批次） | master | zcode/p0-batch-202612 | 无文件重叠（app/processing/geospatial/cli/tests 既有文件，均不在本 track 写范围） |
| #2864（P1 批次 2，stacked on zcode/p0-batch-202612） | zcode/p0-batch-202612 | zcode/p1-batch-202612 | 无文件重叠 |
| #2866（网络边界与凭据收口） | master | zcode/security-network-and-credentials-202612 | `.gitignore`（其新增 4 行）与 `tests/CMakeLists.txt`（其新增测试注册块）重叠 |

- #2866 与本 track 均需触碰 `.gitignore` 与 `tests/CMakeLists.txt`，但 hunks 预期不相交（本 track 只追加白名单行与新测试注册块）；rebase 时按 `resolving-merge-conflicts` 技能处理，记 D1。
- 任一开放 PR 对 Mission 的覆盖均 < 50%（无 PR 触碰 `vendor/pi/**`、`pi/product-runtime/**`、`pi_p5_release_probe.*`、`native_conversation_runtime.*`）→ 不触发停止条件。
- `gh issue view 2847`：OPEN，assignees 空，labels `severity:P1` + `review-swarm-2026-12-23`；无开放 PR 认领 → 本 track 认领（D2）。报告原文锚点：`native_conversation_runtime.cpp:38`（`m_content += text;` / `m_reasoning += text;`），建议聚合字节上限 + 总 wall-clock deadline + typed failure。

## 3. 上游 1.11.0 差异盘点

- npm `dist-tags.latest` = `"1.11.0"`；`time.modified` = `2026-12-21T22:22:18.967Z`。
- CHANGELOG（`packages/coding-agent/CHANGELOG.md` raw @ main，v1.11.0 段 - 2026-12-21）：小节为 `### New Features`、`### Added`、`### Changed`、`### Fixed`；**无 `### Breaking Changes` 节**（与 GOAL 判断一致）。全文粘存 `docs/research/2026-12-23-pi-1-11-upstream.md`。
- 发行包 API 签名（`dist/core/model-runtime.d.ts`）：
  - `dispose(): Promise<void>;`（:117）；注释 "Aborted by dispose(), so a replaced runtime starts no new OAuth refresh."（:55）
  - `classifierModelOverrides`: `Type.TOptional<Type.TRecord<"^.*$", Type.TObject<{…}>>`（`dist/core/model-config.d.ts:1047/1647/2250`）
  - `directCallError`：`dist/core/agent-session.d.ts:365-367,497`（session 持有 `_directCallError`，loadout 相关语义）
- 1.11.0 `package.json` `engines.node = ">=22.19.0"`；vendored Node `24.22.3` 满足 → 无 Node 升级需要（D6）。
- 依赖闭包差异（npm view 1.10.0 vs 1.11.0）：仅 `minimatch 11.0.9 → 11.0.13` 与 7 个 `@earendil-works/pi-*` 工作区包 `1.10.0 → 1.11.0`；**无新增 / 移除依赖**。

### 供应链值（npm registry，2026-12-24 实测）

| 字段 | 1.10.0 | 1.11.0 |
| --- | --- | --- |
| dist.integrity | `sha512-9300XHCA+1ZeRH8QeDhA2JVKhDhRAtyUZ5/goIzDMy0dfmNH+K4/wtLZczrSy10KyULW3c2a6E8XLmHqr6rArg==` | `sha512-fbrXgetaUwe5gn6rU4KUe5kzqZOzuupjmerbTNCa+0KPtkdJpVUkQEMC1WF93T1zT6qC+oOk961uUFKv24WbPA==` |
| dist.tarball | `https://registry.npmjs.org/@earendil-works/pi-coding-agent/-/pi-coding-agent-1.10.0.tgz` | `https://registry.npmjs.org/@earendil-works/pi-coding-agent/-/pi-coding-agent-1.11.0.tgz` |
| tarball sha256（本机下载实测） | —（沿用旧锁） | `a8d6a684af4c6744dafc12a72a58e85aa188534f54dee4db03a277e3a9e2638e`（8,189,494 字节） |
| GitHub tag v1.11.0 commit | 1.10.0 = `23b38e60d3506a7fefc2b31db65e680f4d7a8350` | `968e93846beaa5c881d32ed95dd8b7be072e323f`（GitHub API refs/tags/v1.11.0，type=commit） |
| GitHub source archive sha256 | 1.10.0 = `1545d321…c9bafd` | `3055d38ddd7a8038647ee03c2d8d831df4c209106a4e1551c72593d98cbf3f66`（codeload tar.gz @ 上表 commit 实测） |
| `gitHead`（npm view） | — | 返回空（registry 未记录；以 GitHub tag commit 为准，记 D7） |

### AuthContext 补丁锚点在 1.11.0 上的存在性（tarball 解包实测）

| 锚点（manifest 中的 `before`） | 文件 | 1.11.0 中出现次数 |
| --- | --- | --- |
| `constructor(credentials, config, modelsPath, modelsStore, providers, modelNetworkEnabled) {` | `dist/core/model-runtime.js` | 1 |
| `this.models = createModels({ credentials, modelsStore });` | 同上 | 1 |
| `const runtime = new ModelRuntime(credentials, config, modelsPath, modelsStore, providers, process.env.PI_OFFLINE === undefined);` | 同上 | 1 |
| `//# sourceMappingURL=model-runtime.js.map` | 同上 | 1 |
| `type AuthCheck, type AuthInteraction` | `dist/core/model-runtime.d.ts` | 1 |
| `    credentials?: CredentialStore;\n` | 同上 | 1 |
| `//# sourceMappingURL=model-runtime.d.ts.map` | 同上 | 1 |

→ 补丁的 7 个替换锚点全部恰好一次命中，AuthContext 补丁可在 1.11.0 上原样重放（hash 全部重算）。

## 4. 版本钉值现状（worktree `8de0c23f44`，子代理 #1 独立复核）

| 位置 | 内容 | 处置（WP） |
| --- | --- | --- |
| `src/agent/runtime/pi_process.cpp:265` | `sdk.value("pi_version") != QLatin1String("1.10.0")` | → `"1.11.0"`（WP A） |
| `src/agent/runtime/pi_process.cpp:266` | `node_version != QLatin1String("24.22.3")` | 不变（Node 锁不动） |
| `src/agent/runtime/pi_process.cpp:561` | `event.value("piVersion") != QLatin1String("1.10.0")` | → `"1.11.0"`（WP A） |
| `pi/product-runtime/version.mjs:3` | `export const PI_VERSION = "1.10.0";` | → `"1.11.0"`（WP A） |
| `scripts/prepare_pi_runtime.py:81` | `read_json(PI_VENDOR / "pi-1.10.0-runtime.lock.json")` | → `pi-1.11.0-…`（WP A，写范围允许的"版本与清单同步"） |
| `scripts/prepare_pi_runtime.py:133` | recipe_files 列表含 `"pi-1.10.0-runtime.lock.json"` | → `pi-1.11.0-…`（同上） |
| `scripts/prepare_pi_product.py` | 1.10.0 命中 0 处（锁名从 vendor/pi 派生） | 不改 |
| `cmake/PiRecipe.cmake:24` | `CMAKE_CONFIGURE_DEPENDS` 仍列 `pi-1.8.0-runtime.lock.json`（陈旧——磁盘文件已是 1.10.0 锁） | → `pi-1.11.0-runtime.lock.json`（写范围"仅 lock 文件名"，D5） |
| `tests/test_pi_runtime_packaging.py:26,29` | 锁路径字符串 + `assertEqual(pi["pi_version"], "1.10.0")` | → 1.11.0（WP A） |
| `pi/product-runtime/test/*.test.mjs`（checkpoint-redaction / breaking-changes-1-8 / protocol / checkpoint-protocol）与 `README.md:8` | 15 处 `1.10.0`（夹具断言/说明文字） | 仅更新版本断言类（WP A/B；GOAL 写范围允许测试与夹具） |
| verify 文件集（`pi_process.cpp:299-301`） | 产品源五文件 `{main,protocol,controlled-session,checkpoint,version}.mjs`，`sources.size()==5 && productFiles.size()==5` | 不变（wrapper 仍是五模块） |

## 5. `.ps1` 探针缺陷定位（子代理 #1 独立复核；03 track EVIDENCE 的 O1 锚点 `:288` 在当前 worktree 实测为 `:298`，行号漂移 10 行）

| 缺陷 | `.ps1` 位置（实测） | 原文摘录 | `.sh` 对照（正确做法） |
| --- | --- | --- | --- |
| O1 managed-env 只建目录未预置 | `scripts/pi_p5_release_probe.ps1:298` | `New-Item -ItemType Directory -Force -Path (Join-Path $relocRoot 'managed-env') \| Out-Null`；`:306` 仅设 `SICNU_TEST_PYTHON_ENV_ROOT` | `.sh:360` `PREPARE_EXE="$TEST_BUILD_DIR/test_python_agent_mvp"`；`.sh:384-386` `env -i … "$PREPARE_EXE" 'Python agent prepares an environment and delivers a verified NDVI change mask'`；env 集 `.sh:373-380`（PATH/QT_QPA_PLATFORM/HOME/SICNU_TEST_PYTHON_ENV_ROOT/SICNU_PYTHON_EXECUTABLE/SICNU_PYTHON_EXECUTION） |
| O2 含逗号 Catch2 filter | `scripts/pi_p5_release_probe.ps1:310` | `-ArgumentList 'Approved Python GUI calls deliver the raster, lineage and terminal task row'` | `.sh:420` 使用 `'Approved Python GUI calls deliver*'`（唯一通配前缀，无逗号） |
| O3 非 Windows guard 写 platform='windows' | `scripts/pi_p5_release_probe.ps1:95`（New-Report；`:148-154` 非 Windows 分支同样带此值） | `platform        = 'windows'` | `.sh:96` `platform: "linux"`（按宿主） |
| O4 缺 `SICNU_TEST_REQUIRE_PI=1` 与四图清单强制 | `.ps1:321`（`$deliveryOk = ($delivery.ExitCode -eq 0)` 单一判据）、`.ps1:328`（仅 glob `*.png`，无精确集合比对）；**`SICNU_TEST_REQUIRE_PI` 在两脚本全文均无**（消费方 `tests/test_python_agent_gui_delivery.cpp:115`、`tests/test_pi_conversation_runtime.cpp:317`） | — | `.sh:465-476` 精确集合 `{"fourway-en-native.png","fourway-en-pi.png","fourway-zh_CN-native.png","fourway-zh_CN-pi.png"}`，不等则 RuntimeError |
| 其它结构锚点 | Write-ScrubbedConsole `:127-138`；New-Report `:90-125`；delivery 段 `:285-328`；acceptance rows `:330-338` | — | — |

03 track 范围外记录原文（`.planning/pi-acceptance-host-agnostic-202612/EVIDENCE.md:211-214`、PR_BODY.md:69-71）已逐字核对，与 GOAL "Current state & evidence" 引用一致。

## 6. #2847 现状（子代理 #1 独立复核）

| 事实 | 位置 |
| --- | --- |
| `m_content += text;` | `src/agent/runtime/native_conversation_runtime.cpp:38`（声明 `.h:65`） |
| `m_reasoning += text;` | `.cpp:43`（声明 `.h:66`） |
| 每轮模型请求前清零 | `.cpp:155-156` |
| timeout：`payload.request.setTransferTimeout( configuredTransferTimeoutMs() )` | `src/agent/llm_streaming_client.cpp:159`；值来源 `.cpp:21-26`（env `SICNU_LLM_TRANSFER_TIMEOUT_MS`，默认 120000，0=禁用；语义为 inactivity） |
| 错误通道 | transport 级 `llm_streaming_client.h:132` `errorOccurred(QString)`；runtime 侧 `.cpp:48-53` `m_responseError = tr("Native model request failed.")` → `finishRun(false, m_responseError)`；typed tool failure `.cpp:20-25` `toolError(code)`（码 `"unknown_tool"`、`"tool_result_too_large"`）；无错误码枚举（字符串码） |
| 既有上限 | `kMaxModelRequests=16`、`kMaxToolAttempts=32`、`kMaxPendingTools=16`（`.cpp:15-18`）、`kMaxToolResultBytes=512KiB`（`.cpp:298`）、prompt 64KiB（`.cpp:120`）、`kMaxHistoryMessages=60`（`.h:36`）、transport 行 8MiB / 参数 1MiB / 索引 64（`llm_streaming_client.h:104,108,111`） |
| 聚合 content/reasoning 上限 | NOT_FOUND（追加点无界 `+=`；唯一边界为每轮 clear 与 16 轮上限） |
| 现有测试 | `tests/test_native_conversation_runtime.cpp`（50 处引用）、`tests/test_llm_streaming_client.cpp`（108）、`test_r31_t02_core.cpp`、`test_agent_backend_default.cpp` 等；#2847 无聚合/总时限测试 |

## 7. 本机前置自检

| 检查 | 结果 |
| --- | --- |
| 宿主平台 | Linux x86_64（cachyos-lts 6.18.68），16 核 / 64 GB |
| 编译器/工具链 | cmake 4.5.2 / ninja 1.13.2 / Node v24.21.0 / Python 3.14.10（`~/.local/bin/python3.12` 亦在位） |
| `pwsh` | **不存在**（`command -v pwsh pwsh-preview powershell` exit 1）→ `.ps1` 自测走静态断言，记 `verified-on: static`（D3） |
| 三个 stage 目录 | `build-managed/`、`~/projects/rs-studio/pi18-stages`、`build-logs/pi17-stages`——见 Phase 1 实测（EVIDENCE.md） |
| 密钥变量名（`scripts/pi_p4_acceptance.py:104-114` `_TEST_ENV_NAMES`） | gate=`SICNU_PI_P4_ACCEPTANCE`、language=`SICNU_PI_P4_LANGUAGE`、real=`SICNU_PI_P4_REAL`、evidence=`SICNU_PI_P4_EVIDENCE`、key=`SICNU_PI_P4_API_KEY`、endpoint=`SICNU_PI_P4_BASE_URL`、model=`SICNU_PI_P4_MODEL`、prefix=`SICNU_TEST_PI_PRODUCT_PREFIX`、python_root=`SICNU_TEST_PYTHON_ENV_ROOT`；本 track 只判存在性，不读值 |
| 凭据存在性（不打印值） | 见 EVIDENCE.md Phase 0 实测 |
| 预设 | CMakePresets configurePresets：base/linux-dev/win-dev/dev-default/offline-lab/ci-fast/ci-full/sanitizer-debug/release-package；无 `build-dev` → 沿用前序 track 决策取 `linux-dev`（D4） |
| 研究目录 | `.build/pi-1-11-research/`（主仓库 `.build` 下，非 worktree；tarball/CHANGELOG/npm view 输出存档，不进证据树） |

## 8. 方案第 9 节验收矩阵（逐字存档）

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

（方案第 10 节结论：发布验证通过后才把 Pi 设为默认，保留一个迁移周期的原生回退。）

## 9. Phase 0 结论

- 基线无漂移；3 开放 PR 无 ≥50% Mission 覆盖；#2847 未认领 → 全部工作包按 GOAL 推进。
- 1.11.0 无 Breaking Changes 节；AuthContext 7 锚点全部恰好一次命中 → 升级可行（无 "recipe 无法通过完整性校验" 的停止条件）。
- 1.11.0 engines.node ≥22.19.0 ≤ vendored 24.22.3 → 不触发 "更高 Node 停止出 PR" 条件。
