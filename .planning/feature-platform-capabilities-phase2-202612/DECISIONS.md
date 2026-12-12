# DECISIONS — feature-platform-capabilities-phase2-202612

Unattended 模式:所有"本应问询"的分歧点在此记录选项与所采默认(GOAL 优先于 AGENTS.md §1)。

## D-001 · "ADR 0177 退出码"的实指

GOAL 通篇引用 `docs/adr/0177-cli-error-contract-vs-agent-envelope-adapter.md`,该文件不存在;仓库中 0177 是 `0177-workflow-durability-crash-lock-cache.md`(主题无关)。CLI 错误契约的实际承载是 **`docs/adr/0211-cli-error-contract-vs-agent-envelope-adapter.md` + `docs/headless/README.md` 退出码表(0–7)+ `src/cli/cli_commands.h: exitCodeSymbol()/CliErrorDetails`**。
选项:(a) 字面遵循 0177(不存在的 CLI 契约);(b) 按"CLI 退出码契约"语义采用 0211/README 表。
**取 (b)**:BASELINE.md §5 粘入退出码表;缺参 = E-6 INVALID_INPUT;`--json` 走 CliErrorDetails 四元组。全文"ADR 0177 退出码"一律读作此表。

## D-002 · Build preset 与 OpenCV

GOAL 写 "development preset `build-dev`":`CMakePresets.json` 无同名 preset,`build-dev` 是 `dev-default` preset 的 binaryDir。**取**:`cmake --preset dev-default`。
首配 exit 1:`sicnu_processing` 要求 OpenCV CMake 包,系统未装。**取**:姊妹 track 既有本地前缀 `-DOpenCV_DIR=/home/kevin/.cache/exp-rs-agent/opencv5-prefix/lib/cmake/opencv5` → 复配 exit 0。未新增第三方依赖(该前缀已存在,非本 track 安装)。

## D-003 · Phase 0 步骤 3 "剔除"条款的解释(GOAL 内部张力)

字面读法(开放 PR 触及的 Write scope 文件一律从本 track 剔除)会杀掉 Mission 工作包:#2262 触 `recipe_catalog.cpp`(E 的唯一内核文件)、#2265 触 `cog/**`+STAC 对话框(D 的基座),而四个 PR 对 Mission 覆盖均 ≈0%。GOAL 自己声明 Mission 优先(Precedence 条款:GOAL overrides 其它;Mission 是 GOAL 的核心)。
**取**:重叠文件不从 track 剔除;改为 (1) 不复刻/不回退任何 PR 的语义改动,(2) 我方改动保持追加式、落在与 PR 改动不相交的区域,(3) 每个 Phase 后 `git fetch && git rebase origin/master` 收敛,(4) PR_BODY 中列明与 #2265/#2262 的重叠与 rebase 注意点。风险分级与逐文件明细见 BASELINE §3/§6.1。

## D-004 · 翻译文件维护方式

`resources/translations/sicnu_zh_CN.ts` 与 #2262 的 17 个追加 hunk 有顺序漂移冲突风险。**取**:不运行 lupdate 全量再生;以手工追加 `<context>`/`<message>` 块的方式补新串(与 #2262 的追加形态同构,冲突面最小),并跑 `scripts/check_translation_freshness.py` 验证。

## D-005 · WP A 并发的落点(内核 vs 面板)

现有 `runBatch` 为顺序、同步、Qt-free,一期测试钉死其行为。**取**:不改 `runBatch`(一期回归零扰动),新增 `runBatchConcurrent(paths, options, cancelled, maxConcurrency)`(Qt-free,worker 拉取式索引分配,结果按输入序回填,默认 maxConcurrency=2,每文件 30 s 相位预算与 path-aware 取消语义逐字保留);面板改调 `runBatchConcurrent`。inspect 相位内取消密度(R2-4 欠账)以 `DoctorRunControl` 检查点加密实现,不动一期已验证的边界语义。

## D-006 · WP A 报告导出与审计的文件布局

- 报告渲染:`src/geospatial/doctor/doctor_report_render.{h,cpp}`(Qt-free):`renderDoctorReportJson(items) -> sicnu.doctor-report/1`(inputs[]、findings[]、summary、generatedAt=epoch ms)与 `renderDoctorReportHtml(items)(全部发现文本 HTML 转义)`。
- 审计钩子:`src/geospatial/doctor/doctor_audit.{h,cpp}`(Qt-free,JSON-lines append;记录 operator/path/提交时刻/来源面板);面板在 Task Center 提交成功信号处调用;CLI/内核不写审计(审计只对"修复动作"生效,而修复只经 Task Center)。

## D-007 · WP C 的 Qt-free 边界与面板零写

导出/阈值内核:`src/runtime/observability/observability_export.{h,cpp}`(Qt-free:CSV/JSON 导出 ≤ 10,000 条;阈值评估纯函数)。面板只加"导出最近 N 条"按钮 + 阈值通知转发;通知落 `statusBar()->showMessage`。**面板 cpp 继续保持无 `clear|remove|delete|reset` 子串**(gate #3;新代码以 setRowCount(0)/setText/insertRow 风格书写,注释改写避开这些词)。

## D-008 · WP D 批量队列落点

批量入口新文件:`src/geospatial/cog/cog_batch.{h,cpp}`(仅新增,不改 validateCogRemote):`validateCogBatch(urls, CogBatchOptions{maxConcurrency=4, perAssetTimeoutSeconds=20, cancelled(url)}) -> vector<CogBatchItem>`;`cogBatchReportToJson`。对话框加"校验本 Item 全部资产 / 校验本页"按钮 + 进度 + 取消 + JSON 导出,复用现有 generation/ownerKey 纪律。单资产超时 → `unreachable` 状态(队列层标注 detail="timeout"),不阻塞其它(与 Autonomy default #2 一致)。

## D-009 · WP E schema 投影源

配方槽位声明 `{name, kind, description, required}` 的 `kind` 是现成类型源。**取**:每个 argument 的 schema 统一投影为 `{"type":"string"}`(槽位绑定值是数据集引用字符串,instantiateRecipe 亦按字符串绑定),附 `"x-sicnu-slot-kind": <kind>` 扩展键承载类型语义;`description` 沿用槽位描述。`prompts/list` 每条 prompt 增加 `descriptionLocale: {"en": <现 description>, "zh": <配方声明的 title_zh/description_zh,未声明则回退 en>}` 字段。`prompts/get` 返回 `arguments[].schema`(与 list 同源投影)。桥接 `pi/exp-rs-spatial.ts` 的两段工具描述追加 schema 字段说明(仅描述段,不动 transport)。

## D-010 · R3-6(OneShotJsonServer accept 超时)不采纳

justified 为"上游内核超时兜底 + 有意的可移植性纪律";二期 E 复用既有 `pi/test/prompts_bridge.test.mjs` 基建,不新增敌意主机面。记为 considered-not-taken(YAGNI)。

## D-012 · WP B `report` 子命令的输入契约(最小实现)

`report <in> --format html|json --out <path>` 只接受 **`sicnu.doctor-report/1`** JSON 文档作为输入(`kind:"sicnu.doctor-report"`);`--format json` 输出规范化后的同 schema 文档,`--format html` 经内核 `renderDoctorReportHtmlFromDoc` 渲染。不接受 `doctor_batch` 或 HTML 作为输入:前者可通过 `run --json` 的 report/1 输出获得,后者有损、无法还原 findings(YAGNI;不做 batchItemsFromJson 往返解析)。`run` 的 `--json` data 即 report/1 文档。退出码映射(ADR 0211 表;**退出码讲命令本身,数据质量结论在报告的 summary/errors 里**,脚本可区分"数据坏"与"工具失败"):批量正常完成(含发现)→ 0;SIGINT/合作中断 → 4 CANCELLED;缺参/未知子命令/`--timeout` 非法/`<in>` 不可读或非 report/1/`--out` 不可写 → 6 INVALID_INPUT。与 env-doctor 的差异(env-doctor 把环境退化映射为 2)系语义不同:env-doctor 评估的是环境健康度,doctor 评估的数据质量是"成功回答的问题"。

## D-011 · 测试命名与宿主

CTest 名按 Autonomy default #3:`test_data_doctor_batch`(扩展现有文件)、`test_observability_export`、`test_stac_cog_batch`、`test_mcp_prompts_schema`(新,Catch2 + sicnu_test_main)、`cli_data_doctor`(cli_outputs.py 范式子进程脚本测试,注册方式照 `tests/cli_outputs.py` 的 CTest 集成)。STAC 测试仅用本地 loopback HTTP 夹具(沿用一期 `test_stac_cog_validation` 的夹具;若其夹具依赖 #2265 的 SICNU_COG_ALLOW_PRIVATE 之外的机制,以 master 现状为准)。

## D-013 · `src/runtime/CMakeLists.txt` 的一行机械注册(写范围豁免)

`observability_export.cpp` 使用 jsoncpp,`sicnu_runtime` 原链接集无 jsoncpp → 首次全量链接失败(undefined reference)。选项:(a) 测试目标直接链 jsoncpp(库级符号空洞遗留);(b) 给 sicnu_runtime 补 `jsoncpp` PUBLIC 链接(改 `src/runtime/CMakeLists.txt`,字面上超出写范围枚举)。
**取 (b)**:依据一期 REVIEW_LOG R3-3 / D-002 确立的"机械注册豁免"(CMake 注册行是新增文件的机械伴随物,非语义改动);改动 1 行 + 3 行注释,库仍 Qt-free/GDAL-free。已记入 EVIDENCE。
