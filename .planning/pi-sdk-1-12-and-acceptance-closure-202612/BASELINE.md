# BASELINE — pi-sdk-1-12-and-acceptance-closure-202612

记录日期：2026-12-26。所有结论来自本地命令实际输出；未读取任何远端 CI / PR 检查状态。

## 1. Git / gh 基线

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| fetch | `git fetch origin --prune` | 0 | `origin/master` = `8e5b6a3688e7c1130277ece256f0b22bb0d8bb0e` |
| 基线后无新提交 | `git log --oneline 8e5b6a368..origin/master` | 0 | **空** — 与 GOAL 基线快照一致，无漂移 |
| 本地 master | `git rev-parse HEAD` / `git rev-list --count origin/master..master` | 0 | 本地 `master`=`8de0c23f44` 落后 origin/master **266 个提交**、ahead 0；本 track 全部工作基于 `origin/master`（runbook 第 1 步），与本地 master 无关 |
| worktree | `git worktree add ../exp-rs-pi-sdk-1-12-and-acceptance-closure-202612 -b zcode/pi-sdk-1-12-and-acceptance-closure-202612 origin/master` | 0 | 建立于 `8e5b6a368` |
| gh 登录态 | `gh auth status` | 0 | OK（WindWang2，keyring） |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files` | 0 | **2 个**（GOAL 快照为 1 个，基线漂移见下） |

### OWNED_BY_OPEN_PR（开放 PR 改动文件 × 本文 Write scope 重叠分析）

| PR | 标题 | 文件数 | 与 Write scope 重叠 | 处置 |
| --- | --- | --- | --- | --- |
| #2882 | fix: master 测试烧平批次 1-2（27/94 失败处置） | 29（GOAL 快照 22，PR 更新过） | 仅 `.gitignore` | 无剔除需要；rebase 时按 runbook 第 4 步处理 `.gitignore` 追加型冲突 |
| #2883 | test: 全量快速套件余留 54 条清零 + 上游回归与语义裁决（#2865） | 57 | 仅 `.gitignore`（其余为 tests/test_* 其它家族、src/ 多模块，均不在本文 Write scope） | 同上 |

两 PR 均不覆盖本文 Mission ≥ 50%（Pi 供应链/验收/探针/手册无任何交集）→ 继续执行。GOAL 快照表"开放 PR 仅 #2882（22 个文件）"与实测的漂移如实记录于此。

## 2. 方案第 8–10 节摘录（验收矩阵与默认切换条件）

来源：`docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md`（origin/master@8e5b6a368 版本，206 行）。

- **第 8 节（实施阶段与退出条件）**：P0 固定版本验证 → P1 vendor 与包内启动 → P2 当前宿主工具与迁移接口 → P3 产品闭环与双语 → P4 真实模型与分阶段默认 → P5 发布与后续收敛。P5 进入条件："干净机器无 Node/npm/Python 依赖、无运行时安装；本地/远端检查状态如实列出；可见 GUI 交付通过后才把 Pi 设为正式默认"。
- **第 9 节（验收矩阵）**：11 行（全文见 §4 表的"必须观察的结果"列）。
- **第 10 节（默认切换条件）**："每阶段独立 PR，功能开关初期默认原生；发布验证通过后将 Pi 设为默认，保留一个迁移周期的原生回退。回退只能发生在尚未提交任务的新会话/启动阶段。"——即 P5 可见交付（Windows 证据 + P4 accepted）通过后才翻转默认后端。

## 3. 1.12.0 上游差异盘点

### 3.1 供应链值（npm registry，2026-12-26 查询）

| 项 | 值 |
| --- | --- |
| `dist-tags.latest` | `1.12.0`（另有 `legacy-node20` → `0.74.2`，与本 track 无关） |
| `dist.integrity` | `sha512-DI7YaoRnLoudJD1Foj+eN1aqTuXowMkM8Biix+IAstlSNPOMSdcESqQO8/YGLenf/JZOBzt5Cgc4FZs+ZANtXQ==` |
| tarball | `https://registry.npmjs.org/@earendil-works/pi-coding-agent/-/pi-coding-agent-1.12.0.tgz`（8,189,975 字节，下载后本地 sha512 重算 MATCH） |
| `gitHead`（npm view） | 未记录（空）→ 以 GitHub tag 为准 |
| GitHub tag `v1.12.0` | lightweight tag → commit `145f6b3a1f9239e82e587ad60a17290227ae1b55`（type=commit） |
| 源归档 sha256 | `d4da29dfb5fb926af0a639d6786b3749541628d80fc5b4b0ad250c1e22717477`（codeload by commit）。**注意**：同内容树按 tag 名下载的 gzip 字节不同（`0bfc0629…`，解包树 `diff -rq` 逐字节一致）——codeload gzip 输出非逐字节确定，锁文件记录 commit-URL 下载值 |
| `engines.node` | `>=22.19.0`（vendored Node 24.22.3 满足，无 Node 升级；Autonomy default 7 的停止条件不触发） |
| `semver@7.8.6` integrity | `sha512-9lpSSU4Mly3mrtruwLs1eLK6+gzbzqeBFwRNjIjE+9LuDpWdYctrQlQ3ej1Ilgi7gknpsTRnPoLP8DpCHqHIJw==` |

### 3.2 直接依赖闭包差异（`npm view … dependencies` 逐键对比 1.11.0 → 1.12.0）

```text
CHANGED @earendil-works/pi-agent-core: 1.11.0 -> 1.12.0
CHANGED @earendil-works/pi-ai: 1.11.0 -> 1.12.0
CHANGED @earendil-works/pi-codemode: 1.11.0 -> 1.12.0
CHANGED @earendil-works/pi-mcp: 1.11.0 -> 1.12.0
CHANGED @earendil-works/pi-schema: 1.11.0 -> 1.12.0
CHANGED @earendil-works/pi-tui: 1.11.0 -> 1.12.0
CHANGED semver: 7.8.5 -> 7.8.6
（无新增、无移除直接依赖）
```

**安全更新核对**：`semver` 7.8.5 → 7.8.6（GHSA-rfgr-cjwv-66j6，中等 ReDoS）——CHANGELOG Fixed 段与依赖表双向一致。1.11.0 闭包锁（121 包）中其余传递闭包待 Phase 1 `npm ci` 重生成后逐包核对。

### 3.3 CHANGELOG [1.12.0] 全文（raw.githubusercontent @ main，2026-12-26 逐字）

```markdown
## [1.12.0] - 2026-12-25

### Changed

- Changed the Radius MCP install description
- Changed the Google AI Ultra plan's expired sign-in and sign-in errors to say "Please sign in again" instead of "Run /login to sign in again"

### Fixed

- Fixed a moderate ReDoS in version range parsing by updating `semver` to 7.8.6 ([GHSA-rfgr-cjwv-66j6](https://github.com/advisories/GHSA-rfgr-cjwv-66j6))
- Fixed the `bash` tool's timeout message for a shell that had already exited counting the shell's run time from after the setup that follows `spawn()` instead of from when `spawn()` returned, so slow setup made a shell that ran `sleep 0.2` report "exited with code 3 after 0 seconds" ([#11613](https://github.com/earendil-works/pi/issues/11613))
```

**Breaking Changes 节：不存在**（1.12.0 段仅 Changed / Fixed 两节；无 New Features / Added → 无新 API 面）。

### 3.4 AuthContext 补丁面在 1.12.0 发行包中的状态（解包实测）

| 锚点 | 文件 | 出现次数 |
| --- | --- | --- |
| `constructor(credentials, config, modelsPath, modelsStore, providers, modelNetworkEnabled) {` | dist/core/model-runtime.js | 1 |
| `this.models = createModels({ credentials, modelsStore });` | 同上 | 1 |
| `const runtime = new ModelRuntime(…, process.env.PI_OFFLINE === undefined);` | 同上 | 1 |
| `//# sourceMappingURL=model-runtime.js.map` | 同上 | 1 |
| `type AuthCheck, type AuthInteraction` | dist/core/model-runtime.d.ts | 1 |
| `    credentials?: CredentialStore;\n` | 同上 | 1 |
| `//# sourceMappingURL=model-runtime.d.ts.map` | 同上 | 1 |

- `AuthContext`/`authContext` 在上游 dist 两文件中 **0 命中**（无重复导入风险）。
- **dist 两文件 sha256 与 1.11.0 manifest 的 `before_sha256` 逐字节相同**（js `2c049cc0…`、d.ts `79ad8ddd…`）→ **dist patch 与其 sha256 零改动**（同 1.8→1.10 型）。
- 源文件 `packages/coding-agent/src/core/model-runtime.ts` sha256 = `2233e02803a6fff983a735f63fef4d151ec5e0a3eda202fcd003d7957aea6e48`，与 manifest `upstream_source_sha256` 逐字节相同 → **source patch 与其 sha256 零改动**。
- **结论**：`patches/manifest.json` 仅需更新 `upstream` 块（version/commit/tarball/integrity）；两个 patch 文件字节不动。

### 3.5 产品影响判定（预判，Phase 1 实测后回填 EVIDENCE）

| 上游变化 | 产品路径 | 判定 |
| --- | --- | --- |
| semver 7.8.6（ReDoS 修复） | 闭包随锁带入，产品不直接调用 semver | 供应链安全升级，无 API 面 |
| Radius MCP install 描述 / Google AI Ultra 文案 | 产品无 Radius、无终端 TUI | 不可见 |
| bash 工具超时消息 | 产品排除全部内置文件/shell 工具 | 不可见 |

## 4. 验收矩阵现状盘点（方案第 9 节 11 行 × 台账最新结论）

最新权威来源：`docs/development/pi-product-agent/implementation-ledger.md`（1.11.0 节，2026-12-24）与 `.planning/pi-sdk-1-11-and-probe-readiness-202612/EVIDENCE.md` 矩阵逐行表。

| # | 行（方案第 9 节） | 必须观察的结果（全文） | 最新结论 | 证据级别 | partial/not-executed 原因 |
| --- | --- | --- | --- | --- | --- |
| 1 | SDK 与模型兼容 | 实际 Pi loop 调用本地 OpenAI 兼容服务，覆盖多轮/流式工具参数、错误、usage、终态；真实 StepFun 另列 | passed（1.11.0）+ P4-REAL not-executed | local-service 驱动级（本机实跑） | 真实 StepFun：9 个凭据变量全 UNSET |
| 2 | 默认行为收口 | 注入虚假 AWS/ADC 环境、用户 .pi/认证文件和恶意项目扩展，断言未探测/加载；只访问配置端点 | partial | Node 套件级（auth-context red/green） | 恶意项目扩展 / 仅配置端点两条未在任何近期 track 执行 |
| 3 | 宿主权威 | GUI 自己的任务行、参数、进度、取消和资产通知出现；不另起私有 --mcp DataManager | partial | dev 四组合级 | 进度/取消/完整资产通知子项未执行 |
| 4 | 审批 | 脚本/参数/目录变化、伪造授权、未知工具、路径越界、remote 拒绝、schema 漂移均不执行 | partial | dev 四组合级（正向门） | 六类负例未在近期 track 执行（前序台账范围） |
| 5 | 取消/故障 | 模型流、待审批、环境准备、Python 长任务、工作流、Node 崩溃/宿主退出 | partial | C++ 回归级 | Pi 侧全矩阵未执行 |
| 6 | NDVI | 固定 4×3 oracle：9 有效、4 变化；全部 12 像元、NoData、EPSG:32648、输出 GeoTIFF、2 输入血缘、assetId 与脚本/环境身份 | passed（1.11.0） | dev 四组合级（本机实跑） | — |
| 7 | 结果界面 | 单击结果卡加载主图；结果写入当前工程；正常退出/重开仍可读取 | **partial** | dev 四组合级 | 结果卡/资产有证据；**上图 click、应用退出/重开未执行**（探针 .sh:490 自述 "show-on-map click is not covered by this harness"）← WP C 目标 |
| 8 | 双语 | 中文、英文分别验证审批按钮、运行状态、错误弹窗、Python 环境/脚本任务标题；保存界面语言后重启生效 | **partial** | dev 四组合级 | en/zh 标签有证据；**错误弹窗、任务标题、保存语言重启未执行** ← WP C 目标 |
| 9 | 离线/搬迁 | 新 ZIP 完整解压到仓库外带空格/中文路径；PATH 不含系统 Node/npm/Python；禁止下载；本地 fixture 下随包运行时通过 | partial | Linux 探针实跑级（2026-12-21）+ 离线重建级（1.11.0） | Linux 形态已实跑（exit 2 = result_ui partial 连带）；**Windows 形态 not-executed**（无 pwsh/MSVC，dispatch 不触发） |
| 10 | 依赖/许可 | payload 全文件 hash、架构/ABI、native/WASM 资源、notices；缺失/损坏明确失败 | passed（1.11.0） | 打包测试级（25/25）+ verify-install | — |
| 11 | 回归 | 原生对话后端、外部 Pi bridge surface/no-drift/wait/cancel、原有 Python GUI 交付与语言启动测试 | partial | 本 track 车道级 | 外部 Pi bridge 子项在桥接只读约束下未执行（OUT_OF_SCOPE O1 沿袭） |

**默认切换**：`default-flip: not-executed`（方案第 10 节双条件均不满足）；本 track 不切换。

## 5. Linux 探针缺口分析（.sh 逐步走读）

`scripts/pi_p5_release_probe.sh`（514 行）在 2026-12-21 实跑 exit 2。走读结论：

- 交付段（:347-485）只跑四组合 harness filter `'Approved Python GUI calls deliver*'`（tests/test_python_agent_gui_delivery.cpp TEST_CASE 1），覆盖：结果卡 assetId + 掩膜 oracle、en/zh 标签、进程内恢复无重放、四图清单（:465-476 精确四图强制）。
- 行判定段（:487-505）：`ROW_RESULT='partial (result card assetId + GDAL 4x3 mask oracle 9 valid/4 changed/NoData 255; show-on-map click is not covered by this harness)'`（:490）→ 该 partial 使 STATUS='failed' → **exit 2**（:511-513）。
- **缺的步骤清单**（每项都无对应可执行步骤，非执行失败）：
  1. 结果卡 `agentShowResult` 按钮（src/agent/agent_copilot_dock_widget.cpp:1873）点击 → `showResultOnMapRequested` → shell 接线 `ActiveViewHost::displayAsset(id, true)`（src/app/main_window_docks.cpp:1025-1035）→ 主图加载；
  2. 应用级退出/重开：跨进程保存工程 → 新进程读回 → 结果资产仍可读；
  3. 双语错误弹窗：displayAsset 失败路径的 `QMessageBox::warning(tr("Add to Display"), tr("Cannot add the data assets to the current view."))`（同 :1031-1034）；
  4. 双语任务标题：python:environment / python:run_script 任务行标题本地化可见；
  5. （已存在）fourway 四图清单强制（.sh:465-476）——新增可见行截图需同等强制清单。
- 双语行 `ROW_BILINGUAL='passed'`（:491）在探针内仅覆盖 applied-language 检查——错误弹窗/任务标题子步补齐后，行结论需按子项逐项重判（若某子步在本 host 不可执行 → 如实标注）。

## 6. 本机前置自检（2026-12-26）

| 项 | 结果 |
| --- | --- |
| 宿主平台 | Linux x86_64（cachyos，6.18 LTS） |
| 编译器/工具 | cmake 4.5.2、GCC 16.2.1、系统 node v24.21.0（Node 套件须用 staged node 24.22.3，见 1.11 track D14）、Python 3.14.10 |
| pwsh | `command -v pwsh pwsh-preview powershell` → 不存在（exit 1）→ `.ps1` 侧只能静态对齐 + schema 锁 |
| stage 目录 | `build-managed/`、`~/projects/rs-studio/pi18-stages`、`build-logs/pi17-stages` 全部不存在 → 三 stage 需 `scripts/ci/prepare_managed_env.sh` 全新备齐 |
| `_TEST_ENV_NAMES`（9 个，只判存在性） | `SICNU_PI_P4_ACCEPTANCE` / `SICNU_PI_P4_LANGUAGE` / `SICNU_PI_P4_REAL` / `SICNU_PI_P4_EVIDENCE` / `SICNU_PI_P4_API_KEY` / `SICNU_PI_P4_BASE_URL` / `SICNU_PI_P4_MODEL` / `SICNU_TEST_PI_PRODUCT_PREFIX` / `SICNU_TEST_PYTHON_ENV_ROOT` **全部 UNSET** → P4 真实采样照旧 not-executed |
| 构建目录 | worktree 内无 `.build/*`；主仓库 `.build/linux-dev` 属 master checkout，不用于本分支 |
| 产品版本现状 | `version.mjs` PI_VERSION=1.11.0；`pi_process.cpp:265`（收据）/:567（握手）=1.11.0；`PiRecipe.cmake:24` 锁名 pi-1.11.0（行号经复核 #1 更正）；`pi/package.json:11` 与 `vendor/pi/package.json:9` devDep 1.11.0 |
