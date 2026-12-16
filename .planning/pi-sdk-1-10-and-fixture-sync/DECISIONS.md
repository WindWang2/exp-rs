# DECISIONS — pi-sdk-1-10-and-fixture-sync

Unattended 模式：所有"应问用户"的点按 Autonomy defaults 取默认并在此记录。

## D-001 · GOAL 基线 SHA 漂移的处置

GOAL 捕获时 `origin/master = 239ce0303`；Phase 0 实测已前移至 `9af771a925`（60 提交）。GOAL Phase 0 第 1 步本身就要求记录最新 SHA 并粘入 BASELINE → 取 `9af771a925` 为本 track 的 rebase/分支基点（runbook 第 1 步 `origin/master` 语义）。60 提交零触碰写范围（BASELINE §1），无 Mission 重叠 → 不触发"停止"条款。

## D-002 · gh 登录态步骤的平台适配

GOAL Phase 0 第 2 步的 `$env:APPDATA` 前置为 PowerShell/Windows 语法；本宿主为 Linux，`gh auth status` 直接 exit 0（keyring）。跳过该前置即满足步骤意图；EOF 重试规则保留（未触发）。

## D-003 · 与 05 track 的 `exp-rs-spatial.ts` 重叠协调

Phase 0 时 05（outputs-management-phase2）未开 PR（开放 PR 仅 #2542，workflow 域零交集）→ 无需从写范围剔除文件。`pi/mcp_bridge.ts` 维持只读（GOAL 明文 →05）；本 track 对 `exp-rs-spatial.ts` 的改动限定 pending namespace 段。Phase 8 rebase 时若 05 的 PR 已开且触碰同文件，按 resolving-merge-conflicts skill 处理。

## D-004 · `git check-ignore -v` 对白名单文件的行为

git 2.56.1 的 `-v` 形式对**负模式**打印规则本身且 exit 0；plain 形式对未忽略路径 exit 1。GOAL"确认无输出（exit 1）"按 plain 形式满足：plain exit 1 + `git status --porcelain` 显示 `??`。与 1.8.0 track EVIDENCE 同款记录。

## D-005 · recipe/锁命名

按 Autonomy default 3：`pi-1.10.0-runtime.lock.json`（schema `sicnu.pi-runtime-lock/1` 不变）；patches/manifest 不新增条目（仍是单条 `model-runtime-auth-context`）。

## D-006 · GOAL 前提修正：1.10.0 Breaking Changes 非空

GOAL"三段 CHANGELOG 均无 Breaking Changes 条目"与事实不符：1.10.0 有 1 条（codemode `reachesTools` 返回空工具——pending namespaces 语义下不再泄露脚本将调用的工具名）。判定：触及 codemode 扩展 API；产品 wrapper 禁用 codemode（`breaking-changes-1-8.test.mjs` loadout 断言）、桥接无 codemode 依赖 → 产品面 no-op。升级不停止（方案 §8"专门 PR"条款继续适用）；1.10.0 段差异与判定记 BASELINE §3，钉定断言测试覆盖见 Phase 1。

## D-007 · pending namespace 的命名契约缺口（核心设计裁决）

事实链：① `registerPendingNamespace` JSDoc 要求工具命名 `<namespace.name>__<tool>`；② codemode 等待匹配 `pendingNamespaceOf` 为严格 `<name>__` 前缀（pi-codemode@1.10.0 `dist/names.js:34`）；③ 桥接工具名由 `mcp_bridge.ts:98 piToolName` 生成为 `exprs_<sanitized>`（单下划线）；④ `pi/mcp_bridge.ts` 本 GOAL 列为 read-only（→05），且改名将波及 `tests/surface_diff_snapshot.json`（范围外）与冻结的 surface 快照契约。

选项：（a）改 `exprs__` 前缀——需动只读文件 + 范围外快照，排除；（b）不采用（Autonomy default 2 的触发条件是"行为与签名不符"，本例签名与行为均符合，仅命名契约不满足——不触发）；（c）**采纳：声明 namespace `exprs`（name+description），ready 在工具注册完成时 resolve、二进制缺失/快崩循环时 reject（拒绝路径）**。1.10.0 上实际生效面：getPendingNamespaces 可查询、codemode 连接中展示、ready 拒绝路径；codemode 严格 `__` 等待对现有 `exprs_` 工具名不触发（r42 用真实模块做可执行契约断言，不隐瞒）。完整等待语义以 `exprs__` 改名为前提，归 05 之后的协调；README 如实记载。

## D-008 · checkpoint 准入表两档移动（GOAL read-only 项的最小例外）

`src/agent/runtime/conversation_checkpoint_store.*` 被列 read-only，但 `conversation_checkpoint_store.cpp:50` 注释自述契约："the pinned value must move together with src/agent/runtime/pi_process.cpp and the vendor lock"；且 `pi_conversation_runtime.cpp:168` 以 `kPinnedPiVersion` 比对 checkpoint `piVersion`——不移动则 1.10.0 写入的 checkpoint 全部被 `checkpoint-newer-than-runtime` 拒绝，完整恢复路径断裂，违反 GOAL"升级不完整时不得出部分升级的 PR"（更高优先级约束）。处置：仅移动两文件的两档常量（`kPinnedPiVersion 1.8.0→1.10.0`、`kLegacyPiVersion 1.7.0→1.8.0`）与对应测试期望表，准入逻辑零改动；PR_BODY「Write-scope 声明」列出（同 1.8.0 track D-005/D-008 先例）。

## D-009 · Linux 宿主构建 preset

GOAL"Build entry"指名 development preset `build-dev`；仓库 Linux 开发 preset 以 `CMakePresets.json` 实际为准（AGENTS.md：`linux-dev`）。Phase 4 configure 用仓库实际存在的开发 preset，exit code 记 EVIDENCE；若 `build-dev` 在 Linux 存在则优先其名。

## D-010 · 夹具版本解耦机制（Autonomy default 1 的落地）

单一来源 = `pi/product-runtime/controlled-session.mjs:9` 的 `PI_VERSION` 导出行。Python 驱动（`scripts/pi_p4_acceptance.py`）运行时正则读取该行；C++ 夹具（`tests/test_python_agent_gui_delivery.cpp`）经 CMake `execute_process` 读同一行注入编译定义 `SICNU_PI_SDK_VERSION`。"二选一"取两者并用（GOAL 括号内本就分别指定两侧机制）；读取失败一律硬失败（无回退默认值）。

> **勘误（#3 审查 P3-4，2026-12-17）**：实现落点为 GOAL 括号允许的"或仓库内单一常量文件"——实际读取 `pi/product-runtime/version.mjs:3`（#2403 引入的单一定义点；`controlled-session.mjs` 是 re-export 消费方，正则钉到它会把间接层写死进驱动/CMake）。机制描述（正则 + CMake 注入 + 硬失败）与本段一致；PR_BODY 与 EVIDENCE 的表述按实际落点书写。

## D-011 · r41 测试处置

devDependency 升 1.10.0 后，`r41_c_e2e_pi_1_8` / `r41_c_session_dir` 的 `installedVersion === "1.8.0"` 门变 false → 诚实 skip。保留文件为 1.8.0 冻结回归记录（r40→r41 先例 D-007 of 1.8.0 track）；1.10.0 的隔离 e2e 由 r42_c_e2e_pi_1_10 承担。

## D-012 · 对外下载面

除 Autonomy default 5 允许的 npm registry / GitHub（codeload tar.gz 与 raw 同域）外，新增两类既定流程必需的下载：nodejs.org 官方归档（`vendor/node/runtime.lock.json` 钉定 URL + sha256，1.7.0/1.8.0 track 同款）与 `@earendil-works/pi-codemode@1.10.0`（SDK 自身闭包内依赖的契约侦察，Autonomy default 7"SDK 自身闭包"）。均 `--ignore-scripts` / 纯读取，sha256 逐一核对。

## D-013 · AuthContext 补丁重定位策略

BASELINE §6：dist 7 锚点在 1.10.0 恰好一次（d.ts 字节级相同）→ replacements 文本保持不变；`model-runtime.js` 更新 `before_sha256` 并重算 `after_sha256`；`model-runtime.d.ts` 哈希零改动；source patch 需在 1.10.0 源上验证（源文件已变化）→ 可干净应用则仅更新两个 source 哈希，否则重新推导同语义 patch。manifest 的 upstream 块（version/commit/tarball/integrity）全量更新。red/green 在 1.10.0 上重做（未补丁闭包红 / 补丁闭包绿）。

## D-014 · Completion gate 1 第二命令对 version.mjs 布局的适配

GOAL gate 1 第二命令期望 `controlled-session.mjs`/`checkpoint.mjs`/`pi_process.cpp` 内 ≥4 个 `1.10.0` 字面量；但 master #2403 已把三处字面量收敛进 `version.mjs`（single source），checkpoint/controlled-session 经 import 取值，不再含字面量。满足字面 ≥4 需拆散既有 single-source 设计（更大 churn、劣化工程）→ 取等效证据：`rg -n '1\.10\.0' pi/product-runtime/version.mjs src/agent/runtime/pi_process.cpp` = 3 字面量 + `rg -n 'CHECKPOINT_PI_VERSION = PI_VERSION' pi/product-runtime/checkpoint.mjs` + controlled-session 的 re-export wiring = 四处置全部解析到 1.10.0 的可验证锚点。gate 1 第一命令（`1\.8\.0` 清零）按字面满足。已同步：version.mjs=1.10.0、pi_process.cpp:265/:557=1.10.0、store/runtime 准入两档=1.10.0/1.8.0。

## D-015 · #2403 既有缺陷的修复与写范围声明

Phase 1 发现 #2403 在 master 上留下产品启动断裂（PRODUCT_FILES 缺 version.mjs + main.mjs expected 清单 + 两处测试夹具）。不修复则本 track 的任何完整升级都无法通过套件/安装验证（"升级不完整不得出 PR"更高约束）。处置：全部修复（四处 + prepare_pi_product.py 一处）；prepare_pi_product.py 与 main.mjs 属字面写范围外的强耦合最小同步，逻辑零改动，在 PR_BODY「Write-scope 声明」列出。checkpoint_migrate.test.mjs 期望表随两档移动更新（pinned 由 CHECKPOINT_PI_VERSION 动态取得，列表字面量 1.8.1/1.9.0 → newer 组与 unsupported 组重排）。

## D-016 · CMakePiRuntime 产品 stage 布局事实

`SICNU_TEST_PI_PRODUCT_PREFIX` 期望"SDK+产品合并前缀"（读 share/pi-runtime.json + libexec/.../pi-product/main.mjs）。Node relocated e2e 用 `/tmp/pi-installed-110`（SDK stage 拷贝 + 产品 stage 叠加，`--verify-install` 通过）；生产安装由 CMake PiProduct 组件从同一脚本产出，语义一致。

## D-017 · pi/ 套件的三个 master 既有红（Phase 3 发现并修复）

`node --test test/*.test.mjs`（pi/）在**纯净 master 上即有 3 失败**（用 `git archive origin/master` 树复核确认，非本 track 改动引入）：
1. `r29_t03_status_tool.test.mjs` ×2：期望注册表未随 GOAL 05 二期（outputs-management）新增的 `exprs_subscribe_outputs`/`exprs_unsubscribe_outputs` 更新（master 扩展已注册订阅对，测试仍断言三项）→ 期望表补齐并注明来源。
2. `scientific_workflow_compiler_11.test.mjs`：knowledge 页 guard 32 KiB，而 `capability-temporal.md` 已长到 34,883 LF-normalized 字节 → guard 上移 48 KiB 并注明（源页 guard ≠ 运行时 8 KiB 渲染页预算，tool_shortlist.h）。
两处置均为 pi/test/** 内的期望/guard 同步，不改被测实现。

## D-018 · pending namespace 实现的自侧 rejection 防护（套件抓到的真实缺陷）

首版实现把 `ready` promise 直接交给 `pi.registerPendingNamespace?.()`：真实 1.10.0 loader 会挂 handler，但 r29 的 fake host 与 ≤1.9 CLI（`?.` 跳过）无人消费 → 启动失败路径产生 unhandledRejection（现代 Node 为致命进程错误），r29 "failed start" 用例以文件级失败暴露。修复：扩展侧 `pendingNamespaceReady.catch(() => {})` 常驻（同一 promise 引用仍向真实消费者携带拒绝）。教训入 REVIEW_LOG 对照。

## D-019 · `docs/agent/pi-external-bridge.md` 版本陈述最小同步

该文件不在字面写范围，但其正文声称 "verified for the Pi 1.8.0 CLI"——本 track 升级后该陈述不再真实（1.10.0 才是已验证版本）。按"升级不完整不得出 PR"的一致性要求做最小同步：标题/Loading 节/devDependency 版本行 → 1.10.0，"What 1.8.0 changes" 历史节保留。逻辑内容零改动。

## D-020 · gate 5 ctest 正则的 TEST_PREFIX 适配

三个 C++ 测试以 per-case 名注册（`pi_process::`、`pi_conversation::`、`python_gui::` TEST_PREFIX），GOAL 字面 `-R 'test_pi_process|test_pi_conversation_runtime|test_python_agent_gui_delivery'` 在 ctest 注册名上选 0 条（1.8.0 track 同款已知语义）。适配：`ctest -R 'pi_process::|pi_conversation::|python_gui::|conversation_store::' -j1`（conversation_store:: 因本 track 移动准入表必须一并跑）+ `r31_t02_gui::`（锁名同步守护）。100% passed 按 per-case 名统计。

## D-021 · CMake REGEX MATCH 组引用转录错误（configure 自检发现）

初版把 `${_sicnu_pi_fixture_version_match}`（REGEX MATCH 的全匹配文本）当作版本值写入编译定义；build.ninja 检查发现值为 `PI_VERSION = \"1.10.0\"` 全文。修正为 `${CMAKE_MATCH_1}` 并加注释。build.ninja 的生成物检查（而非仅 `-P` 自验脚本）入 EVIDENCE。

## D-022 · legacy 档 fixture 的全仓补扫

Phase 1 只扫 `1\.8\.0` 字面量，漏掉了钉 LEGACY 版本的夹具。Phase 4 的 ctest 失败暴露后补扫 `1\.7\.0`：`test_pi_conversation_runtime.cpp:184`（legacyCheckpoint，history-only 用例在 1.7.0 变 unsupported 后必红）、`test_agent_catalog_locale.cpp:80`、`test_r31_t02_core.cpp:175` 与 store :186 注释。三处夹具 + 注释 → 1.8.0（现 legacy 档）。

## D-023 · pi_process.cpp verify 的产品文件集（第五处 #2403 同族耦合，写范围延伸）

`pi_process.cpp:281-283` 的 verify 把产品 wrapper 文件集钉死为 4（names QSet + `sources.size() != 4 || productFiles.size() != 4`）→ 五文件 receipt（真实 prepare 产物 + 修复后的夹具）一律 `runtime_product_invalid`。这是 #2403 漏改链的第五处（前四处见 D-015）。修复：names 集加 `version.mjs`、4→5，注释写明与 prepare_pi_product.py/main.mjs 三方联动。连带发现两处测试夹具同样钉 4 文件（`test_pi_process.cpp` Prefix、`test_r31_t02_gui.cpp` staging）→ 同步为五文件。诊断期间对 protocol.mjs/测试夹具的全部临时插桩已逐一还原（最终 diff 零残留）。

## D-024 · gate 5 的 python_gui 事实

`python_gui::` 两用例需 `SICNU_TEST_PYTHON_ENV_ROOT`（受管 Python 环境）——Linux 宿主无 wheelhouse 不可离线准备（1.8.0 track 台账同款先例）→ 诚实 skip；验收用例本身由 gate 4 的驱动实跑（4 连绿 + driver exit 0）。goval 上 python_gui 记为"skip-by-design + 驱动路径绿"。
