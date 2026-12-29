# DECISIONS — outputs-phase5-availability-and-restore-202612

autonomy=full：全部决策在此记录，不向用户提问。每条含"选项 → 取舍 → 依据"。主 track 传承：前序 track（outputs-encryption-and-mcp-http-202612）的 D-1（可插拔后端 + 人工决策项）与 D-12（口令来源）保持不变，本 track 不重新裁决。

## D-1 构建预设：`linux-dev`（GOAL 写的 `build-dev` 不存在）

`cmake --list-presets`：base/linux-dev/win-dev/dev-default/offline-lab/ci-fast/ci-full/sanitizer-debug/release-package，无 `build-dev`（前 track D-8 同款事实）。验收命令的实际路径形：`.build/linux-dev/sicnu_geo_rs_cli outputs pack --check-backend`（CLI 二进制经 RUNTIME_OUTPUT_DIRECTORY 落在构建树根，`src/cli/CMakeLists.txt:323-326`；gate 1 字面的 `build-dev/src/cli/sicnu_geo_rs_cli` 路径形在本仓库不存在）。gate 1 的判定按"退出码 ∈ {0,5} + stdout 合法 JSON"执行于真实路径。AGENTS.md §2 与 goal-template 的 canonical 同为 linux-dev。

## D-2 开放 PR 交叠：8 个开放 PR（baseline 记 0），仅 `.gitignore` 一文件交叠

复核 `gh pr list` → #3002-#3009。无 PR 覆盖本 Mission ≥ 50%；write scope 内源文件零交叠；#3009/#3002 各自向 `.gitignore` 追加自己的三行白名单块（不同 slug 块，非同几行）→ 本 track 照惯例追加独立块，rebase 冲突按 resolving-merge-conflicts 技能解（同文件不同 hunk，预期可自动合并）。tests/CMakeLists.txt 无开放 PR 持有（#3005 持有的是 `src/processing/CMakeLists.txt`，本 track 只读）。

## D-3 恢复点记录的字段与去重

- 选项：(a) 复用普通导出记录 + 新增状态值；(b) 独立 `kind: restore-point` 记录流，与普通记录并存；(c) 每次导出一行、原地更新状态。
- 取舍：**(b)**，按 GOAL autonomy default 1 字面（"追加 `kind: restore-point`…缺省视为普通导出记录"）。`manifestPath` 字段已存在于 schema（三期就有），无需新增——中断/取消记录的 manifestPath 指向 staging 内或已发布位置的 manifest.json。状态词汇扩展：`running | ok | partial | failed | cancelled`（旧值 ok/partial 不动，加载端对新值透明）。**started 与 ending 各写一条**（gate 3 要求三种结局各一条记录；started 记录承担"进程中断后留下悬挂 running 行"的信号职责 = 恢复点视图的中断候选来源）。同一导出在 store 中产生两行（started+ending）属有意冗余，视图端按 destinationDir+时间就近配对展示，滚动 ≤500 上限自然收敛。
- 依据：GOAL default 1；gate 3；BASELINE §2（schema 现状）。
- **（Phase 6 措辞修订，审查 3-6）**"视图端就近配对展示"改为如实描述：恢复点视图 = 扁平 kind 过滤列表（新到旧，running 行即中断信号，无配对折叠）。

## D-4 `results_panel_widget` 唯一改动点的落点："导出并加密"入口 = 导出启动接缝

- 事实：results panel **不存在**任何加密入口（全树 grep `ExportCryptoDialog|导出并加密` 在 src/agent/widgets 零命中）；GUI 加密打包唯一入口是 窗口菜单 → ExportCryptoDialog（main_window_docks.cpp:1015）。write scope 只允许本文件改"仅'导出并加密'入口一处"。
- 选项：(a) 新增一个"导出并加密…"按钮（新用户面，Mission 未要求）；(b) 把改动落在导出启动的唯一漏斗 `launchExport`（按钮/拖放/重跑全部经过）——它是"导出（并在后续流程中加密）"路径的单一入口，恢复点钩子在 ExportOptions 组装处安装一次即覆盖全部导出结局。
- 取舍：**(b)**。理由：恢复点记录（WP B）必须覆盖按钮、拖放、重跑三种启动路径，否则"取消/失败"结局漏记；(a) 会引入 Mission 未要求的用户可见变更与第二份 ExportCryptoDialog 依赖。dock（不可写）的 rerun 路径同样经 `startExportToDirectory → launchExport`，钩子自动生效。记为对 write scope 一语的落点解释；若 reviewer 认为需要可见按钮，属单文件小改动，PR 评审时可加。
- 依据：BASELINE §2（导出启动路径盘点）；gate 3 须覆盖三种结局；write scope 字面约束。

## D-5 恢复点记录器放下载中心（静态写 store），不经 dock 信号

dock（agent_copilot_dock_widget）不可写 ⇒ 不能新增 dock 级信号连接。选项：(a) results panel 直接持有 DownloadCenterWidget 指针 —— 两者是兄弟 widget，无所有权关系，引入新耦合；(b) 静态 `DownloadCenterWidget::appendRestorePointRecord(...)`：无实例写 store 文件（load→append→save，SICNU_DOWNLOAD_HISTORY 尊重，500 滚动），实例构造时 reload。
取舍：**(b)**。回调在工作线程触发 → 静态记录器只做文件 IO + JSON（无 QWidget 触碰）；单写者由 panel 的 `m_exportRunning` 门禁保证（同一时刻仅一个 GUI 导出），CLI 侧不写此 store。与既有 store 惯例（QSaveFile 原子提交）一致。
依据：write scope（dock 不可写）；BASELINE §2。

## D-6 `--check-backend` 的形态与诊断边界

- 形态：`outputs pack --check-backend`（不带 dir/--out 时合法；`commandOutputsCrypto` 内、pack 参数校验前短路）。stdout 一份 `sicnu.crypto-backend-status/1` JSON：`{schema, backend, available, missing, version?, next_steps[3]}`；exit 0/5（GOAL default 1）。JSON 文档在**所有模式**下都走 stdout（该子功能的产品就是 JSON；gate 1 要求 stdout 合法 JSON 含四字段）；JSON 模式下文档**替代** envelope（单一文档，不双打）；文本模式下不可用时另发标准 `[E-5:MISSING_DEPENDENCY]` 四元组到 stderr（ADR 0211 纪律保持）。
- 诊断内容：缺失时 `missing` 说明"PATH 上找不到 openssl 工具"；可探测到时附 `version`（`openssl version` 捕获的首行，截断 200 字符）。不读取任何用户数据、不触碰 vault、不打印任何环境变量的**值**或用户路径（default 5；子代理 #2 将逐行复核）。
- `next_steps` 固定三条（可执行、不引导安装本 track 外的软件之外的东西）：(1) 安装系统 openssl 工具（给出常见包管理命令形态）；(2) 改用不加密导出 `outputs export`（manifest 校验链仍可用）；(3) 由维护者决策引入进程内审计密码库（指向 docs/security/export-encryption.md 事实表）。
- 打包失败路径：`vaultFailure` 的 hint 升级为同内容三行（探测结果 + 三种下一步），与 `--check-backend` 输出同源（同一 probe 函数）。
- 依据：Mission；GOAL default 1/5；gate 1。

## D-7 WP A 探测的技术形态：`probeCryptoBackend()` 自由函数 + 后端接口不动

选项：(a) 给 `OutputCryptoBackend` 加 virtual `probeDetails()`；(b) Qt-free 自由函数 `probeCryptoBackend(OutputCryptoBackend*)` 内做探测（默认后端时直接探测系统工具并捕获版本输出）。
取舍：**(b)**——write scope 限定"仅：后端探测与诊断信息的改进；不新增后端实现"，(a) 改抽象面（未来实现者负担 + moc-free 虚函数面变更），(b) 保持接缝签名不变。版本捕获用 popen（POSIX）/_popen（Windows）一次性 `openssl version`，仅诊断用，不进缓存。
依据：write scope 字面；D-1（接缝不动原则）。

## D-8 受裁例外（write scope 之外的必要触碰）

1. `tests/test_data_doctor_dialog.cpp` — gate 5 明文要求"Data Doctor 的离屏用例断言摘要含…一行"；该文件不在 write scope 清单，但没有它 gate 5 无载体（前 track D-13 同款裁决）。仅追加用例，不改既有用例。
2. `.gitignore` — runbook 第 2 步明文授权的三行白名单（同时是 #3009/#3002 的交叠文件，D-2）。
3. `tests/test_output_export_convert.cpp` — gate 3 明文要求"`ctest -R 'test_output_export|test_download_center'` 中新增用例断言三种结局"；(Phase 6, 审查 3-2 补记) D-16 使 GUI 载体不可链接后，该文件是 gate 3 在 test_output_export 家族内的 Qt-free 载体。仅追加用例，不改既有用例。
4. `tests/test_output_retention.cpp` — WP-D 交付项（temp 统计 / delta / sidecar）需要单元载体；write scope 的测试清单只列了两个新文件，未覆盖本 track 对 output_retention 的 API 追加。(Phase 6, 审查 3-2 补记) 仅追加用例。
5. `resources/translations/sicnu_zh_CN.ts` — write scope 明文在清单（`resources/translations/*.ts`），非例外，列出仅为提醒：只追加新字符串条目。
6. `.planning/`、`REVIEW_LOG` 引用的注释文本——测试文件头部注明受裁依据的注释行属于用例追加的一部分，不构成对既有行的修改。

## D-9 Data Doctor 可回收统计的实现位置与预算

- 选项：(a) GUI 线程同步计算（阻塞风险）；(b) examine 池任务内顺带计算（与 batch 同一后台任务）；(c) 独立 QTimer 轮询（违反"never polled"架构惯例）。
- 取舍：**(b)** —— `startExamination` 的池 lambda 在 `runBatchConcurrent` 之后执行 `collectOutputRecords + evaluateRetention`（默认规则 7 天/quota off，纯内存统计；records 来自治理镜像 + provenance，无工作目录递归扫描——sizeBytes 已在记录内），耗时随 batch 结果一起 marshal 回 GUI；elapsed > 5000 ms 时摘要行显示"评估超时"（default 2/4）。评估纯 dry-run，绝不删除。
- 依据：BASELINE §3（评估入口纯函数、≤5 s 预算内）；ui-architecture 事件驱动惯例；default 2。

## D-10 重新导出到同一目标的判定顺序（防误删用户文件）

判定序列（`download_center_widget` 内实现，导出执行仍走 dock 既有 rerun 路径，无第二导出实现）：
1. 目标目录不存在 → 直接 `rerunRequested(assets, dest)`（dock 原生路径）。
2. 目标存在且 `manifest.json` 可解析为 `sicnu.output-manifest/1` 且 destination 字段指向该目录，且目录内每个普通文件（含 manifest.json）都在清单条目内（相对名精确匹配）→ 该目录 100% 本产品导出物 → 删除该目录（std::filesystem::remove_all；目录 symlink 情形先 `symlink_status` 判定，符号链接按外来处理）→ `rerunRequested(assets, dest)`。
3. 存在清单之外任何条目（含子目录、symlink、无法解析的 manifest）→ **不删不动**，`rerunRequested(assets, dest)`（dock 会派生 `-rerun-<ts>` 同级新目录，永不覆盖）+ 视图状态行提示"目标含导出清单之外的文件，已改用新的时间戳子目录"。
- 判定依据只有本产品写入的 manifest（default 2 的"判断依据必须是本产品写入的 manifest 或 staging 标记"）；`.exp-rs-export-*` 前缀仅用于清理（D-11），不用于重导出替换判定。
- 依据：GOAL default 2；Mission（不覆盖外来文件）。

## D-11 清理中断导出的候选与拒绝条件

- 候选枚举：每条恢复点记录的 destinationDir 的父目录下、名字以 `.exp-rs-export-` 开头的一层目录（staging 前缀 = 本产品标记，output_export.cpp:1185/1218）。扫描深度 1、上限 200 目录、总预算 ≤30 s（default 4）。
- 可删除：目录名带 `.exp-rs-export-` 前缀（staging 标记）**且**（无 manifest.json ⇒ crash 残留，或 manifest.json 解析为 `sicnu.output-manifest/1` 且目录内全部普通文件都在清单内）。
- 拒绝并提示"该目录不是由导出创建"：名字无前缀且（无 manifest 或 manifest 非本产品 schema）；或带前缀但目录内存在清单之外的文件（可能被用户塞入内容的 staging）。
- 删除走 `QDir::removeRecursively`（Qt 语义：unlink 不跟随目录 symlink；审查 2-9 实证）。清理是显式用户动作（按钮），绝不自动运行。
- **（Phase 6 修订，审查 2-4）**新增 **mtime 新鲜窗口 10 分钟**：窗口内修改过的候选视为可能属于进行中的导出，跳过并如实提示（staging manifest 在导出最后才写入，活动导出与 crash 残留仅凭内容不可分；完全协调需 dock 暴露运行门禁——dock 不可写，列入后续项）。同批修订（审查 2-1/2-2）：staging 枚举与 manifest 守卫扫描补 `QDir::Hidden`（点开头目录在 Unix 上是隐藏项；隐藏外来文件此前会绕过守卫却被整树删除）；审查 2-5：manifest 读取加普通文件/非 symlink/16 MiB 前置判定。原文的"200 目录上限/30 s 预算"以硬编码上限（200 候选）+ 显式窗口实现；删除原语由 remove_all 改记为 removeRecursively。
- 依据：GOAL default 2；BASELINE §2（staging 前缀即标记）；Mission（仅限本产品创建的目录）。

## D-12 校验既有导出复用 `verifyExportedTree`

不新写校验器：`download_center_widget` 的校验动作直接调 `sicnu::outputs::verifyExportedTree(manifestPath)`（output_export.h:258，逐条 size+sha256，Qt-free）。返回空串 = 通过；非空 = 首个失配原因，视图状态行如实显示。manifestPath 不存在/记录无 manifestPath → 提示"无 manifest 可校验"。预算：≤60 s / 1,000 文件由调用方（GUI 按钮单次触发）自然满足，不设计时器。
依据：Mission（用户能判断"那个目录里的文件现在还完整吗"）；YAGNI。

## D-13 保留策略"自上次评估以来新增"统计的落盘

sidecar `sicnu.retention-eval-state/1`：`{schema, lastEvaluatedAtMs}`，路径 = 治理 store 邻接（同 archive ledger 的 `archiveLedgerPathsForStore` 惯例）。`evaluateRetention` 本身保持纯函数——新增统计由独立入口 `evaluateRetentionDelta(records, state, nowMs)`（temp 且 completedAtMs > lastEvaluatedAtMs 的 count/bytes）与 `load/saveRetentionEvalState` 提供，评估面调用后自行保存新时间戳。无 state 文件 = 首评，since=0（全量 temp 计入"新增"，如实）。
**（Phase 6 修订，审查 3-4）**原记录的"CLI `outputs purge --temp --dry-run` 的 JSON 追加 `delta` 块"**裁掉**：`src/cli/outputs_commands.cpp` 不在本 track write scope（该裁落点当初记录有误）。delta 的实际消费面 = Data Doctor 评估状态链（`data_doctor_dialog.cpp` 计算 delta 并落 sidecar）；CLI 侧结构化 delta 输出列入 PR 后续项。
依据：write scope（"评估结果的结构化输出与'自上次评估以来新增的 temp 产物'统计"）；BASELINE §3。

## D-14 恢复点视图形态：切换按钮而非 QTabWidget

下载中心现有布局 = 摘要 + 表 + 动作行（单页）。选项：(a) QTabWidget 两页；(b) 顶部小切换（QToolButton/checkable 双态）切换表模型。
取舍：**(b)** —— 改动面最小、保持 dock 高度约束；视图标签含"恢复点 / Restore points"（default 3 字面）。动作行按视图态显隐（恢复点态：校验/重新导出/清理；历史态：既有三动作）。
依据：default 3；BASELINE §2（现有布局）。

## D-15 编号占位（Phase 6 补记，审查 3-12）

D-15 编号在 Phase 0–5 的裁决序列中被跳过（D-14 之后直接落 D-16，master 红缺陷裁决）。为保持各文件引用稳定（测试注释 / EVIDENCE / PR_BODY 均引 D-16），不回填重编号；本条为占位说明。

## D-16 master 红缺陷（qgis_gui moc 多重定义）阻塞 GUI 测试目标——不改只读区，分批验证 + rebase 择机恢复

- 事实：`src/gui/libqgis_gui.so` 链接失败——`QgsFeatureFilterWidget` / `QgsBrowserLayerProperties` / `QgsBrowserPropertiesDialog` / `QgsDockBrowserTreeView` 的 moc 符号在 `qgis_gui_autogen` 与 `rs_gui_attributetable_forms_autogen` / `rs_gui_layertree_browser_autogen` 双重定义（build2 日志 :12853-:12865）。`git diff --name-only origin/master -- src/gui` → **空**（0 文件；本 track 未触碰）；重复符号全部位于 vendored QGIS TU（qgsfeaturefilterwidget_p / qgsbrowserdockwidget_p）。开放 PR #3003 标题即"master 红热修 —— qgis_gui moc 多重定义"。
- 传导面：`sicnu_agent`（SHARED）组合 `sicnu_agent_ui`（OBJECT，链接 qgis_gui）⇒ 依赖 sicnu_agent 的 `test_download_center` / 本 track 新增的 `test_download_center_restore`，以及链接 qgis_gui 的 `test_data_doctor_dialog`、`sicnu_geo_rs_shell`，在本机当前 master 上**无法链接**。CLI 不受影响（`SICNU_EMBED_PYTHON=OFF`（CMakeCache :877），`sicnu_geo_rs_cli` 链接集不含 qgis_gui）。
- 选项：(a) 本地修补 src/gui（跟随 #3003 的改法）——**否决**：`src/gui` 在本 track read-only，且该文件被开放 PR #3003 持有（让位规则）；(b) 等待 #3003 合入再开工——**否决**：track 不等待远端（No-CI/不等待合并纪律），且合并时间不可控；(c) 分批验证：Qt-free / CLI 目标集立即构建 + 全量 ctest；GUI 测试目标标 `blocked-by-master-defect`（EVIDENCE 记证据行）；每个 commit 后的 rebase 自动拾取 #3003（若合入），收尾 rebase 后重试被阻塞目标，重试结果如实入档。
- 取舍：**(c)**。gate 3 的"三种结局"覆盖已备两份载体：Qt-free `test_output_export_convert`（追加用例，gate-3 家族内可运行）+ `test_download_center_restore`（含 kind 映射到 store 的全链断言，若 master 仍红则如实报告 blocked）。gate 4/5 与 local-gate 的 GUI 依赖部分同此处置。
- 依据：Write scope read-only 清单（src/gui、cmake/**）；PR 交叠让位规则（D-2）；「FAIL-honesty」纪律（PROMPT_DEFECTS Part II #6）；runbook 第 4 步（逐 commit rebase）。
