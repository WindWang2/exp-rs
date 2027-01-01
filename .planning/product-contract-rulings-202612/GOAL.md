# GOAL — 03 · 基础完善：产品契约裁决清单 —— 台账里 13 条“待产品裁决”条目的收口（内嵌清单 + 预选默认读法）

/goal-loop  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best  rounds<=6

> **Track branch:** `zcode/product-contract-rulings-202612` (worktree `../exp-rs-product-contract-rulings-202612`, off `origin/master`)
> **Mode:** unattended long-running epic with an inner loop. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 深审清单清偿到今天，有一批条目被各批次一致地标为“两种读法都成立、改动即改对外契约，待产品裁决”，于是谁都不动。本 track 给这 13 条**逐条预选一个默认读法**（见下表，由本次分析代为拟定，维护者可在启动前直接改表），按默认读法实现、配测试、写进一份 ADR，并在 PR 正文顶部列成“产品裁决清单”供维护者逐条确认。**PR 只创建、不合并**——最终裁决权仍在维护者手里。**不运行全量快速套件**，只跑定向测试。
> **Write scope:** 下表“位置”列所指向的文件及其直接私有助手（`src/data/governance/workspace_service.cpp`、`src/data/source_descriptor.*`、`src/providers/wms/qgswmsprovider.cpp`、`src/python/isolated/python_worker_process.cpp`、`src/python/qgis_python.cpp`、`src/python/sdk/exprs/plugin.py`、`src/geospatial/cog/cog_remote.cpp`、`src/geospatial/fabric/virtual_cube.cpp`、`src/geospatial/multidim/multidim_cube.cpp`、`src/geospatial/remote/range_cache.cpp`、`src/app/qgsclipboard.cpp`、`src/app/main_window.cpp`、`src/geospatial/products/cn_product_metadata.*`）；`tests/**`（回归用例与 fixture；`tests/CMakeLists.txt` 只追加或修改本 track 触及测试的注册行）；`docs/adr/0224-product-contract-rulings-2026-12.md`（新；编号固定为 0224——同批另一条 track 预占 0225）；记录这些契约的既有文档（Phase 0 列出清单后逐处更新）；`docs/development/master-residuals.md`（把 13 行的状态从“待产品裁决”改写为“已按 ADR 0224 裁决”）；`.planning/product-contract-rulings-202612/`
> **Read-only:** `.github/workflows/**`；同批其它 track 的文件（Phase 0 取清单）：`src/processing/**`、`src/operators/**`、`src/cli/**`（→ 01；其中 01 也会改 `src/geospatial/remote/range_cache.cpp` 的其它段落——先合入者为准，后到者 rebase）；`scripts/local-gate.sh`、`cmake/**`、`resources/translations/**`（→ 02）；`src/agent/**`、`src/app/main.cpp`、`pi/**`（→ 04）；`src/app/map_tools/**`、`src/app/workbench/classification_studio_widget.*`、`src/agent/spatial_tools/governance_tools.cpp`（→ 05）；`vendor/**`、`src/core`、`src/gui`
> **Baseline captured:** 2026-12-31 · `origin/master` = `8610e22ff`（2026-12-31）· open PRs 0 · 台账中“待产品裁决”条目 13 条（另有 1 条归 05）

## Mission

`docs/development/master-residuals.md` 是各批次清偿 track 的处置台账。统计其中带 `needs-product-track` / `needs-domain-ruling` 的行，共 14 条：13 条是 P2/P3 深审发现里“修与不修都改变对外契约”的条目，1 条（分类工作台的魔棒槽）属于功能去留、由同批 05 按功能落地处理。剩下的 13 条悬在台账里，每一条都写明了两种读法。

本 track 的做法是把它们当成 13 个**有明确选项的契约决定**来做：每条按预选的默认读法实现；实现必须带一个“换成另一种读法就会失败”的行为级测试；13 条裁决连同理由写进 ADR 0224。这样维护者得到的不是又一个“待裁决”，而是一份**可以逐条确认或否决的清单**——否决某一条时，只需按 ADR 里记下的另一种读法改回去（测试已把两种读法的差别钉住）。

## 内嵌裁决清单（13 条；“预选默认读法”由本次分析拟定）

| # | 编号 | 级别 | 位置 | 两种读法（清单原文摘要） | 预选默认读法 |
| --- | --- | --- | --- | --- | --- |
| 1 | EN-29-F09 | P2 | `src/data/governance/workspace_service.cpp:1026` | 2 s 正向完整性缓存窗口内的存储损坏：(a) 保存失败关店 (b) 照写并在 payload 标注 degraded | (a) 保存失败并返回类型化错误（附“重建索引”的恢复提示），不向可能已损坏的存储继续写入 |
| 2 | X-EN-06-F15 | P2 | `src/data/source_descriptor.cpp:19` | SourceKey 纳入 authConfigId 改变持久化去重身份：(a) 按认证身份拆分（修正确性） (b) 维持 URL 级去重（保连续性） | 仅当 `authConfigId` 非空时把它纳入 SourceKey：无认证的描述符身份不变（旧工程连续），有认证的按认证身份拆分 |
| 3 | EN-20-F11 | P2 | `src/providers/wms/qgswmsprovider.cpp:4731/5336` | GetMap / GetTile / GetLegend / FeatureInfo 响应体无上限：(a) 每请求类固定字节帽（可能拒合法大图） (b) 按 w×h×4×slack 推导帽（需逐路径管线 + abort 语义） | GetMap / GetTile 取 (b)：按 w×h×4×slack 推导上限并带 abort；GetLegend / FeatureInfo 取 (a)：固定字节帽 |
| 4 | EN-23-F07 | P2 | `src/python/isolated/python_worker_process.cpp:130-135` | 同步 waitForStarted(500)：(a) 保持同步契约（UI 卡 ≤500 ms 有界） (b) async start API（改动全部调用方与崩溃恢复） | (a) 保持同步；把 500 ms 的有界等待写成类型化结果，并用用例钉住超时路径 |
| 5 | EN-23-F10 | P3 | `src/python/qgis_python.cpp:499-506` | `SICNU_EMBED_PYTHON=OFF` 为默认；启用时仍在宿主 `Py_Initialize`，与“GUI 不嵌入”硬契约存在张力：(a) opt-in lane 属白名单 (b) 移除嵌入路径 | (a) 保留 opt-in 通道并在契约文档中列为显式白名单例外；加一条门禁：默认 OFF 的构建里宿主可执行文件不出现 `Py_Initialize` 符号 |
| 6 | EN-24-F04 | P2 | `src/python/sdk/exprs/plugin.py:143-149` | 参数 `maximum` 缺失：插件侧 clamp 与 host 侧 AlgorithmDescriptor 契约，以谁为准 | host 侧契约优先（描述符的 `maximum` 为准并先校验）；插件侧 clamp 作为纵深保留 |
| 7 | EN-16-P3-10 | P3 | `src/geospatial/cog/cog_remote.cpp:190-195` | NetworkError 分类需要 GDAL 错误类别管线（现 validateCog 一律 OpenFailed + details）——扩 taxonomy 与维持现状 | 扩 taxonomy：按 GDAL 错误类别把网络类失败归为类型化的 NetworkError，其余保持 OpenFailed |
| 8 | EN-17-F07 | P2 | `src/geospatial/fabric/virtual_cube.cpp:475` | authid 非空即 valid，丢掉 authority-less WKT：(a) CrsInfo 保留 + 语义比较 (b) 维持 authid 身份 | (a) 保留 CrsInfo 并做语义比较，不丢弃合法的无权威 WKT |
| 9 | EN-17-F08 | P2 | `src/geospatial/multidim/multidim_cube.cpp:242` | descriptor `toJson` 原样 path 与 `fromJson` 往返依赖冲突：导出脱敏变体与持久化保真 | 持久化用例保持原样 path（往返保真）；对外导出走显式的脱敏变体 |
| 10 | EN-18-F04 | P2 | `src/geospatial/remote/range_cache.cpp:1484-1509` | 旧句柄跨 generation 的 Read / Seek_END 语义：(a) 旧句柄 typed 失败 (b) 带警告续用旧 size | (a) 跨 generation 的旧句柄返回类型化失败 |
| 11 | UI3-02-F06 | P2 | `src/app/qgsclipboard.cpp:518-535` | (a) 现契约 #2316 / UI-02-F01——不可变换的单要素降级为未变换几何并继续粘贴其余（静默空间错位）；(b) 跳过该要素并告警（无错位但静默丢要素） | (b) 跳过该要素，并在粘贴结果中明确告知跳过了几条——绝不静默写入错误坐标系；同步更新 #2316 所述契约的文档 |
| 12 | UI3-02-F13 | P2 | `src/app/main_window.cpp:564` | (a) 维持现状（autosave 在 GUI 线程同步写，超预算仅事后通知）；(b) 自适应退避；(c) 后台快照写（需线程安全的项目快照设计） | (b) 自适应退避：写耗时超预算时拉长有效间隔并设上限，偏离用户配置值时通知用户；(c) 记为后续 track，不在本 track 做 |
| 13 | 台账 `needs-domain-ruling`（cn_products 别名层） | — | `src/geospatial/products/cn_product_metadata.cpp` | “产品本地编号 → 官方波段”的别名解析层未实现；未知编号必须降级 unknown、绝不猜测（真实产品的编号形态需官方文档裁定） | 实现别名解析层：已知别名映射到官方波段，未知编号降级 `unknown`；不对官方编号形态作任何断言，文档写明“别名表可随官方文档修订” |

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 8610e22ff..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF 或 TLS 握手超时，同一命令重试 3 次；仍失败才改用无认证 REST。全部失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。基线为 0 条；若出现开放 PR，把它的每个路径列入 BASELINE.md 的 `OWNED_BY_OPEN_PR` 表，本表“位置”若落在其中 → 该条 `deferred-owned-by-<PR#>`；对应 PR 合入后 rebase 并移回工作清单。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. **逐条定位与取证**写入 BASELINE.md：对 13 条各取——位置处的现行代码（3–10 行上下文）；台账原文（`git grep -n '<编号>' origin/master -- docs/development/master-residuals.md`，第 13 条按 `needs-domain-ruling` 检索）；原清单行的“问题摘要”；受影响的调用方清单（`git grep -n '<符号>' -- src tests`）；现有测试与它们对当前行为的断言（这些断言就是“换成另一种读法会失败”的现成材料）。
5. **契约文档清单**写入 BASELINE.md：每一项裁决对外可见的行为记录在哪些文档 / 注释 / ADR 中（#2316 与 UI-02-F01 所述的剪贴板契约、autosave 的配置项文档、持久化格式的说明、WMS 提供方的文档、`SICNU_EMBED_PYTHON` 的构建说明等），逐条列出路径与段落。
6. 读规范与记录：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`、`.agents/skills/domain-modeling/ADR-FORMAT.md`（本 ADR 的体例）；`gh pr view 3020`（13 条 `needs-product-track` 的原文语境）与 `gh pr view 3022`（`UI3-02-F06` 的两种读法）；`docs/adr/README.md`（台账与编号规则——确认 0224、0225 未被占用）。
7. **vendored 约定**写入 BASELINE.md：第 3 条的位置在 vendored QGIS 的本地部分（`src/providers/wms/`）。查明仓库对“本地修改 vendored QGIS”的既有标注方式（对照 `gh pr view 3006` 的 diff 与更早的本地改动）；没有约定时，每处改动上方加一行 `// exp-rs <清单编号>: <一句话原因>`，并在 DECISIONS.md 记录这是新增的标注方式。
8. **测试落点**写入 BASELINE.md：13 个位置文件各自被哪些测试目标编译或链接；每个测试目标记一条 `ctest -N -R '<名>::'` 的匹配数与一次定向运行的基线结果。
9. 落盘 `.planning/product-contract-rulings-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/product-contract-rulings-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's “surface options / clarify” duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新轮次，按已完成轮次走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未实现的裁决编号清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立核对 13 条的现行代码、调用方与现有断言；核对契约文档清单）；#2 = 内循环对抗审查 + 终审（P0/P1：每项实现是否严格对应预选读法——尤其第 2 条的身份变更对已持久化数据的影响、第 10 条的类型化失败是否会让现有调用方在非错误路径上误判、第 11 条跳过要素时剪贴板与选择集的状态是否一致、第 12 条的退避是否可能把 autosave 无限推迟、“另一种读法会失败”的用例是否真的能区分两种读法；vendored 文件的改动是否越出最小守卫）；#3 = Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + ADR 体例 + 本文 Completion gate 逐条核验 + 证据正则的匹配数核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/product-contract-rulings-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: `CMakePresets.json` 的 `linux-dev` 预设——`cmake --preset linux-dev && cmake --build --preset linux-dev`，产物在 `.build/linux-dev`；Windows 为 `pwsh -File scripts/build.ps1 -Test`。**严禁在仓库内新建 `build`、`build-*`、`cmake-build-*` 目录。** `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028). 每轮只构建该轮改动影响的测试目标。第 5 条的符号门禁另需一次默认选项的链接（`nm -D` / `nm` 查 `Py_Initialize`）。
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. **同一构建树上同时只运行一个 ctest。**
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；**不运行全量快速套件**（不调用 `scripts/dev/run_fast_suite.py`）；收尾运行 `bash scripts/local-gate.sh --fast`（退出码 0；并把本 track 新增的全部测试目标经 `--targets` 交给门禁构建，或逐个显式构建）。本 track 新增的每个 Catch2 测试目标在 `sicnu_discover_tests` 登记时带 `TEST_PREFIX <目标名>::`（用例注册名为 `<目标名>::<用例名>`）。**证据正则先验匹配**：凡以 `ctest -R` 为证据，先 `ctest -N -R <pattern>` 并把匹配数写入 EVIDENCE.md；匹配数为 0 的“通过”不算证据；Catch2 二进制按用例名注册（形如 `test_x::<case>`），对它们不得使用 `^test_x$`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/domain-modeling/SKILL.md` | ADR 0224 的体例与“决策—依据—后果”写法 | R6 |
| `.agents/skills/tdd/SKILL.md` | 每项裁决先写“按默认读法通过、按另一读法失败”的用例 | R1–R5 |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 第 1、10、11 条的现行行为复现 | R1–R5 |
| `.agents/skills/code-review/SKILL.md` | 子代理 #2/#3 的审查流程 | R1–R6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | `range_cache.cpp`、`tests/CMakeLists.txt`、台账的 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：裁决以上表“预选默认读法”为准；实现状态 ∈ {implemented-as-default, implemented-as-other, blocked-by-<原因>}；ADR 0224 每条记录“编号 · 取哪种读法 · 依据 · 对外可见的变化 · 回退方式”。
2. **失败项处置**：实现中发现预选读法不可行，或它会破坏上表未预见的既有契约且无法在本 track 内给出迁移 → 取另一种读法并标 `implemented-as-other`，在 PR_BODY 的「偏离预选」表中写明原因；两种读法都不可行 → `blocked-by-<原因>` 并附证据；现有测试对当前行为有断言 → 更新断言并在 PR_BODY 列出（“旧断言 → 新断言 → 对应裁决编号”）；第 2 条的迁移——已持久化的无认证描述符保持旧身份，不迁移；第 3 条在 vendored 文件中只加上限与 abort，不改 WMS 的其它逻辑；第 12 条的退避设硬上限（有效间隔不超过配置值的 8 倍且不少于配置值），退出退避的条件是连续两次写入在预算内完成；第 13 条的别名表放在 `cn_product_metadata` 一侧的常量表里并带来源注释，未知编号返回 `unknown`。
3. **命名/编号**：新增回归测试 `tests/test_contract_rulings_w1.cpp`（可按条拆多个；每个 `TEST_CASE` 名含条目编号）；每轮一个 commit（`fix(contracts): <编号列表> <一句话>`）；ADR 文件名固定 `docs/adr/0224-product-contract-rulings-2026-12.md`。
4. **资源与超时**：单条的取证 + 实现 + 用例 + 定向测试 ≤ 35 分钟；每轮 2–3 条；超时记 EVIDENCE.md 并在本轮末尾重试一次，两次超时则该条按 `blocked-by-budget` 处置并在下一轮补跑。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节（UI3-02-F13 的 (c) 后台快照写——需要线程安全的项目快照设计；台账中其余 `deferred-owned-by` 条目）；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 台账里的待裁决条目 | `git show origin/master:docs/development/master-residuals.md`（543 行）：含 `needs-product-track` 17 处、`needs-domain-ruling` 1 处；去重后对应 13 个编号（EN-29-F09、X-EN-06-F15、EN-20-F11、EN-23-F07、EN-23-F10、EN-24-F04、EN-16-P3-10、EN-17-F07、EN-17-F08、EN-18-F04、UI3-02-F06、UI3-02-F13）与 cn_products 别名层一条 |
| 各批次对这类条目的口径 | PR #3020 正文：“`needs-product-track` 写明两种读法”；PR #3022 正文：`UI3-02-F06` “两种读法……哪侧正确是产品决定，改动即改对外契约” |
| 剪贴板现行契约是“降级并继续” | 台账 `UI3-02-F06` 行：“现契约 #2316/UI-02-F01——不可变换的单要素降级为未变换几何并继续粘贴其余（NothingHappened 惯用法），代价是静默空间错位” |
| autosave 的三种读法 | 台账 `UI3-02-F13` 行：”(a) 维持现状……(b) 自适应退避……(c) 后台快照写……路由：session/autosave 产品 track“ |
| 嵌入 Python 默认关闭 | `CMakeLists.txt:367`：`option(SICNU_EMBED_PYTHON "Embed optional Python console in desktop app" OFF)` |
| 位置有效 | 对 `origin/master` = `8610e22ff`：13 个位置文件全部存在 |
| ADR 编号 | `ls docs/adr` 当前最高 0223；0224 由本 track 使用，0225 预留给同批 04 |
| 开放 PR | `gh pr list --state open` → 0 条 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| R1 | 第 1、2 条：工作区存储与描述符身份 | 类型化的保存失败 + 恢复提示；带迁移说明的 SourceKey；用例区分两种读法 |
| R2 | 第 3、4 条：WMS 响应上限、Python 子进程启动 | 推导上限 + abort（vendored 最小守卫 + 标注）；类型化的有界等待 |
| R3 | 第 5、6、7 条：嵌入 Python 白名单、插件 `maximum`、COG 错误分类 | 符号门禁用例；host 优先校验；NetworkError taxonomy |
| R4 | 第 8、9、10 条：CRS 身份、cube 描述符序列化、跨代句柄 | CrsInfo 语义比较；持久化与导出分离；类型化失败 |
| R5 | 第 11、12、13 条：剪贴板、autosave、cn_products 别名层 | 跳过并告知；自适应退避（带上限与退出条件）；别名表与 unknown 降级 |
| R6 | ADR 与台账 | ADR 0224（13 条裁决）；契约文档更新；台账 13 行改写；PR_BODY「产品裁决清单」与「偏离预选」表 |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 13 条取证 + 契约文档清单 + vendored 约定 + 测试落点 + GOAL/BASELINE 落盘 | 30 |
| 1–4（R1–R6，每轮 28） | 内循环：R1–R5 每轮 2–3 条裁决；R6 ADR 与台账 | 168 |
| 5 | 收口（最终 rebase 后重新编译并运行本 track 全部新增测试目标）+ 认证（`local-gate --fast`）+ 文档 | 40 |
| 6 | 交叉复核（3 只读子代理） | 34 |
| 7 | 复核发现修复 + Rebase + PR | 28 |

内循环协议（每轮）：① 取本轮的 2–3 条 → ② 先写“按预选读法通过”的用例与“按另一读法失败”的对照 → ③ 最小实现 → ④ 定向 `ctest -R`（先 `ctest -N` 记匹配数）→ ⑤ 更新受影响的旧断言与契约文档 → ⑥ commit → ⑦ 在 EVIDENCE.md 轮次表回填状态。循环出口：13 条全部有实现状态 / 达到 rounds<=6 / 阶段包线用尽。

## Required planning files

`.planning/product-contract-rulings-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含 13 条取证、契约文档清单、测试落点、`OWNED_BY_OPEN_PR` 表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 13 条各有实现状态 → PR_BODY 的「产品裁决清单」恰 13 行，每行有状态（`implemented-as-default` / `implemented-as-other` / `blocked-by-<原因>`）、用例名与对外可见的变化；`blocked-by-*` 合计 ≤ 2 行；「偏离预选」表列出全部 `implemented-as-other`。
2. 两种读法被测试区分 → 每个 `implemented-*` 条目至少有一个行为级用例在本机通过，且 EVIDENCE.md 中记录了“把实现临时切到另一种读法 → 该用例失败 → 还原”的突变检查；`ctest -N -R 'contract_rulings'` 的匹配数 ≥ 13（数字写入 EVIDENCE.md），运行 100% passed。
3. 身份变更不破坏旧数据 → 第 2 条有用例证明：不含 `authConfigId` 的已持久化描述符按旧身份加载；含 `authConfigId` 的按认证身份去重。
4. 剪贴板不再静默错位 → 第 11 条有用例证明：跨 CRS 不可变换的要素不被粘贴、其余要素照常粘贴、结果中告知跳过数量；对应的契约文档已更新（`git diff --name-only origin/master -- docs` 含该文档）。
5. autosave 退避有界 → 第 12 条有用例（注入慢写入器）证明：有效间隔随超预算而增长、到达上限后不再增长、连续两次预算内完成后回到配置值。
6. 第 5 条的符号门禁 → 默认选项构建出的 `sicnu_geo_rs` 中 `nm -D`（或 `nm`）检索 `Py_Initialize` → 0 命中（命令与输出粘入 EVIDENCE.md；该检查写成脚本化用例并入测试）。
7. 新增测试确实被编译并运行 → PR_BODY 列出本 track 新增与修改的全部测试目标；对其中每一个，EVIDENCE.md 有一条“最终 rebase 之后：构建退出码 0”与"`ctest -N -R '<目标>::'` 匹配数 ≥ 1、运行 100% passed”的记录。
8. ADR 与台账 → `test -s docs/adr/0224-product-contract-rulings-2026-12.md` → exit 0，正文含 13 条裁决；`git diff origin/master -- docs/development/master-residuals.md` 中 13 个编号对应行的状态不再是“待产品裁决”。
9. 门禁与声明 → `bash scripts/local-gate.sh --fast` → 退出码 0（摘要粘入 EVIDENCE.md）；PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` → 无输出；EVIDENCE.md 中不出现 `run_fast_suite.py`。
10. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \|\|\| P1 \|.*open' .planning/product-contract-rulings-202612/REVIEW_LOG.md` → 0。
11. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/product-contract-rulings-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-product-contract-rulings-202612 -b zcode/product-contract-rulings-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/product-contract-rulings-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每轮完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。每两轮执行一次 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
4. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` “存在性断言”节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/product-contract-rulings-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/product-contract-rulings-202612 --title "fix(contracts): 产品契约裁决清单 —— 台账中 13 条待裁决条目的收口（ADR 0224）" --body-file .planning/product-contract-rulings-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用、ADR 0224 已被其它 PR 占用且无法协商）：在 EVIDENCE.md 写收尾报告（已实现裁决、blocked 条目、失败步骤原文、退出码），向用户报告后停止。
