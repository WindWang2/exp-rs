# REVIEW_LOG — swarm-p2p3-wave2-202612

格式：每份审查一节，逐条 `| ID | 级别 | 位置 | 发现 | 处置 | 状态 |`。Completion gate 8 要求 **未处置的 P0/P1 = 0**（`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → 0）：P0/P1 发现若存在并以 fixed 收口，级别列写 `P0 → fixed` / `P1 → fixed`，不计 open；不成立的写 `→ closed` 并给出核实证据。三份审查均为只读子代理（≤3），各自独立完成；主代理逐条对照代码/本地命令核实后再处置，不成立的不改。

三份审查的 HEAD 快照：RV-1/RV-3 = `44c8e310a7`（rebase 前）；RV-2 在审查期间遇到 rebase（HEAD → `81783d22a6`，track delta 不变 178 文件 +8002/−387，其报告已注明并复核 12 个与 master 同改文件的 hunk 在位）。

## 审查 #1 · RV-1 基线审计（子代理，只读）

- **执行**：五张清单解析、wave1 集合、分片划分与处置状态词独立复核；对每条 fixed/already-fixed 做 git 核实。
- **结论**：P0 ×1（写范围）、P1 ×7、P2 ×4、P3 ×1。全部处置。

| ID | 级别 | 位置 | 发现 | 处置 | 状态 |
|---|---|---|---|---|---|
| 1-a | P0 → closed | main_window.cpp（UI3-02-F16）、qgsclassificationmainwindow.cpp（EN-30-F05） | 编辑了 #3002 持有的开放 PR 文件 | #3002 已于 2026-12-29T02:28:39Z 合入、本 track rebase 到 08653f39d8，所有权约束失效；两文件在内的 12 个同改文件均自动合并、hunk 在位。根因（Phase-0 所有权过滤只看位置列主路径）记入 EVIDENCE Phase 6；D-16 措辞修正 | closed（约束失效） |
| 1-b | P1 → fixed | 15 条 fixed（核实为 17 条）| 用例未点名条目 id（门禁 3） | 17 条全部补用例：行为用例 EN-28-F03/EN-29-F07/EN-39-F07（python 导入）/EN-16-P3-5/7/8/15/EN-17-F09/EN-18-F02/EN-30-F18；并发 smoke+pin EN-16-P3-4；source pin EN-16-P3-2/EN-17-F03/EN-17-F10/EN-18-F03/05/06（test_w2_r6 "wave-2 review contracts"） | fixed |
| 1-c | P1 → fixed | 13 条 deferred-owned-by-3002 | 缺处置行 | #3002 合入后回清单 → EVIDENCE R13 节 13 行（fixed 8 / already-fixed 3 / needs-product-track 1 / wontfix 1） | fixed |
| 1-d | P1 → fixed | EVIDENCE X-EN-05-F13 | 重复行 | 删除第二行（build_pr_body coverage：duplicate rows = {}） | fixed |
| 1-e | P1 → fixed | EN-29-F06 / EN-38-F02 / X-DATA-01-F05 / X-DATA-01-F04 | 状态词错 4 处 | EN-29-F06 → fixed、EN-38-F02 → fixed、X-DATA-01-F05 → fixed、X-DATA-01-F04 → already-fixed（均经 git 核实） | fixed |
| 1-f | P1 → fixed | already-fixed 71 行 | 68 行缺 `git log -S`/`rg` 字面证据 | 脚本逐行补 `rg -nF "<marker>" <file>@origin/master → L<n>` + `git log -S"<marker>" origin/master -- <file> → <hash>（基线内）`（67 行 + R13 的 3 行）；marker 取清单所点区域内的守卫文本 | fixed |
| 1-g | P1 → fixed | 台账 / PR_BODY | 未产出 | Phase 7 生成（build_pr_body.py，255 行，coverage PASSED） | fixed |
| 1-h | P2 → fixed | EVIDENCE 各轮小计 | 小计与逐条表不符 | Phase 7 以脚本从处置表重算（build_pr_body.py 的 per-round tally 为准） | fixed |
| 1-i | P2 → fixed | EN-16-P3-1 / EN-20-F03 / EN-20-F05 / AG3-02-F02 | not-reproduced 行缺最小复现尝试 | 每行补"最小复现尝试"（代码走读 + 现有用例/rg 行号证据） | fixed |
| 1-j | P2 → fixed | EN-30-F06 rs_class_order.cpp:70 | 判词错误："超 int 域 cast 为模运算良定义"——浮点→int 越界转换是 UB | 先在 double 域做范围检查再转换；改判 fixed + 行为用例 | fixed |
| 1-k | P2 → fixed | EVIDENCE L160/L298 等陈旧文本、占位符 L27/L32/L36/L47、计划表 L79–L88 | 陈旧/占位 | Phase 7 文档翻新（Round log、子合计、Phase 7 节） | fixed |
| 1-l | P3 → fixed | EVIDENCE L168 等 | 未转义 `\|`、5 单元格行 | 修复行形态（EN-29-F06/EN-23-F02/EN-16-P3-15 + af 脚本产物的 67 处 ` \|；`） | fixed |

## 审查 #2 · RV-2 对抗审查（子代理，只读）

- **执行**：7 个切面（校验/数值契约/生命周期/整型 UB/跨平台/测试/wontfix 理由）+ 无关改动扫描；179 次工具调用。**无无关代码改动**（仅 1 处行尾注释）。
- **结论**：P0 = 0，P1 ×6，P2 ×6，P3 ×21。全部处置。

| ID | 级别 | 位置 | 发现 | 处置 | 状态 |
|---|---|---|---|---|---|
| 2-1 | P1 → fixed | split.cpp:748-752 | LeaveOne* 清单 fold 编号越过 foldCount 被拒 | 上界按族（k-fold = foldCount；leave-one-* = assignment 数）；用例 "EN-25-F10: leave-one-out manifests number folds past foldCount"（D-24） | fixed |
| 2-2 | P1 → fixed | leakage_audit.cpp:492/:529 | 被跳过的同侧对消耗预算 → 合法大数据集被拒 | 按 split 侧分区只枚举跨侧对，预算只计被检查的对；用例重写（D-25） | fixed |
| 2-3 | P1 → fixed | rs_training_data_extraction.cpp:809-830 | OFTInteger64 字段全部跳过 | 补 Integer64 分支 + 行为用例（D-26，与 RV-3 3-g 同） | fixed |
| 2-4 | P1 → fixed | data_doctor.cpp:397 | 数据集级分类器用于逐波段 → 全部波段报 categorical | 逐波段询问分类器；用例改为 3 波段恰 1 条（D-27） | fixed |
| 2-5 | P1 → fixed | benchmark_runner.cpp:48/:109-118 | seed ≥ 2^63 的 toJson 负数被 fromJson 拒 → 自家输出读不回 | seed_hex 无损载体（D-28）；契约注记入 PR_BODY | fixed |
| 2-6 | P1 → fixed | rs_scan_pool.cpp:45 | 有界等待无效且重引入退出期 UAF | 回退为无限 join、改判 wontfix-with-reason、删 pin（D-29，与 RV-3 3-i 同） | fixed |
| 2-7 | P2 → closed | comparison_ext.cpp:336-358 | EN-26-F06 "半闭合"：无效 support 在门激活时不标 | 不改：wave-1 契约 F-S-experiment-01-06 以 minTestClassSupport=1 明确断言无效 support 不触发门、只出 `invalid_support:` 备注（tests/test_experiment_swarm_w4_29.cpp:280-303）；改为门失败是产品决策（D-31） | justified（路由产品 track） |
| 2-8 | P2 → fixed | generic_cli_algorithm.cpp:268-274/:398 | 字面 `""` 参数被丢；成功路径 stderr 不进 feedback/日志 | 仅单占位符元素空值才丢；stderr 实时 pushInfo+日志（D-32） | fixed |
| 2-9 | P2 → fixed | rs_roi_labeler.cpp:199-215 | ROI 预算按包围盒过度拒绝 | min(包围盒, 面积+周长) 估计 + 非有限拒绝（D-32） | fixed |
| 2-10 | P2 → fixed | atomic_fs.cpp:846 | publishStagedGroup 忽略恢复失败后清 .bak | 有未提交 journal 时拒绝发布（typed IoError）（D-32） | fixed |
| 2-11 | P2 → fixed | lab_report_writers.cpp:710 | 先删后 rename；`.tmp~` 非唯一；丢 Text 模式 | renameReplaceQuiet / reservedStagedPathFor / 恢复 Text（D-30，与 RV-3 3-f 同） | fixed |
| 2-12 | P2 → closed | test_adversarial_m3.cpp:847-851 | "B06 以 root 运行失败，无 root 守卫" | 不成立：`tests/test_adversarial_m3.cpp:833` 在 HEAD 与 origin/master 均有 `if ( ::geteuid() == 0 ) SKIP(...)`，先于权限修改（D-33） | closed（not an issue） |
| 2-13 | P2 → fixed | test_processing_w2_r11.cpp:29-50 等 | 可直接测试的行为仅有字符串 pin | gdal_dem 增加行为用例（test_gdal_tool_wrapper "EN-08-F12"，protected buildArgs 子类）；GenericCliAlgorithm::buildArgs 为 private、OTB 本机不可执行（`which otbcli` 空）→ 保持 pin 并声明 | fixed（部分 justified） |
| 2-14 | P3 → fixed | gdal_dem.cpp:21/24 | 宣称 min 0.0 却拒 0 | min 改为最小正 double | fixed |
| 2-15 | P3 → closed | output_export.cpp:1312 | archiveLedger==nullptr 时 Archived 走原始路径 | 不改：gist 原文限定"传入了非空 ledger 但无该行"；未传 ledger = 调用方未要求冷副本校验（基线行为）；残留记入 EVIDENCE 行（D-34） | justified |
| 2-16 | P3 → fixed | rs_pixel_rasterizer.cpp:244 / rs_pixel_window.cpp:57 | 有限角 >1e9 px 直接判零覆盖/无效（与栅格重叠的巨大多边形被丢） | double 域夹取、仅非有限拒绝；EN-40-F05 用例同步（D-32） | fixed |
| 2-17 | P3 → fixed | raster_reader.cpp:641-661 | 读预算拒绝类型 InvalidArgument | 改 ResourceExhausted | fixed |
| 2-18 | P3 → closed | reproduction_bundle 旧 bundle | pins 之前的 bundle 读为 "identity pins differ"，旧写者是否总写这两键 UNVERIFIABLE | 记入 PR_BODY 契约翻转声明（EN-27-F03）；无本地旧 bundle 样本可验 | justified（声明） |
| 2-19 | P3 → closed | rs_classification_pipeline.cpp:365-378 | 主 sidecar 被人为删除 + 滞后的 .last-good 静默套用旧 scaler；无 model↔sidecar 绑定检查 | 预先存在的缺口（损坏主文件同样如此）；EN-30-F05 的 durable 契约如此；记入 PR_BODY 残留 | justified（残留声明） |
| 2-20 | P3 → fixed | §3 未声明数值变化 ×7 | 契约翻转声明只列 3 条 | 全部写入 PR_BODY 契约翻转声明（D-36） | fixed |
| 2-21 | P3 → closed | atomic_fs.cpp:247 | publishStagedFile 对 fsync 失败抛出（EINVAL 文件系统） | 审查自评"acceptable"；fail-closed 为既有契约 | justified |
| 2-22 | P3 → closed | toolbox_raster_preflight.h:125-145 | 与 GdalDatasetWrapper 重复的 RAII | 守卫须定义在清单点名的 preflight 头以供三份算法复用且零行为变化（D-18）；合并属重构，记残留 | justified |
| 2-23 | P3 → fixed | rs_roi_labeler.cpp:213 | `qulonglong(inf)` UB | 与 2-9 同修（非有限拒绝） | fixed |
| 2-24 | P3 → fixed | feature.cpp:138 | 负 nbPoints 先 resize 再守卫 | `resize(max(nbPoints,0))` | fixed |
| 2-25 | P3 → closed | build.cmd:214 `:cache_line` | 仍以 `%~1` 百分号插值进 PowerShell 模式 | 预先存在、受控 token；本 track 的 EN-08 范围为 run.log/cache 两处传参修复（静态 pin），Windows 不可执行 | justified（残留声明） |
| 2-26 | P3 → closed | output_retention.cpp:738-745 | 目录值记录跨平台分歧（libstdc++ file_size 置 ec / MSVC 返回 0） | 目录不是合法输出记录；Linux 侧 fail-closed；Windows 行为 not-executed 声明 | justified |
| 2-27 | P3 → fixed | test_output_export_ocr_p1_2834.cpp:158-160 / test_recovery_dialog.cpp:39 | 大小写不敏感宿主 / root 的静默 return | 改为 `SKIP(...)` 带理由 | fixed |
| 2-28 | P3 → closed | test_python_plugin_manager.cpp | 固定 3 s 等待 / 0.5 s 余量 / qputenv 未恢复 | 预先存在的夹具形态（本 track 仅按 EN-23-F04/F05 修产品侧）；不在本清单条目范围 | justified |
| 2-29 | P3 → closed | test_data_w2_r2.cpp ensureGdalInit | initQgis 无 profile 隔离 | 与仓库 ~40 条 lane 同一既有模式；改为隔离属测试基建重构 | justified |
| 2-30 | P3 → fixed | otb_segmentation.cpp:105 | 代码行尾注释 | 注释移到上一行 | fixed |
| 2-31 | P3 → fixed | EN-06-F02 判词 | "release 下 UB" 过强（Q_ASSERT_X 非 debug 为空操作） | EVIDENCE/DECISIONS D-12 措辞改为"debug 中止；release 下调用违反 vendored 前置条件（mHasExecuted 未置位）" | fixed |

## 审查 #3 · RV-3 Standards / gate（子代理，只读）

- **执行**：AGENTS.md 四准则（构建纪律/简单优先/外科手术/目标驱动验证）+ Completion gate 逐条 + 写范围逐文件核对。
- **结论**：P0 ×2（与 RV-1 1-a 同 + tools/** 写范围）、P1 ×4、P2 ×5、P3 ×6。全部处置。

| ID | 级别 | 位置 | 发现 | 处置 | 状态 |
|---|---|---|---|---|---|
| 3-a | P0 → closed | #3002 持有文件 | 同 1-a | 同 1-a | closed |
| 3-b | P0 → fixed | tools/sample_foundry.cpp | `tools/**` 不在 GOAL Write scope | 修复与用例回退（两文件与 origin/master 零差异）；EN-32-F02 改判 wontfix-with-reason；补丁原文存 `.planning/.../EN-32-F02-PATCH.md`（D-23 更正） | fixed |
| 3-c | P1 → fixed | 17 条 fixed（含 EN-39-F07） | 无点名用例 | 同 1-b | fixed |
| 3-d | P1 → fixed | EN-29-F07 | "EN-29-F08" 用例对孤儿上限无断言 | 新用例 "EN-29-F07: the orphan scan is bounded by the diagnostic cap"（12 孤儿、cap 7 → orphan 诊断 ≤ 7 且 truncated；store 级 limit 断言；源 pin） | fixed |
| 3-e | P1 → fixed | D-6 / gate 7 | 以"local-gate.sh 不存在"的错误前提跳过门禁 7 | D-6 更正；Phase 7 原样执行 `bash scripts/local-gate.sh --fast`（结果记 EVIDENCE Phase 7） | fixed |
| 3-f | P2 → fixed | lab_report_writers.cpp:710-711 | 同 2-11 | 同 2-11 | fixed |
| 3-g | P2 → fixed | rs_training_data_extraction.cpp:809-823 | 同 2-3 | 同 2-3 | fixed |
| 3-h | P2 → fixed | reproduction_bundle.cpp:773/:782 | sha256 钉的是拷贝前摘要 | copiedDigestByRelPath（D-30） | fixed |
| 3-i | P2 → fixed | rs_scan_pool.cpp:45 | 同 2-6 | 同 2-6 | fixed |
| 3-j | P2 → fixed | EVIDENCE 占位符 L27/L32/L36/L47/L79-88/L197；每轮 `git status --porcelain` | 占位 | Phase 7 文档翻新（配置退出码 0 "Generating done (45.6s)"、Round log 补全） | fixed |
| 3-k | P3 → fixed | EN-20-F10 | 盘上 FNV 摘要翻转未在契约翻转声明 | 写入 PR_BODY 契约翻转声明（D-36） | fixed |
| 3-l | P3 → fixed | rs_post_process.cpp:826 | 注释 ".tmp~.shp" 陈旧 | 改为 ".tmp~<pid>.shp" | fixed |
| 3-m | P3 → fixed | native_hillshade.h | include 顺序 | `<memory>` 归位 | fixed |
| 3-n | P3 → fixed | test_plugin_ui_schema.cpp:371 | EOF 空行 | 删除 | fixed |
| 3-o | P3 → closed | .gitignore 与 pr3002 同改 | runbook 第 2 步强制 | 合并后按 #3018 同法解决（两侧白名单均保留） | closed |
| 3-p | P3 → closed | X-EN-04-F26 摘要 | 点名 #3002 持有的 mcp_server.cpp | 核实：EVIDENCE 的 X-EN-04-F26 行（workspace_containment.h）未点名 mcp_server.cpp（`grep -n mcp_server EVIDENCE.md` 为空）；#3002 已合入，该约束亦已失效 | closed |

## 增量复审（主代理内联，只读对照 `git diff` 逐文件走查 + 本地命令核实）

三份子代理审查之后的改动（P1/P2/P3 修复、门禁 3 补用例、R13）由主代理内联复审（GOAL 允许主代理代行审查并在此登记；子代理预算 3 已用满）。走查范围：`git diff`（44 文件，+1581/−287）中全部 src/ 与 tests/ 改动。

| ID | 级别 | 位置 | 发现 | 处置 | 状态 |
|---|---|---|---|---|---|
| 4-a | P2 → fixed | rs_roi_labeler.cpp 预算消息 | `qulonglong(std::min(NaN, 1e18))` 在 NaN 时仍为 UB（拒绝分支本身正确，仅格式化路径） | `std::isfinite(coveragePixels) ? min(...) : 0.0` | fixed |
| 4-b | P3 → fixed | leakage_audit.cpp forEachPair | 跨侧对按 (a∈L0,b∈L1) 枚举时 (left,right) 顺序与全扫描的 (低位置,高位置) 不一致 | 每对规范化为 `(min(a,b), max(a,b))`，finding 的左右与基线一致 | fixed |
| 4-c | P1 → fixed | tests/test_w2_r6.cpp EN-16-P3-7 | 单测以 ctest 过滤单独运行时 GDAL 驱动未注册（此前靠别的用例注册）→ `_w2_` 门禁 68/69 | 用例内 `GDALAllRegister()`；全部 12 个新用例以 `env -i` 干净环境单独运行 → 全绿；门禁复跑 69/69 | fixed |
| 4-d | P2 → fixed | tests/test_analysis_w2_r7.cpp / test_agent_tool_host.cpp | `GDALCreate` 返回空（同 4-c 根因） | 用例内 `GDALAllRegister()` | fixed |
| 4-e | P2 → fixed | tests/test_experiment_w2_r8.cpp EN-26-F14 | toJson 现含 `seed_hex`，原用例只改 `"seed": -1` → hex 优先、不再拒绝（用例而非产品的缺陷） | 按 gist 场景去掉 `seed_hex` 再注入 -1；hex 优先路径另有断言 | fixed |
| 4-f | P3 → fixed | tests/test_agent_tool_host.cpp AG3-02-F06 | host 的 workspace containment 拒绝 fixture 路径；结果包在 `result` 键下 | `SICNU_MCP_WORKSPACE` 指向 fixture 目录（qScopeGuard 还原）；`result.result.bandCount` 断言；12/12 | fixed |
| 4-g | 信息 | tests/test_w2_r6.cpp EN-18-F02 | 零波段 VRT 在 `RasterReader::open` 即被 GDAL 拒绝，`readWindowResampled` 的守卫为纵深防御（不可达路径） | 用例改为"两种 typed 拒绝之一"；EVIDENCE 行如实改写 | 信息 |
| 4-h | P2 → closed | test_dataset_quality_scale | "100k metadata catalog" :340 `REQUIRE(report.has_value())` 红 | 基线既有红：`.planning/arch-debt-layer2-wrappers-and-direction-202612/EVIDENCE.md:103` 记录同一断言在基线运行即红（710/711）；ctest 复验仍红；**对照实验**：把 leakage_audit.cpp 换回 HEAD（本 track 修复前）版本重建该 lane → 同一 :340 同样失败，恢复修复后行为一致 → 与本 track 的 leakage 改动无关 | justified（baseline-red） |
| 4-i | 信息 | test_rs_operators / test_workbench_full_shell_lifecycle | 直接运行二进制时红（缺 `SICNU_SOURCE_DIR`：onnx 权重路径 / 字体文件 / 学生角色） | 带 env 直跑 rs_operators 89/89；workbench 经 ctest（注册环境）14 个 Full shell 用例 100% | 信息 |
| 4-t | 信息 | 红→绿抽查 | EN-25-F04 / EN-25-F10(leave-one-out) / EN-16-P3-7 三条 P1 修复 | 以 HEAD（修复前）版本替换源文件重建：三用例分别于 :250 / :205 / :722 失败；恢复修复后全绿 | 信息 |

**结论**：增量复审无 open 的 P0/P1；上述 4-c 为唯一 P1（测试侧）。

## gate 8 oracle

`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → 0（收尾时实测，见 EVIDENCE Phase 7）。
